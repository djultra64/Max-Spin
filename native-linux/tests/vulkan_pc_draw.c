/* Color and stencil passes with the real adapter, synthetic vertices only.
 * No title, input or window. Own work: djultra64. */
#include "d3d/pc_vulkan.h"
#include "d3d/pc_texture_bytes.h"
#include "d3d/d3d8_xbox.h"
#include "d3d/d3d8_combiners.h"
#include "nv2a/nv2a_pgraph_d3d11.h"
#include "nv2a/nv2a_regs.h"
#include "kernel/resource_epoch_api.h"
#include "kernel/nv2a_vsh_interp.h"
#include <vulkan/vulkan.h>
#include "d3d/pc_pipeline_cache.h"
#include <SDL3/SDL_timer.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int xbox_ContiguousEpoch(uint32_t a,uint32_t b,uint32_t *c,uint32_t *d,uint64_t *e)
{ (void)a;(void)b;(void)c;(void)d;(void)e;return 0; }
int xbox_Nv2aDrainSnapshot(XboxNv2aDrainState *s) { (void)s;return 0; }
int nv2a_executor_is_owner(void) { return 0; }
/* This fixture exercises transformed geometry. Calling the original
 * vertex-program compiler would invalidate the comparison. */
int nv2a_vsh_emit_hlsl(char *p,int n,uint32_t *u) { (void)p;(void)n;(void)u;abort(); }
uint32_t pc_match_vertex_info(uint32_t *hash,int *writes) { (void)hash;(void)writes;abort(); }
int pc_match_vertex_shader(char *p,int n,uint32_t *u) { (void)p;(void)n;(void)u;abort(); }
uint32_t nv2a_vsh_program_hash(void) { abort(); }
const Nv2aVshInstruction *nv2a_vsh_program_data(uint32_t *v,uint32_t *s)
{ (void)v;(void)s;abort(); }
const float *nv2a_vsh_constants(uint32_t *v) { (void)v;abort(); }

static int failures,checks,legacy_requests;
static unsigned pipeline_calls,fail_pipeline;
VKAPI_ATTR VkResult VKAPI_CALL __real_vkCreateGraphicsPipelines(VkDevice,VkPipelineCache,
        uint32_t,const VkGraphicsPipelineCreateInfo*,const VkAllocationCallbacks*,VkPipeline*);
VKAPI_ATTR VkResult VKAPI_CALL __wrap_vkCreateGraphicsPipelines(VkDevice device,VkPipelineCache cache,
        uint32_t count,const VkGraphicsPipelineCreateInfo *info,const VkAllocationCallbacks *allocator,
        VkPipeline *out)
{
    ++pipeline_calls;
    if(fail_pipeline){
        --fail_pipeline;
        memset(out,0,count*sizeof *out);
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    return __real_vkCreateGraphicsPipelines(device,cache,count,info,allocator,out);
}
static unsigned fragment_emissions;
static unsigned emitted_fragments(void)
{
    PcVkMatchStats stats;
    if (!pc_vk_match_stats(&stats)) return fragment_emissions;
    if (stats.shader_errors || fragment_emissions) abort();
    return (unsigned)stats.fragment_sources;
}
int __real_d3d8_combiners_generate_hlsl(const NV2ACombinerState *,char *,int);
int __wrap_d3d8_combiners_generate_hlsl(const NV2ACombinerState *state,char *text,int capacity)
{
    if (pc_vk_match_stats(NULL)) abort();
    ++fragment_emissions;
    return __real_d3d8_combiners_generate_hlsl(state,text,capacity);
}
IDirect3DDevice8 *__real_xbox_GetD3DDevice(void);
IDirect3DDevice8 *__wrap_xbox_GetD3DDevice(void)
{
    ++legacy_requests;
    return __real_xbox_GetD3DDevice();
}
static void method(uint32_t offset,uint32_t value)
{
    if (!pgraph_d3d11_method(0,offset,value)) {
        fprintf(stderr,"FAIL method 0x%x\n",offset);
        exit(2);
    }
}
static void clear(uint32_t color)
{
    method(NV097_SET_COLOR_CLEAR_VALUE,color);
    method(NV097_SET_ZSTENCIL_CLEAR_VALUE,0xffffff00);
    method(NV097_CLEAR_SURFACE,0xf3);
}
static void rectangle(unsigned x1,unsigned x2,uint32_t color)
{
    PgraphReadyVertex vertices[4] = {
        {.x=x1,.y=0}, {.x=x2,.y=0}, {.x=x2,.y=32}, {.x=x1,.y=32}
    };
    for (int i=0;i<4;++i) {
        vertices[i].color=color;
        vertices[i].fog=vertices[i].w=1;
        vertices[i].u=vertices[i].v=8.5f/16;
    }
    pgraph_d3d11_draw_ready(8,vertices,4);
}

static PcVkPixels snapshot(void)
{
    PcVkFrame frame;
    PcVkPixels pixels;
    if (pc_vk_present(&frame)!=PC_VK_OFFSCREEN || !pc_vk_read_rgba(&frame,&pixels)) {
        fputs("FAIL snapshot\n",stderr);
        exit(3);
    }
    return pixels;
}
static void pixel(const char *name,PcVkPixels pixels,unsigned x,unsigned y,uint32_t expected)
{
    const unsigned char *p=pixels.rgba+y*pixels.pitch+4*x;
    uint32_t argb=((uint32_t)p[3]<<24)|(p[0]<<16)|(p[1]<<8)|p[2];
    checks++;
    if (argb!=expected) {
        fprintf(stderr,"FAIL %s (%u,%u) ARGB=%08x expected=%08x\n",name,x,y,argb,expected);
        failures++;
    }
}
static void masks(void)
{
    clear(0xff002288);
    rectangle(0,32,0x7fffee11);
    PcVkPixels p=snapshot();
    pixel("RGBA control",p,8,12,0x7fffee11);
    pixel("clear control",p,52,12,0xff002288);

    clear(0xff002288);
    method(NV097_SET_COLOR_MASK,0x01000000);
    rectangle(0,32,0x40ff0000);
    p=snapshot();
    pixel("alpha only",p,8,12,0x40002288);
    pixel("alpha outside",p,52,12,0xff002288);

    method(NV097_SET_DEPTH_TEST_ENABLE,1);
    method(NV097_SET_DEPTH_MASK,1);
    rectangle(32,64,0x80ff0000);
    method(NV097_SET_DEPTH_TEST_ENABLE,0);
    p=snapshot();
    pixel("alpha with depth",p,52,12,0x80002288);
    method(NV097_SET_COLOR_MASK,0x00000100);
    rectangle(32,64,0xffffffff);
    p=snapshot();
    pixel("green only",p,52,12,0x8000ff88);

    /* Populate stencil with no color or depth write. The following draw
     * only passes where the first rectangle wrote reference 7. */
    clear(0xff0000ff);
    method(NV097_SET_COLOR_MASK,0);
    method(0x032c,1);
    method(0x0360,0xff);
    method(0x0364,0x0207); /* always */
    method(0x0368,7);
    method(0x0378,0x1e01); /* replace on pass */
    rectangle(16,48,0xffff0000);
    method(0x0364,0x0202); /* equal */
    method(0x0378,0x1e00);
    method(0x0360,0);
    method(NV097_SET_COLOR_MASK,0x01010101);
    rectangle(0,64,0xff00ff00);
    p=snapshot();
    pixel("stencil outside left",p,8,12,0xff0000ff);
    pixel("stencil only",p,32,12,0xff00ff00);
    pixel("stencil outside right",p,52,12,0xff0000ff);
    method(0x032c,0);
}

static void topology(void)
{
    static const struct {
        unsigned mode,count;
        unsigned corners[6];
    } shapes[]={
        {5,6,{0,1,2,0,2,3}}, {6,4,{0,1,3,2}}, {7,4,{0,1,2,3}},
        {8,4,{0,1,2,3}}, {9,4,{0,1,3,2}}, {10,4,{0,1,2,3}}
    };
    PgraphReadyVertex square[4]={
        {.x=8,.y=4}, {.x=56,.y=4}, {.x=56,.y=28}, {.x=8,.y=28}};
    for (unsigned i=0;i<4;i++) {
        square[i].w=square[i].fog=1;
        square[i].color=0xff22bb88;
    }
    for (unsigned i=0;i<sizeof shapes/sizeof shapes[0];++i) {
        PgraphReadyVertex vertices[6];
        for (unsigned j=0;j<shapes[i].count;j++) vertices[j]=square[shapes[i].corners[j]];
        clear(0xff000000);
        pgraph_d3d11_draw_ready(shapes[i].mode,vertices,shapes[i].count);
        PcVkPixels p=snapshot();
        unsigned mismatches=0;
        for (unsigned y=0;y<32;++y) for (unsigned x=0;x<64;++x) {
            const char *expected=(x>=8 && x<56 && y>=4 && y<28) ?
                "\x22\xbb\x88\xff" : "\x00\x00\x00\xff";
            mismatches+=memcmp(p.rgba+p.pitch*y+x*4,expected,4)!=0;
        }
        checks++;
        if (mismatches) {
            failures++;
            fprintf(stderr,"FAIL primitive %u, %u pixels differ\n",shapes[i].mode,mismatches);
        }
    }
}

static unsigned uploads(void)
{
    PgraphD3D11Stats stats;
    pgraph_d3d11_get_stats(&stats);
    return stats.textures_uploaded;
}

static void changing_texture(void)
{
    uint32_t source[16*16];
    const uint32_t address=0x00800000,format=D3DFMT_LIN_A8R8G8B8;
    for(unsigned i=0;i<256;++i) source[i]=0xff0000ff;
    pgraph_d3d11_bind_stage(0);
    unsigned before=uploads();
    clear(0xff000000);
    if(!pgraph_d3d11_set_texture_ready(address,source,16,16,format)) exit(4);
    pgraph_d3d11_set_texture_address(3,3);
    pgraph_d3d11_set_texture_filter(0x01010000);
    rectangle(0,32,0xffffffff);
    /* Change only the texel under the centre of the quad. The old sparse
     * signature skipped it even after the timer expired. Both draws must
     * see their own texture contents without a CPU wait or Present. */
    source[8*16+8]=0xffff0000;
    if(!pgraph_d3d11_set_texture_ready(address,source,16,16,format)) exit(5);
    rectangle(32,64,0xffffffff);
    PcVkPixels p=snapshot();
    pixel("before texture change",p,10,10,0xff0000ff);
    pixel("after single texel change",p,44,10,0xffff0000);
    for(unsigned i=0;i<30;++i)
        if(!pgraph_d3d11_set_texture_ready(address,source,16,16,format)) exit(6);
    checks++;
    if(uploads()!=before+2) {
        fprintf(stderr,"FAIL expected two uploads, got %u\n",uploads()-before);
        failures++;
    }
    rectangle(0,64,0xffffffff);
    pixel("texture in following frame",snapshot(),10,10,0xffff0000);
    pgraph_d3d11_unbind_stage(0);
}

static void require_probe(int ok,const char *name)
{
    checks++;
    if(!ok) {
        fprintf(stderr,"FAIL %s\n",name);
        failures++;
    }
}

/* Exercise pressure without forcing a thousand expensive driver compiles.
 * Tokens are synthetic. The retry below also covers the real driver path. */
enum { PIPE_VARIANTS=PC_PIPE_RESIDENT+257 };
static unsigned made,retired;
static unsigned char alive[PIPE_VARIANTS+2];
static VkPipeline make_token(const PipeKey *key)
{
    (void)key;
    if(made>=PIPE_VARIANTS+1) return VK_NULL_HANDLE;
    alive[++made]=1;
    return (VkPipeline)(uintptr_t)made;
}
static void retire_token(VkPipeline pipe)
{
    uintptr_t token=(uintptr_t)pipe;
    if(token<1||token>made||!alive[token]){ failures++; return; }
    retired++;
    alive[token]=0;
}
static void pipeline_pressure(void)
{
    PcPipelineCache cache={0};
    PipeKey k={0};
    int ok=1;
    for(unsigned i=1;i<=PIPE_VARIANTS;i++){
        k.vs=i;
        if((uintptr_t)pc_pipeline_get(&cache,&k,make_token)!=i) ok=0;
    }
    require_probe(ok && !retired && cache.count==PIPE_VARIANTS,"all pending pipelines survive overflow");
    pc_pipeline_trim_idle(&cache,0,retire_token);
    require_probe(!retired && cache.count==PIPE_VARIANTS,"pressure preserves unsubmitted commands");
    k.vs=1;
    VkPipeline first=pc_pipeline_get(&cache,&k,make_token);
    PcPipeEntry *borrowed=cache.oldest->newer; /* token 3 */
    borrowed->borrowed=1;
    pc_pipeline_submitted(&cache);
    pc_pipeline_retire(&cache,PC_PIPE_RESIDENT,retire_token);
    require_probe(retired==257 && cache.count==PC_PIPE_RESIDENT && alive[1] && !alive[2] && alive[3] &&
                  pc_pipeline_get(&cache,&k,make_token)==first,"fenced eviction preserves recently used state");
    k.vs=2;
    require_probe((uintptr_t)pc_pipeline_get(&cache,&k,make_token)==PIPE_VARIANTS+1,
                  "recreate an evicted state");
    pc_pipeline_trim_idle(&cache,0,retire_token);
    require_probe(cache.count==3 && alive[1] && alive[3] && alive[PIPE_VARIANTS+1],
                  "pressure preserves new, rebound and borrowed handles");
    pc_pipeline_submitted(&cache);
    pc_pipeline_retire(&cache,0,retire_token);
    require_probe(cache.count==1 && cache.oldest==borrowed && cache.newest==borrowed && alive[3],
                  "scene handle survives retirement of other pipelines");
    borrowed->borrowed=0;
    pc_pipeline_retire(&cache,0,retire_token);
    require_probe(retired==made && !cache.count && !cache.oldest && !cache.newest,"pipeline lifetime balance");
}

static void transient_pipeline_failure(void)
{
    const PcVkScreenVertex tri[]={
        {.x=0,.y=0,.color=0xff51ba0c,.w=1,.fog=1},
        {.x=40,.y=0,.color=0xff51ba0c,.w=1,.fog=1},
        {.x=0,.y=32,.color=0xff51ba0c,.w=1,.fog=1}};
    PcVkMaterial m={.color_mask=15,.cull=D3DCULL_NONE,.depth_test=1,.depth_func=D3DCMP_ALWAYS};
    require_probe(pc_vk_set_material(&m) &&
                  pc_vk_clear(NULL,PC_VK_CLEAR_COLOR|PC_VK_CLEAR_DEPTH,0xff112233,1,0),"setup retry");
    unsigned before=pipeline_calls;
    fail_pipeline=2;
    require_probe(!pc_vk_draw_screen(PC_VK_TRIANGLES,tri,3,1) && !fail_pipeline,
                  "repeated driver creation failure reaches caller after one retry");
    pixel("failed draw leaves target unchanged",snapshot(),4,4,0xff112233);
    fail_pipeline=1;
    require_probe(pc_vk_draw_screen(PC_VK_TRIANGLES,tri,3,1) && !fail_pipeline,
                  "single driver failure recovered in the same frame");
    pixel("drawing recovers after driver failure",snapshot(),4,4,0xff51ba0c);
    require_probe(pc_vk_draw_screen(PC_VK_TRIANGLES,tri,3,1) && pipeline_calls==before+4,
                  "successful pipeline reused on next frame");
    (void)snapshot();
}

static void texture_comparison(void)
{
    uint8_t src[640],copy[640];
    int exact=1;
    memset(src,0xab,sizeof src);
    memset(copy,0xab,sizeof copy);
    for(size_t n=0;n<=513 && exact;++n) {
        uint8_t *a=src+n%32,*b=copy+31-n%32;
        for(size_t i=0;i<=n;++i) {
            b[i]^=(uint8_t)(1u<<(i%8));
            /* i==n is a changed byte in the next row or mip, outside the span. */
            if(pc_texture_equal(a,b,n)!=(i==n)) exact=0;
            b[i]^=(uint8_t)(1u<<(i%8));
        }
    }
    require_probe(exact,"exact unaligned comparisons and short tails");
}

static void mip_chains(void)
{
    /* Each DXT1 block selects endpoint zero. A 1x1 mip still needs all eight bytes. */
    uint16_t chain[(16+4+1+1+1)*4]={0};
    for(unsigned i=0;i<sizeof chain/sizeof chain[0];i+=4) chain[i]=0x001f;
    unsigned before=uploads();
    const unsigned addr=0x810000,fmt=D3DFMT_DXT1;
    clear(0xff000000);
    require_probe(pgraph_d3d11_set_texture_mips_ready(addr,chain,16,16,fmt,5),"DXT chain");
    pgraph_d3d11_set_texture_filter(0x01010000);
    rectangle(0,32,0xffffffff);
    chain[4*(2*4+2)]=0xf800;
    require_probe(pgraph_d3d11_set_texture_mips_ready(addr,chain,16,16,fmt,5),"DXT block");
    rectangle(32,64,0xffffffff);
    PcVkPixels pixels=snapshot();
    pixel("previous DXT block",pixels,14,14,0xff0000ff);
    pixel("modified DXT block",pixels,48,14,0xffff0000);
    chain[sizeof chain/sizeof chain[0]-1]=1;
    require_probe(pgraph_d3d11_set_texture_mips_ready(addr,chain,16,16,fmt,5) &&
                  pgraph_d3d11_set_texture_mips_ready(addr,chain,16,16,fmt,5) &&
                  uploads()==before+3,"detect final block of final mip once");
    require_probe(!pgraph_d3d11_set_texture_mips_ready(addr,chain,16,16,fmt,6),"reject extra mip");
    pgraph_d3d11_unbind_stage(0);
}

static void indexed_graphics(void)
{
    const uint32_t addr=0x830000,colors=0x910000;
    static unsigned char source[512*256];
    uint32_t pal[32]={0xff0000ff,0xffff0000,0xff00ff00};
    unsigned before=uploads();
    source[0]=0;
    clear(0xff000000);
    require_probe(pgraph_d3d11_set_indexed_texture_ready(addr,source,1,1,colors,pal,32,NULL),
                  "indexed 1x1");
    rectangle(0,32,0xffffffff);
    source[0]=1;
    require_probe(pgraph_d3d11_set_indexed_texture_ready(addr,source,1,1,colors,pal,32,NULL),
                  "single changed index");
    rectangle(32,64,0xffffffff);
    PcVkPixels p=snapshot();
    pixel("old index",p,10,10,0xff0000ff);
    pixel("new index",p,48,10,0xffff0000);
    pal[1]=0xffffff00;
    require_probe(pgraph_d3d11_set_indexed_texture_ready(addr,source,1,1,colors,pal,32,NULL),
                  "in-place palette edit");
    rectangle(0,32,0xffffffff);
    pixel("new lookup color",snapshot(),10,10,0xffffff00);
    pal[27]=0xff333333;
    require_probe(pgraph_d3d11_set_indexed_texture_ready(addr,source,1,1,colors,pal,32,NULL) &&
                  uploads()==before+3,"unused palette color needs no GPU upload");
    source[0]=0;
    require_probe(pgraph_d3d11_set_indexed_texture_ready(addr,source,512,256,colors,pal,32,NULL),
                  "large indexed overlay");
    source[131]=2;
    uint32_t *out=NULL;
    int changed=pgraph_d3d11_set_indexed_texture_ready(addr,source,512,256,colors,pal,32,&out);
    unsigned green=0;
    if(out) for(unsigned i=0;i<sizeof source;++i) green+=out[i]==0xff00ff00;
    require_probe(changed && green==1 && uploads()==before+5,"one changed pixel in 128 KiB");
    free(out);
    require_probe(pgraph_d3d11_set_indexed_texture_ready(addr,source,512,256,colors,pal,32,&out)
                  && !out && uploads()==before+5,"indexed cache hit");
    free(out);
    source[131]=32;
    require_probe(pgraph_d3d11_set_indexed_texture_ready(addr,source,512,256,colors,pal,32,&out)
                  && out && uploads()==before+6,"unmapped index");
    unsigned transparent=0;
    if(out) for(unsigned i=0;i<sizeof source;++i) transparent+=!out[i];
    require_probe(transparent==1,"out-of-range lookup is transparent");
    free(out);
    require_probe(!pgraph_d3d11_set_indexed_texture_ready(addr,source,512,256,colors,pal,257,NULL),
                  "reject oversized palette");
    require_probe(!pgraph_d3d11_set_indexed_texture_ready(addr,source,511,256,colors,pal,32,NULL),
                  "reject invalid index layout");
    pgraph_d3d11_unbind_stage(0);
    (void)snapshot();
}

static void reflecting_texture(void)
{
    enum { edge=8, levels=4, stride=384, face_bytes=(64+16+4+1)*4 };
    unsigned char data[6*stride];
    memset(data,0x77,sizeof data);
    const uint32_t addr=0x820000,fmt=D3DFMT_A8R8G8B8;
    unsigned before=uploads();
    require_probe(pgraph_d3d11_set_cube_texture_ready(addr,data,edge,fmt,levels,stride) &&
                  uploads()==before+1,"cube with six padded faces");
    data[face_bytes+1]^=1;
    require_probe(pgraph_d3d11_set_cube_texture_ready(addr,data,edge,fmt,levels,stride) &&
                  uploads()==before+1,"ignore padding between faces");
    data[2*stride+23]^=1;
    require_probe(pgraph_d3d11_set_cube_texture_ready(addr,data,edge,fmt,levels,stride) &&
                  uploads()==before+2,"in-place edit to one face");
    data[5*stride+face_bytes-1]^=1;
    require_probe(pgraph_d3d11_set_cube_texture_ready(addr,data,edge,fmt,levels,stride) &&
                  uploads()==before+3,"last byte of final face mip");
    require_probe(pgraph_d3d11_set_cube_texture_ready(addr,NULL,edge,fmt,levels,stride) &&
                  uploads()==before+3,"reuse cube without pixels");
    require_probe(!pgraph_d3d11_set_cube_texture_ready(addr,data,edge,fmt,levels,256),
                  "reject overlapping cube faces");
    pgraph_d3d11_unbind_stage(0);
    (void)snapshot();
}

static void perspective(void)
{
    PgraphReadyVertex corners[]={
        {.x=0,.y=0,.color=0xffff0000,.w=1,.fog=1},
        {.x=64,.y=0,.color=0xff0000ff,.w=4,.fog=1},
        {.x=64,.y=32,.color=0xff0000ff,.w=4,.fog=1},
        {.x=0,.y=32,.color=0xffff0000,.w=1,.fog=1}
    };
    clear(0xff000000);
    pgraph_d3d11_draw_ready(8,corners,4);
    PcVkPixels p=snapshot();
    int incorrect=0;
    for(unsigned x=0;x<64;++x) {
        const unsigned char *texel=p.rgba+16*p.pitch+x*4;
        double t=(x+0.5)/64.0;
        int blue=(int)(255.0*(t/4.0)/(1.0-t+t/4.0)+0.5);
        if(abs(texel[0]-(255-blue))>1 || abs(texel[2]-blue)>1 || texel[1] || texel[3]!=255)
            ++incorrect;
    }
    require_probe(!incorrect,"perspective-correct interpolation across a receding quad");
    PgraphReadyVertex crossing[]={
        {.x=16,.y=4,.color=0xff00ff00,.w=1,.fog=1},
        {.x=16,.y=28,.color=0xff00ff00,.w=1,.fog=1},
        {.x=0,.y=16,.color=0xff00ff00,.w=-1,.fog=1}
    };
    clear(0xff000000);
    pgraph_d3d11_draw_ready(5,crossing,3);
    p=snapshot();
    pixel("camera crossing outside",p,8,16,0xff000000);
    pixel("camera crossing inside",p,50,16,0xff00ff00);
    clear(0xff000000);
    for(unsigned i=0;i<4;++i) {
        corners[i].w=-1;
        corners[i].x=corners[i].x?55.5f:8.5f;
        corners[i].y=corners[i].y?24.5f:7.5f;
    }
    pgraph_d3d11_draw_ready(8,corners,4);
    pgraph_d3d11_draw_ready(3,corners,4);
    pgraph_d3d11_draw_ready(1,corners,4);
    p=snapshot();
    incorrect=0;
    for(unsigned y=0;y<32;++y) for(unsigned x=0;x<64;++x)
        incorrect+=memcmp(p.rgba+p.pitch*y+4*x,"\0\0\0\xff",4)!=0;
    require_probe(!incorrect,"geometry behind camera must not cover the screen");
}

static void color_animation(void)
{
    DWORD zero[8]={0},factors[8]={0},unused[8]={0};
    unsigned before=emitted_fragments();
    uint32_t color=0;
    clear(0xff000000);
    for(unsigned i=0;i<512;++i) {
        color=0xff000000u+i*0x00001003u;
        factors[0]=0xff100000u+i;
        unused[7]=i; /* one active stage, stage 7 cannot change the program */
        d3d8_combiners_set_nv2a(unused,zero,zero,zero,factors,factors,1,
                               1,0x1100,color,~color,0);
        rectangle(i?32:0,i?64:32,0xffffffff);
    }
    PcVkPixels pixels=snapshot();
    pixel("initial constant",pixels,16,4,0xff000000);
    pixel("animated constant",pixels,44,4,color);
    printf("Fragment sources for 512 color changes: %u\n",emitted_fragments()-before);
    require_probe(emitted_fragments()==before+1,"constant changes rebuilt a fragment program");
    d3d8_combiners_set_nv2a(zero,zero,zero,zero,zero,zero,1,2,0x1200,
                           0xff112233,0xffee7724,0);
    rectangle(0,32,0xffffffff);
    pixel("different combiner",snapshot(),4,4,0xffee7724);
    require_probe(emitted_fragments()==before+2,"program changes need a different fragment source");
    d3d8_combiners_clear_nv2a();
}

static void cache_pressure(void)
{
    const uint32_t color=0xff06a070,fmt=D3DFMT_LIN_A8R8G8B8,addr=0x80010000;
    pgraph_d3d11_init();
    for(unsigned i=0;i<256;i++)
        if(!pgraph_d3d11_set_texture_ready(addr+i*128,&color,1,1,fmt)) exit(7);
    clear(0xff000000);
    /* A newly touched entry must stay hot even if all binds land in one
     * clock tick. Every queued draw retains its image across eviction. */
    if(!pgraph_d3d11_set_texture_ready(addr,NULL,1,1,fmt)) exit(8);
    rectangle(0,32,0xffffffff);
    for(unsigned i=256;i<384;i++)
        if(!pgraph_d3d11_set_texture_ready(addr+i*128,&color,1,1,fmt)) exit(9);
    require_probe(!pgraph_d3d11_set_texture_ready(addr+128,NULL,1,1,fmt),"evict oldest binding");
    require_probe(pgraph_d3d11_set_texture_ready(addr,NULL,1,1,fmt),"keep recently used binding");
    rectangle(32,64,0xffffffff);
    PcVkPixels p=snapshot();
    pixel("queued binding under pressure",p,8,8,color);
    pixel("reused binding under pressure",p,48,8,color);
    PgraphD3D11Stats stats;
    pgraph_d3d11_get_stats(&stats);
    require_probe(stats.textures_cached==256 && stats.texture_evictions==128 &&
                  stats.texture_cache_bytes==256*4,"bounded resident cache");
    pgraph_d3d11_unbind_stage(0);
}

static int ascending_ns(const void *a,const void *b)
{
    uint64_t x=*(const uint64_t *)a,y=*(const uint64_t *)b;
    return (x>y)-(x<y);
}

/* Optional CPU benchmark for the bind path alone. Dimensions and formats
 * are from loading and match diagnostics. Counts are synthetic stress mixes,
 * not a recording of how often the title uses each resource. */
static void bench(int large)
{
    enum { samples=120, faces=11008 };
    static uint8_t tiles[32][4096],maps[16][128*1024],splash[2*1024*1024],cube[6*faces];
    uint64_t times[samples];
    unsigned before=0;
    pgraph_d3d11_init();
    for(int i=-4;i<samples;++i) {
        if(i==0) before=uploads();
        uint64_t t0=SDL_GetTicksNS();
        if(!large) {
            for(int j=0;j<896;++j)
                if(!pgraph_d3d11_set_texture_ready(0x8048a000+(j%32)*4096,tiles[j%32],64,64,
                                                     D3DFMT_DXT3)) exit(11);
            for(int j=0;j<96;++j)
                if(!pgraph_d3d11_set_texture_ready(0x80500000+(j%16)*131072,maps[j%16],512,512,
                                                     D3DFMT_DXT1)) exit(12);
            for(int j=0;j<64;++j)
                if(!pgraph_d3d11_set_cube_texture_ready(0x813d0600,cube,128,D3DFMT_DXT1,8,faces)) exit(13);
        }
        for(int j=0;j<(large?128:8);++j)
            if(!pgraph_d3d11_set_texture_ready(0x81298000,splash,1024,512,D3DFMT_A8R8G8B8)) exit(14);
        uint64_t ns=SDL_GetTicksNS()-t0;
        if(i>=0) times[i]=ns;
        if(i==-4) (void)snapshot();
    }
    qsort(times,samples,sizeof *times,ascending_ns);
    printf("Bind CPU %s (%d samples) p50=%.3f p95=%.3f p99=%.3f ms extra uploads=%u\n",
           large?"128 x 2 MiB":"1064 mixed",samples,times[59]/1e6,times[113]/1e6,times[118]/1e6,
           uploads()-before);
    require_probe(uploads()==before,"no redundant benchmark uploads");
}

#include "vulkan_pc_materials.inc"

int main(int argc,char **argv)
{
    pc_vk_select_match();
    /* A refused pipeline has to reach the caller of that same draw here.
     * topspin_vulkan_pipeline covers the draws held back for the helpers. */
#ifdef _WIN32
    if (_putenv_s("TOPSPIN_HELPERS","0")) return 2;
#else
    if (setenv("TOPSPIN_HELPERS","0",1)) return 2;
#endif
    if(argc==3 && !strcmp(argv[1],"--materials")) return run_materials(0,argv[2]);
    if(argc==3 && !strcmp(argv[1],"--materials-reference")) return run_materials(1,argv[2]);
    if(argc>2 || (argc==2 && strcmp(argv[1],"--bench"))) return 2;
    if (!pc_vk_open_canvas(64,32)) return 2;
    legacy_requests=0;
    pipeline_pressure();
    transient_pipeline_failure();
    pgraph_d3d11_init();
    masks();
    topology();
    changing_texture();
    texture_comparison();
    mip_chains();
    indexed_graphics();
    reflecting_texture();
    perspective();
    color_animation();
    cache_pressure();
    if(argc==2) {bench(0);bench(1);}
    pgraph_d3d11_set_fog(1,0,0xff112233,0,1);
    pgraph_d3d11_set_fog(0,0,0,0,1);
    pgraph_d3d11_shutdown();
    checks++;
    if (legacy_requests) {
        fprintf(stderr,"FAIL %d D3D8 device requests during drawing\n",legacy_requests);
        failures++;
    }
    printf("%d of %d PC draw probes failed\n",failures,checks);
    return failures!=0;
}
