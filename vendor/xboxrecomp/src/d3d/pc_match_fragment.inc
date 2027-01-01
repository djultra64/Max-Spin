/* Game fragment compiler. djultra64
 * Bind the PC uniform layout directly. Keep texture reads and stage arithmetic
 * distinct so a texture view change never reuses an incompatible sampler.
 * Every expression uses constant indices; shaderc can eliminate unused lanes. */
#include "pc_shader_text.h"

#include "pc_surface_plan.h"

static int match_sample(PcShaderText *s,const PcSurfacePlan *m,unsigned i,int kind)
{
    const PcSurfaceSampler *sample=&m->samples[i];
    if (kind==MATCH_NO_TEX) return 1;
    if (kind==MATCH_COORD) {
        pc_shader_line(s,"r[%u]=saturate(input.tc%u);\n",8+i,i);
        return 1;
    }
    if (kind==MATCH_DOT || kind==MATCH_DEPENDENT) {
        const unsigned from=sample->from,mapping=sample->signed_dot;
        pc_shader_line(s,"float dp%u=dot(input.tc%u.xyz,",i,i);
        pc_shader_line(s,mapping ? "(r[%u].rgb*255-128)/127);\n" : "r[%u].rgb);\n",8+from);
        if (kind==MATCH_DOT) return 1;
        pc_shader_line(s,"float2 uv%u=float2(dp%u,dp%u);\n",i,i-1,i);
    } else if (kind==MATCH_UV) {
        pc_shader_line(s,"float2 uv%u=input.tc%u.xy",i,i);
        if (sample->project) pc_shader_line(s,"/input.tc%u.w",i);
        pc_shader_line(s,";\n");
    } else {
        pc_shader_line(s,"float3 uv%u=input.tc%u.xyz",i,i);
        if (kind==MATCH_VOLUME) pc_shader_line(s,"/input.tc%u.w",i);
        pc_shader_line(s,";\n");
    }
    if (sample->width)
        pc_shader_line(s,"uv%u/=float2(%u,%u);\n",i,sample->width,sample->height);
    /* The coverage and contour variants attach at this sample. */
    pc_shader_line(s,"    float4 r_t%u = tex%u.Sample(samp%u, uv%u);\n",i,i,i,i);
    if (sample->shadow) {
        static const char *const cmp[]={"","<","==","<=",">","!=",">=",""};
        unsigned f=sample->shadow-1;
        if (!f || f==7) pc_shader_line(s,"r_t%u=%u;\n",i,f==7);
        else {
            pc_shader_line(s,"r_t%u=(r_t%u.r %s ",i,i,cmp[f]);
            if (sample->depth_reference) pc_shader_line(s,"saturate(input.tc%u.z/input.tc%u.w/65535.0)",i,i);
            else pc_shader_line(s,"0.0");
            pc_shader_line(s,")?1.0:0.0;\n");
        }
    }
    pc_shader_line(s,"r[%u]=expand_sample(r_t%u,alpha_only[%u]);\n",8+i,i,i);
    if (sample->keyed) {
        unsigned key=sample->key;
        pc_shader_line(s,"if(all((uint4)floor(saturate(r[%u])*255+0.5)==uint4(%u,%u,%u,%u))) discard;\n",
                       8+i,(key>>16)&255,(key>>8)&255,key&255,key>>24);
    }
    return 1;
}

static void match_read(PcShaderText *s,const PcSurfaceRead *a,int alpha)
{
    static const char *const ops[]={
        "max(%s,0.0)","max(1.0-%s,0.0)","(2.0*max(%s,0.0)-1.0)","(1.0-2.0*max(%s,0.0))",
        "(max(%s,0.0)-0.5)","(0.5-max(%s,0.0))","%s","(-%s)"
    };
    const char *channel=alpha ? (a->alpha_rep?"a":"b") : (a->alpha_rep?"aaa":"rgb");
    char src[32];
    snprintf(src,sizeof src,"r[%u].%s",(unsigned)a->reg&15,channel);
    pc_shader_line(s,ops[(unsigned)a->mapping&7],src);
}

static void match_products(PcShaderText *s,const PcSurfaceRead input[4],
                           const PcSurfaceWrite *output,int alpha)
{
    const char *type=alpha?"float":"float3";
    const char lane=alpha?'a':'p';
    for(unsigned i=0;i<2;++i) {
        int dot=!alpha && (i?output->cd_dot:output->ab_dot);
        pc_shader_line(s,"%s %c%u=%s",type,lane,i,dot?"dot(":"");
        match_read(s,input+2*i,alpha);
        pc_shader_line(s,dot?",":"*");
        match_read(s,input+2*i+1,alpha);
        pc_shader_line(s,dot?");\n":";\n");
    }
    pc_shader_line(s,"%s %c2=%s%c0%s%c1;\n",type,lane,output->mux_sum?"r[12].a>=0.5?":"",
                   lane,output->mux_sum?":":"+",lane);
}

static void match_commit(PcShaderText *s,const PcSurfaceWrite *output,int alpha)
{
    const unsigned dest[]={output->ab_dst,output->cd_dst,output->sum_dst};
    const unsigned blue[]={output->ab_blue_to_alpha,output->cd_blue_to_alpha,0};
    static const char *const map[]={"%c%u","%c%u-0.5","%c%u*2","(%c%u-0.5)*2","%c%u*4","%c%u*0.5"};
    unsigned scale=output->output_map;
    for (unsigned i=0;i<3;++i) {
        unsigned at=dest[i];
        if (!at || at>=16) continue;
        pc_shader_line(s,"r[%u].%s=clamp(",at,alpha?"a":"rgb");
        pc_shader_line(s,map[scale<6?scale:0],alpha?'a':'p',i);
        pc_shader_line(s,",-1.0,1.0);\n");
        if (!alpha && blue[i]) pc_shader_line(s,"r[%u].a=r[%u].b;\n",at,at);
    }
}

static int match_fragment(const PcSurfacePlan *m,char *buffer,int capacity)
{
    if (!m || m->num_stages>8) return -1;
    PcShaderText text={buffer,capacity,0}, *s=&text;
    int kind[4];
    for (unsigned i=0;i<4;++i) {
        kind[i]=m->samples[i].kind;
        if (kind[i]==MATCH_NO_TEX || kind[i]==MATCH_COORD || kind[i]==MATCH_DOT) continue;
        const char *shape=kind[i]==MATCH_CUBE?"Cube":kind[i]==MATCH_VOLUME?"3D":"2D";
        pc_shader_line(s,"Texture%s tex%u:register(t%u);SamplerState samp%u:register(s%u);\n",shape,i,i,i,i);
    }
    pc_shader_line(s,"%s",pc_match_surface_inputs);
    pc_shader_line(s,"float4 r[16]; [unroll] for(int j=0;j<16;++j) r[j]=0;\n"
                     "r[3]=float4(fog_color.rgb,saturate(input.fog));r[4]=input.color0;r[5]=input.color1;\n");
    for (unsigned i=0;i<4;++i) if (!match_sample(s,m,i,kind[i])) return -1;
    pc_shader_line(s,"r[12]=r[8];\n");
    for (int i=0;i<m->num_stages;++i) {
        pc_shader_line(s,"{\nr[1]=c0[%d];r[2]=c1[%d];\n",i,i);
        /* Both products, both sums and the mux sample the pre-stage values. */
        match_products(s,m->stages[i].rgb_input,&m->stages[i].rgb_output,0);
        match_products(s,m->stages[i].alpha_input,&m->stages[i].alpha_output,1);
        match_commit(s,&m->stages[i].rgb_output,0);
        match_commit(s,&m->stages[i].alpha_output,1);
        pc_shader_line(s,"}\n");
    }
    pc_shader_line(s,"r[1]=fc0;r[2]=fc1;\n");
    for (unsigned i=4;i<=5;++i) {
        pc_shader_line(s,"float4 f%u=float4(",i);
        match_read(s,&m->final_input[i],0);
        pc_shader_line(s,",");
        match_read(s,&m->final_input[i],1);
        pc_shader_line(s,");\n");
    }
    pc_shader_line(s,"r[14]=f4*f5;r[15]=saturate(r[5]+r[12]);\n");
    for (unsigned i=0;i<4;++i) {
        pc_shader_line(s,"float3 f%u=",i);
        match_read(s,&m->final_input[i],0);
        pc_shader_line(s,";\n");
    }
    pc_shader_line(s,"float4 result=float4(saturate(f3+f0*f1+(1.0-f0)*f2),");
    match_read(s,&m->final_input[6],1);
    pc_shader_line(s,");\n%s",m->alpha_test?PS_ALPHA_TAIL:PS_FIXED_TAIL);
    return text.size;
}
