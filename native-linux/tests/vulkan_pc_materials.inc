/* Synthetic color, projection, reflection and alpha probes for PC materials.
 * Own work by djultra64. Reference and PC run in separate fresh processes. */
typedef struct {
    DWORD control, program, final0, final1;
    DWORD rgb[8], alpha[8], rgb_out[8], alpha_out[8];
} MaterialCase;

static const MaterialCase cases[]={
    {0x11101u,0x1u,0xeu,0x1c80u, {0xc4c80000u}, {0xd4d81010u}, {0xc0u}, {0xc0u}},
    {0x11103u,0xc21u,0xc08000fu,0xd092080u, {0x4144c2d8u,0xcc120cau,0xd1d0000u}, {0x5154d2d8u,0x1c30d230u,0x1d1d1010u}, {0x820cdu,0xc00u,0xd0u}, {0xdu,0xd00u,0xd0u}},
    {0x11105u,0x1u,0x10d0f0cu,0x2091800u, {0xc8c40000u,0x41084208u,0x4108020cu,0x0u,0x0u}, {0xd8d41010u,0x0u,0x0u,0x0u,0x0u}, {0x80u,0x30cdu,0x209cu,0x0u,0x0u}, {0x80u,0x0u,0x0u,0x0u,0x0u}},
    {0x11101u,0x0u,0xeu,0x1c80u, {0xc4200000u}, {0xd4301010u}, {0xc0u}, {0xc0u}},
    {0x1u,0x1u,0xeu,0x1c80u, {0x8040000u}, {0x18140000u}, {0xc00u}, {0xc00u}},
    {0x11103u,0x8c21u,0xc08000fu,0xd091880u, {0x4144c2dbu,0xcc120cau,0xd1d0000u}, {0x5154d2dbu,0x1c30d230u,0x1d1d1010u}, {0x820cdu,0xc00u,0xd0u}, {0xdu,0xd00u,0xd0u}},
    {0x11101u,0x8461u,0xc08000fu,0x1d091880u, {0xcbc50000u}, {0xd1da1010u}, {0xc0u}, {0xd0u}},
    {0x1u,0x1u,0xeu,0x1c80u, {0x1080000u}, {0x18110000u}, {0xc00u}, {0xc00u}},
    {0x11103u,0x21u,0xc08000fu,0xd092080u, {0x4144c2d8u,0xcc120cau,0xd1d0000u}, {0x5154d2d8u,0x1c30d230u,0x1d1d1010u}, {0x820cdu,0xc00u,0xd0u}, {0xdu,0xd00u,0xd0u}},
};

/* Full varyings, including signed colors, secondary color and projected UVs.
 * This is a PC test shader. It needs no title or vertex-program translator. */
static const char material_vertex[] =
    "struct V { float4 p:SV_POSITION; float4 d:COLOR0; float4 s:COLOR1;"
    "float4 t0:TEXCOORD0; float4 t1:TEXCOORD1; float4 t2:TEXCOORD2;"
    "float4 t3:TEXCOORD3; float f:TEXCOORD4; };"
    "V main(float4 p:POSITION0){V o; o.p=float4(p.xy,0.4,1);"
    "float2 uv=(p.xy+1)*.5;"
    "o.d=float4(uv.x*1.4-.2,uv.y,.72,uv.y*1.1);"
    "o.s=float4(.19,uv.x*.24,.33,.76);"
    "o.t0=float4(uv,.42,.6+uv.y*.6);"
    "o.t1=float4(uv.yx,.61,1.25);"
    "o.t2=float4(uv,.55,.91);"
    "o.t3=float4(uv.x,1-uv.y,.81,.83);"
    "o.f=.375;return o;}";

static int material_tile(const MaterialCase *c,int pass)
{
    DWORD a[8]={0xffb1eabf,0xff7f83cb,0xffd4c3be};
    DWORD b[8]={0x8b93ca27,0x5d557f92,0x80678fb3};
    const float vertices[]={-1,-1,0,1, 1,-1,0,1, 1,1,0,1, -1,1,0,1};
    const uint16_t indices[]={0,1,2,0,2,3};
    static const float constants[192*4]={0};
    const PcVkMesh mesh={.topology=PC_VK_TRIANGLES,.program=0xfc050001,.attributes=1,
        .source=material_vertex,.constants=constants,.constant_revision=1,.depth_scale=1,
        .texture_scale={1,1},.vertices=vertices,.vertex_count=4,.indices=indices,.index_count=6};
    const PcVkMaterial m={.color_mask=15,.cull=D3DCULL_NONE,.alpha_test=pass==2,
        .alpha_ref=73,.alpha_func=D3DCMP_GREATER};
    if(pass) {
        a[0]=0xffa16bbe;
        b[0]=0xc338bada;
        a[1]=0x705cc2ed;
        b[1]=0x807fb3dd;
        b[2]=0xffc0585b;
    }
    if(c)d3d8_combiners_set_nv2a(c->rgb,c->alpha,c->rgb_out,c->alpha_out,a,b,c->control,
        c->final0,c->final1,0xff4d8fa2,0xff9ad651,c->program);
    pc_vk_set_fog(1,0xff9315ba);
    return pc_vk_set_material(&m) &&
        pc_vk_clear(NULL,PC_VK_CLEAR_COLOR|PC_VK_CLEAR_DEPTH,0xff172231,1,0) &&
        pc_vk_draw_mesh(&mesh)==PC_VK_MESH_DRAWN;
}

/* Expanding the complete state must still work after the producer stack is
 * reused or a draw switches from a cube to a 2-D image. Hash only the
 * externally visible state, never pointers. Compare within one build. */
static void material_state_checks(int reference)
{
    DWORD zero[8]={0};
    uint32_t digest=2166136261u;
    unsigned mutations=0,bad=0;
    for(unsigned i=0;i<sizeof cases/sizeof cases[0];++i) {
        MaterialCase c=cases[i];
        for(unsigned n=c.control&15;n<8;++n) {
            c.rgb[n]=0x340c0057u*n;
            c.alpha[n]=0x04000111u*n;
            c.rgb_out[n]=0x4011u*n;
            c.alpha_out[n]=0x1207u*n;
        }
        PcMaterialProgram program=PC_MAT_DYNAMIC;
        d3d8_combiners_set_nv2a(c.rgb,c.alpha,c.rgb_out,c.alpha_out,zero,zero,c.control,
                               c.final0,c.final1,0x10213243,0x20314253,c.program);
        memset(&c,0,sizeof c);
        const NV2ACombinerState *view=d3d8_combiners_binding(&program);
        require_probe(view && (program!=PC_MAT_DYNAMIC)==!reference,"variant with inactive words");
        const NV2ACombinerState *full=d3d8_combiners_nv2a_state();
        require_probe(full && full==view && full->final_c1==0x20314253,"late expansion preserves uniforms");
        if(full)for(size_t j=0;j<sizeof *full;++j)
            digest=(digest^((const uint8_t*)full)[j])*16777619u;
        d3d8_combiners_clear_nv2a();
        require_probe(!d3d8_combiners_binding(&program) && program==PC_MAT_DYNAMIC &&
                      !d3d8_combiners_nv2a_state(),"clearing material clears the binding");
        c=cases[i];
        unsigned n=c.control&15;
        DWORD *words[]={&c.control,&c.program,&c.final0,&c.final1,c.rgb,c.alpha,c.rgb_out,c.alpha_out};
        for(unsigned w=0;w<8;++w)for(unsigned j=0;j<(w<4?1:n);++j)
            for(unsigned bit=0;bit<32;++bit) {
                words[w][j]^=1u<<bit;
                bad+=pc_material_identify(c.rgb,c.alpha,c.rgb_out,c.alpha_out,c.control,
                                          c.final0,c.final1,c.program)!=PC_MAT_DYNAMIC;
                words[w][j]^=1u<<bit;
                ++mutations;
            }
    }
    require_probe(mutations && !bad,"single-bit changes must not select an unrelated shader");
    printf("Material state=%08x mutations=%u rejected=%u\n",digest,mutations,mutations-bad);
}

static uint64_t material_bind_benchmark(void)
{
    DWORD a[8]={0},b[8]={0};
    uint64_t start=SDL_GetTicksNS();
    for(unsigned i=0;i<32768;++i) {
        const MaterialCase *c=cases+(i%(sizeof cases/sizeof cases[0]));
        a[0]=i;
        b[1]=i*17u;
        d3d8_combiners_set_nv2a(c->rgb,c->alpha,c->rgb_out,c->alpha_out,a,b,c->control,
                                c->final0,c->final1,i,0,c->program);
        if(d3d8_combiners_binding(NULL)->final_c0!=i)abort();
    }
    return SDL_GetTicksNS()-start;
}

static int run_materials(int reference,const char *path)
{
    PcVkTexture *textures[4]={0};
    DWORD faces[6*16];
#ifdef _WIN32
    _putenv_s("TOPSPIN_NATIVE_MATERIALS",reference?"0":"1");
#else
    setenv("TOPSPIN_NATIVE_MATERIALS",reference?"0":"1",1);
#endif
    if(!pc_vk_open_canvas(64,32))return 3;
    FILE *out=fopen(path,"wb");
    if(!out)return 4;
    for(unsigned i=0;i<4;++i) {
        textures[i]=pc_vk_texture_create(4,4,D3DFMT_A8R8G8B8,1);
        for(unsigned j=0;j<16;++j)faces[j]=0x45110247u+i*0x012ba1d5u+j*0x0ad94723u;
        if(!textures[i] || pc_vk_texture_update(textures[i],faces,64,1)<0)return 5;
        pc_vk_sampler_address(i,D3DTADDRESS_CLAMP,D3DTADDRESS_CLAMP);
        pc_vk_sampler_filter(i,D3DTEXF_POINT,D3DTEXF_POINT,D3DTEXF_NONE);
    }
    PcVkTexture *cube=pc_vk_cube_create(4,D3DFMT_A8R8G8B8,1);
    for(unsigned j=0;j<96;++j)faces[j]=0x6935178au+j*0x0077332au;
    if(!cube || pc_vk_cube_update(cube,faces,sizeof faces,64)<0)return 6;
    material_state_checks(reference);
    uint64_t binding=material_bind_benchmark();
    uint64_t start=SDL_GetTicksNS();
    unsigned before=fragment_emissions;
    for(unsigned i=0;i<sizeof cases/sizeof cases[0];++i) {
        for(unsigned k=0;k<4;++k) {
            int is_cube=((cases[i].program>>(k*5))&31u)==3 && k==2;
            if(!pc_vk_texture_bind(k,is_cube?cube:textures[k]))return 7;
        }
        for(unsigned pass=0;pass<3;++pass) {
            if(!material_tile(cases+i,pass))return 8;
            PcVkPixels p=snapshot();
            unsigned painted=0;
            for(unsigned y=0;y<32;++y) {
                const uint8_t *row=p.rgba+y*p.pitch;
                if(fwrite(row,1,64*4,out)!=64*4)return 9;
                for(unsigned x=0;x<64;++x)painted+=memcmp(row+4*x,"\x17\x22\x31\xff",4)!=0;
            }
            if(!pass)require_probe(painted>1500,"material must paint the canvas");
        }
    }
    printf("Material bindings_ns=%llu draw_read_ns=%llu\n",(unsigned long long)binding,
           (unsigned long long)(SDL_GetTicksNS()-start));
    if(fclose(out))return 10;
    printf("Material frames=27 generated=%u\n",fragment_emissions-before);
    require_probe(fragment_emissions-before==(reference?9u:0u),"unexpected fragment translations");
    /* A changed operation, a color key and a differing bound image type
     * must never reuse a specialization identified solely by stage count. */
    MaterialCase other=cases[0];
    other.rgb[0]^=0x01000000;
    before=fragment_emissions;
    require_probe(material_tile(&other,0) && fragment_emissions>before,"different RGB source");
    d3d8_combiners_set_texture_control(0,3,0xffac81e9,1);
    before=fragment_emissions;
    require_probe(material_tile(cases,0) && fragment_emissions>before,"keyed texture");
    d3d8_combiners_set_texture_control(0,0,0,0);
    require_probe(pc_vk_texture_bind(2,cube) && material_tile(cases+1,0),"restore cube");
    before=fragment_emissions;
    require_probe(pc_vk_texture_bind(2,textures[2]) && material_tile(NULL,0) &&
                  fragment_emissions>before,"cube replaced with 2D");
    snapshot();
    d3d8_combiners_clear_nv2a();
    for(unsigned k=0;k<4;++k) {
        pc_vk_texture_bind(k,NULL);
        pc_vk_texture_release(textures[k]);
    }
    pc_vk_texture_release(cube);
    printf("%d of %d material checks failed\n",failures,checks);
    return failures!=0;
}
