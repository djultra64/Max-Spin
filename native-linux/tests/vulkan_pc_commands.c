/* Synthetic command stream to real Vulkan pixels. No title, launcher,
 * window or virtual console devices. Own work: djultra64. */
#include "d3d/pc_vulkan.h"
#include "d3d/d3d8_vk_rt.h"
#include "nv2a/nv2a_regs.h"
#include "nv2a/nv2a_pgraph_d3d11.h"
#include "kernel/resource_epoch_api.h"
#include "kernel/nv2a_vsh_interp.h"
#include "kernel/nv2a_vsh_cpu.h"
#include "d3d/visual_frame_packet.h"
#include <vulkan/vulkan.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif

extern void nv2a_pb_exec_method(uint32_t channel,uint32_t method,uint32_t value);
extern uint32_t nv2a_vsh_program_hash(void);
static unsigned translations, evaluated, recovery_vertices;
uint32_t __real_nv2a_vsh_program_hash(void);
uint32_t __wrap_nv2a_vsh_program_hash(void)
{
    if (pc_vk_match_stats(NULL)) abort();
    return __real_nv2a_vsh_program_hash();
}
uint32_t __real_nv2a_vsh_inputs_used(int *);
uint32_t __wrap_nv2a_vsh_inputs_used(int *writes)
{
    if (pc_vk_match_stats(NULL)) abort();
    return __real_nv2a_vsh_inputs_used(writes);
}
static uint32_t selected_program_hash(void)
{
    uint32_t hash;
    if (!pc_vk_match_stats(NULL)) return nv2a_vsh_program_hash();
    pc_match_vertex_info(&hash,NULL);
    return hash;
}
static int checking_reference;
void __real_nv2a_pb_exec_method(uint32_t,uint32_t,uint32_t);
void fixture_reference_write(uint32_t channel,uint32_t reg,uint32_t value)
{
    /* Only the independent expected-state calculation may use this path. */
    checking_reference=1;
    __real_nv2a_pb_exec_method(channel,reg,value);
    checking_reference=0;
}
int __real_pgraph_d3d11_method(int,uint32_t,uint32_t);
int __wrap_pgraph_d3d11_method(int channel,uint32_t reg,uint32_t value)
{
    if (!checking_reference && pc_vk_match_stats(NULL)) abort();
    return __real_pgraph_d3d11_method(channel,reg,value);
}
int __real_nv2a_vsh_run_ready(const float in[16][4],NvVshOutput *out);
int __wrap_nv2a_vsh_run_ready(const float in[16][4],NvVshOutput *out)
{
    if (pc_vk_match_stats(NULL)) abort();
    ++evaluated;
    return __real_nv2a_vsh_run_ready(in,out);
}
int __real_nv2a_vsh_emit_hlsl(char *,int,uint32_t *);
int __wrap_nv2a_vsh_emit_hlsl(char *out,int bytes,uint32_t *inputs)
{
    if (pc_vk_match_stats(NULL)) abort();
    ++translations;
    return __real_nv2a_vsh_emit_hlsl(out,bytes,inputs);
}
/* The export hook must stay dormant during normal presentation. */
void vpli_program_source(const VfpSource *source) { (void)source; abort(); }
static unsigned legacy_meshes;
static unsigned reject_shader, reject_pipeline, uncached_retries;
VKAPI_ATTR VkResult VKAPI_CALL __real_vkCreateGraphicsPipelines(VkDevice,VkPipelineCache,
    uint32_t,const VkGraphicsPipelineCreateInfo*,const VkAllocationCallbacks*,VkPipeline*);
VKAPI_ATTR VkResult VKAPI_CALL __wrap_vkCreateGraphicsPipelines(VkDevice device,VkPipelineCache cache,
    uint32_t count,const VkGraphicsPipelineCreateInfo *ci,const VkAllocationCallbacks *allocator,
    VkPipeline *out)
{
    if(reject_pipeline){
        --reject_pipeline;
        for(uint32_t j=0;j<count;++j) out[j]=VK_NULL_HANDLE;
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    if(!cache) ++uncached_retries;
    return __real_vkCreateGraphicsPipelines(device,cache,count,ci,allocator,out);
}
VKAPI_ATTR VkResult VKAPI_CALL __real_vkCreateShaderModule(VkDevice,const VkShaderModuleCreateInfo*,
        const VkAllocationCallbacks*,VkShaderModule*);
VKAPI_ATTR VkResult VKAPI_CALL __wrap_vkCreateShaderModule(VkDevice device,const VkShaderModuleCreateInfo *info,
        const VkAllocationCallbacks *allocator,VkShaderModule *out)
{
    if(reject_shader){
        reject_shader=0;
        *out=VK_NULL_HANDLE;
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    return __real_vkCreateShaderModule(device,info,allocator,out);
}
static unsigned mesh_indices,mesh_draws;
static PcVkTopology mesh_type;
PcVkMeshResult __real_pc_vk_draw_mesh(const PcVkMesh *m);
PcVkMeshResult __wrap_pc_vk_draw_mesh(const PcVkMesh *m)
{
    PcVkMeshResult result=__real_pc_vk_draw_mesh(m);
    if(result==PC_VK_MESH_DRAWN) {
        ++mesh_draws;
        mesh_indices=m->index_count;
        mesh_type=m->topology;
    }
    return result;
}
int __real_d3d8_Nv2aProgramDraw(uint32_t,const char *,uint32_t,const float *,uint32_t,
    float,const float *,const float *,uint32_t,const uint16_t *,uint32_t);
int __wrap_d3d8_Nv2aProgramDraw(uint32_t hash,const char *hlsl,uint32_t used,const float *constants,
    uint32_t version,float scale,const float *uv,const float *v,uint32_t nv,const uint16_t *i,uint32_t ni)
{
    legacy_meshes++;
    return __real_d3d8_Nv2aProgramDraw(hash,hlsl,used,constants,version,scale,uv,v,nv,i,ni);
}
#include "../src/match_scene.h"
static unsigned char backing[4*1024*1024];
/* Map only the high alias for the actual Game producer. The scanner sees
 * the same RAM through the fixture's small physical aperture. */
ptrdiff_t g_xbox_mem_offset;
size_t g_xbox_total_ram=sizeof backing;
size_t xbox_GetMappedSize(void) { return sizeof backing; }
uint32_t g_xbox_image_lo,g_xbox_image_hi;
extern uint32_t nv2a_pb_run(uint32_t,uint32_t,int *);
extern void fixture_packets_begin(int);
extern void fixture_counts_reset(void);
extern int fixture_packets_end(int,unsigned,unsigned);
ptrdiff_t xbox_GetMemoryOffset(void) {return (ptrdiff_t)backing;}
uint32_t xbox_ContiguousAllocatedBytes(void) {return 0;}
int xbox_PhysicalNamespaceEnabled(void) {return 0;}
uint32_t xbox_PhysicalToVirtual(uint32_t address) {(void)address;abort();}
int xbox_ContiguousEpoch(uint32_t a,uint32_t b,uint32_t *c,uint32_t *d,uint64_t *e)
{(void)a;(void)b;(void)c;(void)d;(void)e;return 0;}
int xbox_Nv2aDrainSnapshot(XboxNv2aDrainState *s) {(void)s;return 0;}
int nv2a_executor_is_owner(void) {return 0;}
/* The synthetic stream has neither concurrent producers nor DMA interrupts. */
#include "kernel/pc_commands.h"
int pc_commands_tagging(void) {return 0;}
void pc_commands_mark_losses(uint64_t *refused,uint64_t *discarded) {*refused=*discarded=0;}
uint32_t pc_commands_ticket(void) {return 0;}
uint64_t pc_commands_now(void) {return PC_FRAME_NS_UNKNOWN;}
void pc_commands_skip(void) {}
void pc_commands_presented(const PcFrameTag *tag) {(void)tag;}
void pc_frame_tag_init(PcFrameTag *tag) {*tag=(PcFrameTag){.version=PC_FRAME_TAG_VERSION};}
const PcFrameCallbacks *pc_frame_callbacks(void) {static const PcFrameCallbacks none={0}; return &none;}
int pc_commands_packet(uint32_t at,uint32_t end,PcFrameTag *out)
{(void)at; (void)end; pc_frame_tag_init(out); return 0;}
uint64_t xbox_Nv2aProgressEpoch(void) {return 0;}
static unsigned completed_flips, legacy_blits;
void xbox_Nv2aFrameCounterFlip(void) {++completed_flips;}
static unsigned signal_id,signal_stage;
void xbox_Nv2aRegWrite(uint32_t a,uint32_t b) {
    if (!signal_id || signal_stage || a!=0xfd400b10u || b!=((0x20000u<<5)|(signal_id&31))) abort();
    signal_stage=1;
}
void xbox_Nv2aSemaphoreRelease(uint32_t x) {
    if (!signal_id || signal_stage!=1 || x!=signal_id) abort();
    signal_stage=2;
}
static unsigned release_pumps;
void xbox_Nv2aReleasePump(int x) {if(x)abort();++release_pumps;}
void xbox_FramebufferWindowSet(uint32_t a,uint32_t b) {(void)a;(void)b;++legacy_blits;}
void xbox_FramebufferWindowStart(void) {++legacy_blits;}
void xbox_FramebufferWindowFrameStats(uint32_t a) {(void)a;++legacy_blits;}
void xbox_FramebufferWindowPresent(uint32_t a,uint32_t b) {(void)a;(void)b;++legacy_blits;}
static unsigned flow_interrupts;
static int testing_flow;
void kernel_nv2a_software_method(uint32_t a,uint32_t b,uint32_t c)
{
    if (signal_id && !a && b==0x100 && c==5 && signal_stage==2) { signal_stage=3; return; }
    if (!testing_flow || a || b!=0x100 || c!=0x40) abort();
    ++flow_interrupts;
}
int nv2a_flip_enabled(void) {return 0;}
uint32_t nv2a_flip_surface(void) {abort();}
uint32_t pc_flip_index(int writing) {(void)writing;abort();}
void nv2a_flip_set_read(uint32_t x) {(void)x;abort();}
void nv2a_flip_set_write(uint32_t x) {(void)x;abort();}
void nv2a_flip_set_modulo(uint32_t x) {(void)x;abort();}
void nv2a_flip_increment_write(void) {abort();}
void nv2a_flip_wait(void) {abort();}
int nv2a_flip_stalled(void) {return 0;}
int nv2a_flip_wait_until(uint64_t deadline) {(void)deadline;abort();}
void nv2a_flip_rest(uint64_t ns) {(void)ns;abort();}

#include "kernel/pc_match_commands.h"
#include "d3d/d3d8_combiners.h"
extern void fixture_match_begin(void);
int __real_pc_match_vertex_run(const float in[16][4],NvVshOutput *out);
int __wrap_pc_match_vertex_run(const float in[16][4],NvVshOutput *out)
{
    ++evaluated;
    return __real_pc_match_vertex_run(in,out);
}
int __real_d3d8_combiners_generate_hlsl(const NV2ACombinerState *,char *,int);
int __wrap_d3d8_combiners_generate_hlsl(const NV2ACombinerState *state,char *out,int size)
{
    if (pc_vk_match_stats(NULL)) abort();
    return __real_d3d8_combiners_generate_hlsl(state,out,size);
}
static void method(unsigned offset,uint32_t value)
{
    if (pc_vk_match_stats(NULL)) pc_match_execute(0,offset,value);
    else nv2a_pb_exec_method(0,offset,value);
}
/* The high address bit belongs to the fixture's contiguous window.
 * Exercise CALL to a subroutine past PUT, RETURN, both forward jumps and
 * a software method split between submissions. The skipped words abort. */
static int control_flow(void)
{
    const uint32_t base=0x20000u, call=0x100u;
    uint32_t stream[]={
        call|2u, 0x10u|1u, (1u<<18)|0x1d70u, 0,
        0x20000020u, (1u<<18)|0x1d70u, 0, 0,
        0x40000100u|(2u<<18),0x40,0x40, (1u<<18)|0x43cu, 32
    };
    uint32_t subroutine[]={(1u<<18)|0x043cu, 16, 0x20000u};
    memcpy(backing+base,stream,sizeof stream);
    memcpy(backing+base+call,subroutine,sizeof subroutine);
    testing_flow=1;
    int stalled=0;
    uint32_t cursor=nv2a_pb_run(base,base+40,&stalled);
    if (cursor!=base+40 || stalled || flow_interrupts!=1) return 1;
    cursor=nv2a_pb_run(cursor,base+sizeof stream,&stalled);
    if (cursor!=base+44 || !stalled || flow_interrupts!=2) return 1;
    cursor=nv2a_pb_run(cursor,base+sizeof stream,&stalled);
    if (cursor!=base+sizeof stream || stalled || flow_interrupts!=2) return 1;
    puts("PASS call, return, both jump encodings, split packet and ordered stall");
    return 0;
}
/* c[17] is read before v3.xz overwrites it. The second vertex must see
 * the new x and z without losing the previous y and w. */
static int ordered_vertices(void)
{
    const uint32_t program[]={
        0,(1u<<21)|(17u<<13)|0x1bu,3u<<26,0xf800u,
        0,(1u<<21)|(3u<<9)|0x1bu,2u<<26,0xa000u|(17u<<3)|1u
    };
    const float initial[4]={1,2,3,4}, next[4]={5,2,7,4};
    const float inputs[16][4]={[3]={5,6,7,8}};
    NvVshOutput out;
    const int match=pc_vk_match_stats(NULL);
    method(NV097_SET_TRANSFORM_PROGRAM_LOAD,4);
    for (unsigned i=0;i<8;++i) method(NV097_SET_TRANSFORM_PROGRAM+4*i,program[i]);
    method(NV097_SET_TRANSFORM_PROGRAM_START,4);
    nv2a_vsh_set_constant(17,initial);
    int writes=0;
    unsigned used=match?pc_match_vertex_info(NULL,&writes):nv2a_vsh_inputs_used(&writes);
    if (used!=8 || !writes) return 1;
    int (*execute)(const float [16][4],NvVshOutput *)=match?pc_match_vertex_run:nv2a_vsh_run_ready;
    method(0x1e98,0);
    if (!execute(inputs,&out) || memcmp(initial,out.pos,sizeof initial) ||
        memcmp(initial,nv2a_vsh_constant(17),sizeof initial)) return 1;
    method(0x1e98,1);
    if (!execute(inputs,&out) || memcmp(initial,out.pos,sizeof initial) ||
        !execute(inputs,&out) || memcmp(next,out.pos,sizeof next)) return 1;
    puts("PASS ordered vertices, masked constant writes, disabled writes");
    return 0;
}
static unsigned generated_programs(void)
{
    PcVkMatchStats stats;
    if (!pc_vk_match_stats(&stats)) return translations;
    if (stats.shader_errors || translations) abort();
    return (unsigned)stats.vertex_sources;
}
static void real_value(unsigned offset,float x)
{
    uint32_t bits;
    memcpy(&bits,&x,4);
    method(offset,bits);
}
static unsigned failures;
static unsigned triangle_pixels;
static uint8_t reference_triangle[32][64*4];
static unsigned draw_count(void)
{
    PgraphD3D11Stats stats;
    pgraph_d3d11_get_stats(&stats);
    return stats.draw_calls;
}
static void image(const char *label,unsigned before)
{
    PcVkFrame frame;
    PcVkPixels view;
    if(pc_vk_present(&frame)!=PC_VK_OFFSCREEN || !pc_vk_read_rgba(&frame,&view)) exit(2);
    unsigned count=0;
    for(unsigned y=0;y<32;y++) for(unsigned x=0;x<64;x++) {
        const uint8_t *p=view.rgba+(size_t)y*view.pitch+4*x;
        if(p[0] || p[1] || p[2]) ++count;
    }
    int pass=draw_count()==before+1 && count;
    if(strstr(label,"triangle")) {
        if(!triangle_pixels){
            triangle_pixels=count;
            for(unsigned y=0;y<32;y++)
                memcpy(reference_triangle[y],view.rgba+(size_t)y*view.pitch,64*4);
        }
        pass=pass && triangle_pixels==count;
        for(unsigned y=0;y<32;y++)
            if(memcmp(reference_triangle[y],view.rgba+(size_t)y*view.pitch,64*4)) pass=0;
    }
    if(strstr(label,"point")) pass=pass && count==(strstr(label,"sized")?16:1);
    if(strstr(label,"rectangle")) pass=pass && count==640;
    printf("%s %s draws=%u covered=%u\n",pass?"PASS":"FAIL",label,draw_count()-before,count);
    if(!pass) ++failures;
}

static const float positions[4][3]={{8.5f,8.5f,0.5f},{48.5f,8.5f,0.5f},
                                    {8.5f,24.5f,0.5f},{48.5f,24.5f,0.5f}};
static void immediate(unsigned op,unsigned count,const char *name)
{
    unsigned before=draw_count();
    const unsigned start=evaluated;
    const unsigned armed_shader=reject_shader, armed_pipeline=reject_pipeline;
    if(!pc_vk_clear(NULL,PC_VK_CLEAR_COLOR,0xff000000,1,0)) exit(2);
    method(NV097_SET_BEGIN_END,op);
    for(unsigned c=0;c<4;c++) real_value(NV097_SET_VERTEX_DATA4F_M+3*16+4*c,1);
    for(unsigned i=0;i<count;i++){
        unsigned v=(count==4 && (op==3 || op==7 || op==8 || op==10) && i>=2)?5-i:i;
        for(unsigned c=0;c<3;c++) real_value(NV097_SET_VERTEX3F+4*c,positions[v][c]);
    }
    method(NV097_SET_BEGIN_END,0);
    image(name,before);
    unsigned cpu=evaluated-start;
    /* Only a failure that fired during this draw explains CPU vertices. */
    const int simulated_failure=reject_shader<armed_shader || reject_pipeline<armed_pipeline;
    if(simulated_failure) recovery_vertices+=cpu;
    if(cpu) {
        printf("Vertex compatibility %s count=%u injected=%d\n",name,cpu,simulated_failure);
        if(!simulated_failure) ++failures;
    }
}
static void mesh(unsigned op,unsigned n,const char *name,PcVkTopology topology,unsigned indices)
{
    unsigned before=mesh_draws;
    immediate(op,n,name);
    if(mesh_draws!=before+1 || mesh_type!=topology || mesh_indices!=indices) {
        printf("FAIL %s GPU batches=%u type=%d indices=%u expected=%d/%u\n",name,
               mesh_draws-before,(int)mesh_type,mesh_indices,(int)topology,indices);
        ++failures;
    }
}
static void buffered(unsigned op,unsigned count,int stream,const char *name)
{
    unsigned before=draw_count();
    if(!pc_vk_clear(NULL,PC_VK_CLEAR_COLOR,0xff000000,1,0)) exit(2);
    method(NV097_SET_VERTEX_DATA_ARRAY_FORMAT,(16u<<8)|(3u<<4)|2u);
    method(NV097_SET_VERTEX_DATA_ARRAY_FORMAT+12,(16u<<8)|(4u<<4));
    method(NV097_SET_VERTEX_DATA_ARRAY_OFFSET,0x11000u);
    method(NV097_SET_VERTEX_DATA_ARRAY_OFFSET+12,0x1100cu);
    method(NV097_SET_BEGIN_END,op);
    for(unsigned i=0;i<count;++i) {
        uint32_t v[4]={0,0,0,0xffffffff};
        memcpy(v,positions[i],12);
        if(stream) for(unsigned c=0;c<4;++c) method(NV097_INLINE_ARRAY,v[c]);
        else memcpy(backing+0x11000+i*16,v,16);
    }
    if(!stream) method(NV097_DRAW_ARRAYS,(count-1)<<24);
    method(NV097_SET_BEGIN_END,0);
    image(name,before);
}

/* Push the payload itself through the real packet reader. Two publications
 * can split a single array anywhere, even directly after its header. */
static unsigned packet_count,packet_words;
static void submit_packet(uint32_t method_id,const uint32_t *data,unsigned n,unsigned split,int increment)
{
    uint32_t packet_header=(increment?0:0x40000000u) | (n<<18) | method_id;
    uint32_t first=0x20000,mid=first+4+split*4,last=first+4+n*4;
    memcpy(backing+first,&packet_header,4);
    memcpy(backing+first+4,data,n*4);
    int stalled=0;
    if(nv2a_pb_run(first,mid,&stalled)!=mid || stalled ||
       nv2a_pb_run(mid,last,&stalled)!=last || stalled) abort();
    ++packet_count;
    packet_words+=n;
}
static void packet(uint32_t id,const uint32_t *data,unsigned n,unsigned split)
{ submit_packet(id,data,n,split,0); }

static unsigned seen_constants;
static uint32_t watch_version;
static void constant_seen(void *user,uint32_t row,uint32_t component,uint32_t bits,uint32_t version)
{
    const uint32_t *words=user;
    uint32_t current,before;
    const float *raw=nv2a_vsh_constants(&before);
    memcpy(&current,raw+row*4+component,4);
    if (current!=bits || bits!=words[seen_constants] || row*4+component!=seen_constants ||
        version!=before || version!=++watch_version) ++failures;
    ++seen_constants;
}
static void unexpected_change(void *user,uint32_t at,uint32_t rows)
{ (void)user;(void)at;(void)rows;abort(); }

static void programmed_packet(void)
{
    const uint32_t shader[]={
        0,(1u<<21)|0x1bu,2u<<26,0xf800u,
        0,(1u<<21)|(3u<<9)|0x1bu,2u<<26,0xf819u
    };
    method(NV097_SET_TRANSFORM_EXECUTION_MODE,2);
    method(NV097_SET_TRANSFORM_PROGRAM_LOAD,0);
    submit_packet(NV097_SET_TRANSFORM_PROGRAM,shader,8,3,1);
    method(NV097_SET_TRANSFORM_PROGRAM_START,0);
    mesh(5,3,"packet programmed triangle",PC_VK_TRIANGLES,3);
}

static int packet_uploads(int mode)
{
    programmed_packet();
    static uint32_t data[32];
    uint32_t program_revision,constant_version;
    const Nv2aVshInstruction *program=nv2a_vsh_program_data(&program_revision,NULL);
    const float *constants=nv2a_vsh_constants(&constant_version);
    fixture_counts_reset();
    packet_count=packet_words=0;
    PgraphD3D11Stats initial,final;
    pgraph_d3d11_get_stats(&initial);
    for(unsigned n=1;n<=32;++n) {
        for(unsigned split=0;split<=n;++split) {
            for(unsigned i=0;i<n;++i) data[i]=0x9e3779b9u*(split+i+33*n);
            method(NV097_SET_TRANSFORM_PROGRAM_LOAD,23);
            method(NV097_SET_TRANSFORM_CONSTANT_LOAD,53);
            unsigned offset=(split&1)?0:(32-n)*4;
            submit_packet(NV097_SET_TRANSFORM_PROGRAM+offset,data,n,split,!(split&1));
            submit_packet(NV097_SET_TRANSFORM_CONSTANT+offset,data,n,split,!(split&1));
            uint32_t p,c;
            nv2a_vsh_program_data(&p,NULL);nv2a_vsh_constants(&c);
            if(memcmp(program+23,data,n*4) || memcmp(constants+4*53,data,n*4) ||
               p!=program_revision+n || c!=constant_version+n) ++failures;
            program_revision=p;constant_version=c;
        }
    }
    pgraph_d3d11_get_stats(&final);
    if(final.methods_handled-initial.methods_handled!=packet_words+packet_count ||
       /* Each program word and each constant-load register was ignored by
        * the secondary consumer. Preserve its historical counters too. */
       final.methods_ignored-initial.methods_ignored!=(packet_words+packet_count)/2) {
        fprintf(stderr,"FAIL uploads accounting handled=%u ignored=%u words=%u headers=%u\n",
                final.methods_handled-initial.methods_handled,final.methods_ignored-initial.methods_ignored,
                packet_words,packet_count);
        ++failures;
    }
    if(!fixture_packets_end(mode,packet_count,packet_words)) ++failures;
    /* Out-of-range tails are individually accepted/ignored as before. */
    method(NV097_SET_TRANSFORM_PROGRAM_LOAD,NV2A_VSH_SLOTS-1);
    method(NV097_SET_TRANSFORM_CONSTANT_LOAD,NV2A_VSH_CONSTANTS-1);
    submit_packet(NV097_SET_TRANSFORM_PROGRAM,data,12,2,1);
    submit_packet(NV097_SET_TRANSFORM_CONSTANT,data,12,6,1);
    uint32_t p,c;
    nv2a_vsh_program_data(&p,NULL);nv2a_vsh_constants(&c);
    if(p!=program_revision+4 || c!=constant_version+4 || memcmp(program+NV2A_VSH_SLOTS-1,data,16) ||
       memcmp(constants+4*(NV2A_VSH_CONSTANTS-1),data,16)) ++failures;
    const Nv2aVshConstantObserver watcher={data,constant_seen,unexpected_change};
    watch_version=c;
    if(!nv2a_vsh_observe_constants(&watcher)) abort();
    method(NV097_SET_TRANSFORM_CONSTANT_LOAD,0);
    submit_packet(NV097_SET_TRANSFORM_CONSTANT,data,32,13,1);
    if(seen_constants!=32) ++failures;
    printf("%s shader uploads, 1120 split packets, boundary and observer checks\n",failures?"FAIL":"PASS");
    return failures!=0;
}

extern int fixture_scene_texture(unsigned,unsigned,uint32_t,uint32_t);
extern void fixture_binding_baseline(void);
extern int fixture_binding_result(uint32_t,const uint32_t *,unsigned,int);
extern int fixture_stream_pending(void);
static void scene_run(uint32_t from,uint32_t to)
{
    int stalled=0;
    if (nv2a_pb_run(from,to,&stalled)!=to || stalled) abort();
}
#define SCENE_FAIL() do { fprintf(stderr,"FAIL native scene at line %u\n",__LINE__); ++failures; } while (0)
#include "scene_rig.inc"
#include "material_fixture.h"
static void scene_frame_records(void)
{
    const uint32_t start=0x20000;
    uint32_t values[32],version;
    for (unsigned i=0;i<32;++i) values[i]=0x3f800000u+i;
    for (unsigned count=4;count<=32;count+=4) {
        const uint32_t prefix[]={
            pc_scene_marker(PC_SCENE_BARRIER,1),0,
            pc_scene_marker(PC_SCENE_NOTICE,1),0,
            pc_scene_marker(PC_SCENE_CLEAR_VALUES,2),0xffffff00u,0,
            pc_scene_marker(PC_SCENE_CONSTANT_CURSOR,1),64,
            pc_scene_marker(PC_SCENE_CONSTANTS,count)
        };
        memcpy(backing+start,prefix,sizeof prefix);
        memcpy(backing+start+sizeof prefix,values,count*4);
        const uint32_t end=start+sizeof prefix+count*4;
        for (uint32_t at=start;at<end;at+=4) scene_run(at,at+4);
        if (fixture_stream_pending() || memcmp(nv2a_vsh_constants(&version)+64*4,values,count*4))
            SCENE_FAIL();
    }
    for (unsigned kind=PC_SCENE_BARRIER;kind<=PC_SCENE_LAST;++kind)
        if (pc_scene_execute(kind,values,3)) SCENE_FAIL();
    if (pc_scene_execute(PC_SCENE_CONSTANTS,values,0) ||
        pc_scene_execute(PC_SCENE_CONSTANTS,values,36)) SCENE_FAIL();
    if (!failures) puts("PASS split frame records and 1..8 constant rows");
}

static void scene_signals(void)
{
    const unsigned start=0x20000,put=start+0x80000000u;
    for (int run=0;run<3;++run) {
        signal_id=42+run*2;
        signal_stage=0;
        if (!topspin_scene_signal_begin(put,signal_id)) abort();
        for (unsigned i=0;i<7;++i) {
            scene_run(start+i*4,start+i*4+4);
            if (fixture_stream_pending()!=(i%2==0)) SCENE_FAIL();
        }
        if (signal_stage!=2) SCENE_FAIL();
        if (run && !topspin_scene_signal_change(2,put,signal_id)) abort();
        if (run==1 && !topspin_scene_signal_change(3,put,signal_id)) abort();
        int stalled=0;
        if (nv2a_pb_run(start+28,start+32,&stalled)!=start+32 ||
            !!stalled!=(run==2) || signal_stage!=2+(run==2)) SCENE_FAIL();
        signal_id=0;
    }
    if (!failures) puts("PASS split native signals, late cancellation and ordered wake");
}

static void scene_materials(void)
{
    const uint32_t start=0x20000,put=start+0x80000000u,source=0x18000;
    uint32_t fields[57];
    for (unsigned i=0;i<57;++i) fields[i]=0x127346u*(i+1);
    fields[53]=2;
    memcpy(backing+source,fields,sizeof fields);
    if (topspin_scene_surface(put,put) || topspin_scene_layers(put,put,1) ||
        topspin_scene_surface(put,source+1) || pc_scene_execute(PC_SCENE_SURFACE,fields,53) ||
        pc_scene_execute(PC_SCENE_LAYERS,fields,32) ||
        pc_scene_execute(PC_SCENE_SAMPLER,fields,4)) SCENE_FAIL();
    for (int layers=0;layers<=1;++layers) {
        const FixtureWrite table[]={
            {0,0x260,8,0,fields},{0,0xa60,32,0,fields+10},{0,0x17f8,1,0,fields+42},
            {0,0x1e20,2,0,fields+43},{0,0x1e40,9,0,fields+45},{0,0x1e74,2,0,fields+55}
        };
        const FixtureWrite partial[]={
            {0,0x1e60,1,0,fields+53},{0,0xac0,8,0,fields},{0,0x1e40,8,0,fields+9},
            {0,0x260,8,0,fields+18},{0,0xaa0,8,0,fields+27}
        };
        uint32_t next=layers ? topspin_scene_layers(put,source,fields[53]) :
                              topspin_scene_surface(put,source);
        if (next!=put+12 || rig_read(start)!=pc_scene_marker(PC_SCENE_KEY,2)) abort();
        memset(backing+source,0,sizeof fields);
        fixture_material_begin();
        for (uint32_t i=start;i<next-0x80000000u;i+=4) scene_run(i,i+4);
        memcpy(backing+source,fields,sizeof fields);
        if (!layers && !fixture_surface_diagnostics()) SCENE_FAIL();
        const char *diff=fixture_material_check(layers?partial:table,layers?5:6);
        if (diff) {fprintf(stderr,"surface %d mismatch %s\n",layers,diff);SCENE_FAIL();}
    }
    for (unsigned i=0;i<4;++i) {
        unsigned first=0x1b08+64*i;
        const FixtureWrite texture[]={{0,first,2,0,fields},{0,first+12,1,0,fields+3}};
        rig_word(start,topspin_scene_sampler(first+0x80000));
        rig_word(start+4,fields[0]);rig_word(start+8,fields[1]);
        rig_word(start+12,0);rig_word(start+16,fields[3]);
        fixture_material_begin();
        scene_run(start,start+12);scene_run(start+12,start+20);
        const char *diff=fixture_material_check(texture,2);
        if (diff) {fprintf(stderr,"sampler %u mismatch %s\n",i,diff);SCENE_FAIL();}
    }
    if (!failures) puts("PASS PC material snapshots, layers and four sampler descriptors");
}

static uint32_t owned_words[1024],owned_end;
static const uint32_t *owned_view(uint32_t at,uint32_t *limit)
{
    if (at<0x20000 || at>=owned_end) abort();
    if (*limit>owned_end) *limit=owned_end;
    return owned_words+(at-0x20000)/4;
}

static void scene_images(void)
{
    const uint32_t alias=0x80000000u, start=0x20000, put=alias+start, source=alias+0x12000;
    g_xbox_mem_offset=(ptrdiff_t)backing-(ptrdiff_t)alias;
    topspin_scene_start();
    const float eye[]={10,20,30},target[]={7,8,9};
    topspin_scene_camera(37,eye,target);
    topspin_scene_actor(41);
    topspin_scene_mesh(42);
    uint32_t previous=topspin_scene_mesh(43);
    if (previous!=42 || topspin_scene_mesh(previous)!=43) SCENE_FAIL();
    const uint32_t textures[]={0x11,0x22,0x33,0x44};
    memcpy(backing+0x10f78,textures,16);
    PcSceneState state={0};
    topspin_scene_snapshot(&state,alias+0x10000,59);
    topspin_scene_camera(0,NULL,NULL);
    topspin_scene_actor(0);
    topspin_scene_mesh(0);
    memset(backing+0x10f78,0,16);
    if (state.actor!=41 || state.mesh!=42 || state.shader!=59 || state.camera!=37 ||
        memcmp(state.eye,eye,12) || memcmp(state.target,target,12) ||
        memcmp(state.texture,textures,16)) SCENE_FAIL();
    if (topspin_scene_draw(put,5,3,put,&state,PC_SCENE_RESERVE) || topspin_scene_draw(put,5,0xffffffffu,source,&state,PC_SCENE_RESERVE) ||
        topspin_scene_draw(put,5,3,alias+sizeof backing-4,&state,PC_SCENE_RESERVE) ||
        topspin_scene_rows(put,190,source,12,0x74581) || topspin_scene_texture(put,4,1,0,0,0)) SCENE_FAIL();
    const uint16_t idx[]={0,1,2};
    memcpy(backing+0x12000,idx,sizeof idx);
    uint32_t end=topspin_scene_draw(put,5,3,source,&state,PC_SCENE_RESERVE)-alias;
    if (end!=start+4*(1+PC_SCENE_FIXED+2)) abort();
    memset(backing+0x12000,0,sizeof idx);
    for (uint32_t cut=start+4;cut<end;cut+=4) {
        if (!pc_vk_clear(NULL,PC_VK_CLEAR_COLOR,0xff000000,1,0)) abort();
        unsigned before=draw_count();
        scene_run(start,cut);
        if (!fixture_stream_pending() || draw_count()!=before) SCENE_FAIL();
        scene_run(cut,end);
        if (fixture_stream_pending()) SCENE_FAIL();
        image("native scene triangle",before);
    }
    if (end-start>sizeof owned_words) abort();
    owned_end=end;
    memcpy(owned_words,backing+start,end-start);
    memset(backing+start,0,end-start);
    pc_match_batch_source(owned_view);
    if (!pc_vk_clear(NULL,PC_VK_CLEAR_COLOR,0xff000000,1,0)) abort();
    unsigned owned_before=draw_count();
    scene_run(start,start+4);
    if (!fixture_stream_pending() || draw_count()!=owned_before) SCENE_FAIL();
    scene_run(start+4,end);
    image("detached command triangle",owned_before);
    pc_match_batch_source(NULL);
    if (topspin_scene_range(put,5,0,32769) || topspin_scene_range(put,5,0xffffff,3) ||
        topspin_scene_range(put,5,0,0) || topspin_scene_range(put,11,0,3) ||
        topspin_scene_block(0x40001818u)!=0x40001818u ||
        topspin_scene_block(0x40001810u+(3u<<18))!=0x40001810u+(3u<<18)) SCENE_FAIL();
    for (int direct=0;direct<2;++direct) {
        if (!direct) {
            end=topspin_scene_range(put,5,0,3)-alias;
            if (end!=start+16) abort();
        } else {
            rig_word(start,topspin_scene_boundary());
            rig_word(start+4,5);
            rig_word(start+8,topspin_scene_block(0x40001818u+(12u<<18)));
            memcpy(backing+start+12,backing+0x11000,48);
            rig_word(start+60,topspin_scene_boundary());
            rig_word(start+64,0);
            end=start+68;
        }
        for (uint32_t cut=start+4;cut<end;cut+=4) {
            unsigned before=draw_count();
            if (!pc_vk_clear(NULL,PC_VK_CLEAR_COLOR,0xff000000,1,0)) abort();
            scene_run(start,cut);
            if (draw_count()!=before) SCENE_FAIL();
            scene_run(cut,end);
            image(direct?"PC inline span":"PC contiguous range",before);
        }
    }
    if (pc_scene_execute(PC_SCENE_BIND,(uint32_t[]){0,0},2) ||
        pc_scene_execute(PC_SCENE_BIND,(uint32_t[]){136,1},2) ||
        pc_scene_execute(PC_SCENE_RANGE,(uint32_t[]){5,0,32769},3)) SCENE_FAIL();
    /* Discontinuity cancels the incomplete draw before the next row block. */
    if (!topspin_scene_draw(put,5,3,source,&state,PC_SCENE_RESERVE)) abort();
    scene_run(start,start+8);
    const float pose[]={1,0,0,10,0,1,0,20,0,0,1,30,0,0,0,1};
    for (int bone=0;bone<2;++bone) {
        const uint32_t n=bone?12:16, slot=192-n/4;
        uint32_t revision,after;
        memcpy(backing+0x12000,pose,sizeof pose);
        end=topspin_scene_rows(put,slot,source,n,bone?0x74581:0x12345)-alias;
        if (end!=start+12+4*n) abort();
        memset(backing+0x12000,0,sizeof pose);
        nv2a_vsh_constants(&revision);
        scene_run(start,end-4);
        nv2a_vsh_constants(&after);
        if (after!=revision) SCENE_FAIL();
        scene_run(end-4,end);
        const float *current=nv2a_vsh_constants(&after);
        if (after!=revision+n || memcmp(current+slot*4,pose,4*n)) SCENE_FAIL();
    }
    for (unsigned stage=0;stage<4;++stage) for (int type=0;type<3;++type) {
        const unsigned offset=0x14000+stage*1024,format=0x11200;
        const uint32_t size=type==1 ? 0x0100700fu : 0;
        const unsigned words=type==2 ? 1 : type==1 ? 6 : 2;
        end=topspin_scene_texture(put,stage,type==2 ? 0 : 1,offset,format,size)-alias;
        if (end!=start+4*(words+1)) abort();
        fixture_binding_baseline();
        scene_run(start,end-4);
        if (!fixture_binding_result(0,NULL,0,0)) SCENE_FAIL();
        scene_run(end-4,end);
        if (!fixture_scene_texture(stage,words,offset,format)) SCENE_FAIL();
    }
    scene_rig();
    printf("%s scene producers, split draws, camera, bones and 12 texture changes\n",failures?"FAIL":"PASS");
}

#undef SCENE_FAIL
static int packet_images(int mode)
{
    uint32_t vertices[12];
    method(NV097_SET_VERTEX_DATA_ARRAY_FORMAT,(16u<<8)|(3u<<4)|2u);
    method(NV097_SET_VERTEX_DATA_ARRAY_FORMAT+12,(16u<<8)|(4u<<4));
    method(NV097_SET_VERTEX_DATA_ARRAY_OFFSET,0x11000u);
    method(NV097_SET_VERTEX_DATA_ARRAY_OFFSET+12,0x1100cu);
    for(unsigned i=0;i<3;++i) {
        memcpy(vertices+4*i,positions[i],12);
        vertices[4*i+3]=0xffffffff;
    }
    memcpy(backing+0x11000,vertices,sizeof vertices);
    fixture_packets_begin(mode);
    PgraphD3D11Stats start,end;
    pgraph_d3d11_get_stats(&start);
    for(unsigned test=0;test<16;++test) {
        unsigned before=draw_count();
        if(!pc_vk_clear(NULL,PC_VK_CLEAR_COLOR,0xff000000,1,0)) exit(2);
        method(NV097_SET_BEGIN_END,5);
        if(test<=12) packet(NV097_INLINE_ARRAY,vertices,12,test);
        else if(test==13) packet(NV097_DRAW_ARRAYS,(uint32_t[]){0,1,2},3,2);
        else if(test==14) packet(NV097_ARRAY_ELEMENT32,(uint32_t[]){0,1,2},3,1);
        else {
            packet(NV097_ARRAY_ELEMENT16,(uint32_t[]){0x10000},1,1);
            packet(NV097_ARRAY_ELEMENT32,(uint32_t[]){2},1,0);
        }
        method(NV097_SET_BEGIN_END,0);
        image("packet triangle",before);
    }
    pgraph_d3d11_get_stats(&end);
    if(end.methods_handled-start.methods_handled!=32+packet_words ||
       end.methods_ignored-start.methods_ignored!=8) {
        fprintf(stderr,"FAIL accounting handled=%u ignored=%u\n",
                end.methods_handled-start.methods_handled,end.methods_ignored-start.methods_ignored);
        ++failures;
    }
    if(!fixture_packets_end(mode,packet_count,packet_words)) ++failures;
    /* packet_uploads leaves a strict observer installed for its own rows. */
    if (pc_vk_match_stats(NULL) && mode==1) {
        scene_images();
        scene_frame_records();
    }
    packet_uploads(mode);
    if (pc_vk_match_stats(NULL) && mode==1) {
        scene_materials();
        scene_signals();
        topspin_scene_delivery_report();
    }
    pgraph_d3d11_shutdown();
    return failures!=0;
}

/* Time only the CPU ingestion of geometry. A repeated BEGIN discards each
 * payload, so no actual draw, readback or shader compilation is timed. */
static double timer_ms(void)
{
#ifdef _WIN32
    LARGE_INTEGER ticks,freq;
    QueryPerformanceCounter(&ticks);
    QueryPerformanceFrequency(&freq);
    return 1000.0*(double)ticks.QuadPart/(double)freq.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC,&ts);
    return 1000.0*(double)ts.tv_sec+1.e-6*ts.tv_nsec;
#endif
}
static int packet_benchmark(int mode)
{
    static const struct {uint32_t id,count,mask;} cases[]={
        {NV097_INLINE_ARRAY,1024,0xffffffffu},
        {NV097_ARRAY_ELEMENT16,1024,0xffffffffu},
        {NV097_ARRAY_ELEMENT32,1024,0xffffffffu},
        {NV097_DRAW_ARRAYS,64,0x1fffffffu},
        {NV097_INLINE_ARRAY,12,0xffffffffu}
    };
    fixture_packets_begin(mode);
    uint32_t words=0,headers=0;
    for (unsigned i=0;i<sizeof cases/sizeof *cases;++i) {
        unsigned n=cases[i].count;
        uint32_t block[1025]={0x40000000u | (n<<18) | cases[i].id};
        for (unsigned j=1;j<=n;++j) block[j]=(j*0x8926bb29u)&cases[i].mask;
        memcpy(backing+0x20000,block,(n+1)*4u);
        unsigned loops=n==1024 ? 4096 : 32768;
        double start=timer_ms();
        for (unsigned j=0;j<loops;++j) {
            method(NV097_SET_BEGIN_END,5);
            int stalled=0;
            uint32_t end=0x20000u+(n+1)*4u;
            if(nv2a_pb_run(0x20000u,end,&stalled)!=end || stalled) abort();
        }
        double delta=timer_ms()-start;
        printf("BENCH method=%04x length=%u packets=%u ms=%.3f\n",cases[i].id,n,loops,delta);
        headers+=loops;
        words+=loops*n;
    }
    if(release_pumps!=headers/256u || !fixture_packets_end(mode,headers,words)) return 1;
    pgraph_d3d11_shutdown();
    return 0;
}

/* Two synthetic MOV instructions. The input and output are deliberately
 * float4 values so we can compare these vertices to fixed screen geometry.
 * The second instruction writes either the diffuse color or constant zero. */
static void vertex_program_at(unsigned color_input,unsigned slot)
{
    const uint32_t words[]={
        0,(1u<<21)|0x1bu,2u<<26,0xf800u,
        0,(1u<<21)|(color_input<<9)|0x1bu,2u<<26,0xf819u
    };
    method(NV097_SET_TRANSFORM_EXECUTION_MODE,2);
    method(NV097_SET_TRANSFORM_PROGRAM_LOAD,slot);
    for(unsigned i=0;i<8;i++) method(NV097_SET_TRANSFORM_PROGRAM+i*4,words[i]);
    method(NV097_SET_TRANSFORM_PROGRAM_START,slot);
}
static void vertex_program(unsigned color_input) {vertex_program_at(color_input,0);}

/* Exercise both swap sequences in the supported edition. The delayed
 * sequence can bind the next frame's color target before FLIP_STALL. */
static unsigned selected_color, presented_pixel, display_count;
static unsigned logical_width=64,logical_height=32,output_width=64,output_height=32;
static unsigned resolves, submissions, last_submit;
VKAPI_ATTR VkResult VKAPI_CALL __real_vkQueueSubmit(VkQueue,uint32_t,const VkSubmitInfo*,VkFence);
VKAPI_ATTR VkResult VKAPI_CALL __wrap_vkQueueSubmit(VkQueue q,uint32_t n,const VkSubmitInfo *s,VkFence f)
{
    ++submissions;
    return __real_vkQueueSubmit(q,n,s,f);
}
VKAPI_ATTR void VKAPI_CALL __real_vkCmdCopyImage(VkCommandBuffer,VkImage,VkImageLayout,VkImage,
    VkImageLayout,uint32_t,const VkImageCopy*);
VKAPI_ATTR void VKAPI_CALL __wrap_vkCmdCopyImage(VkCommandBuffer cmd,VkImage a,VkImageLayout la,
    VkImage b,VkImageLayout lb,uint32_t n,const VkImageCopy *regions)
{
    ++resolves;
    __real_vkCmdCopyImage(cmd,a,la,b,lb,n,regions);
}
VKAPI_ATTR void VKAPI_CALL __real_vkCmdBlitImage(VkCommandBuffer,VkImage,VkImageLayout,VkImage,
    VkImageLayout,uint32_t,const VkImageBlit*,VkFilter);
VKAPI_ATTR void VKAPI_CALL __wrap_vkCmdBlitImage(VkCommandBuffer cmd,VkImage a,VkImageLayout la,
    VkImage b,VkImageLayout lb,uint32_t n,const VkImageBlit *regions,VkFilter filter)
{
    ++resolves;
    __real_vkCmdBlitImage(cmd,a,la,b,lb,n,regions,filter);
}
static int choose_surface(const PgraphRenderSurface *s)
{
    if (!s) return d3d8_vk_rt_select(NULL);
    D3D8VkTarget target={s->color,s->zeta,s->width,s->height,s->color_pitch,s->zeta_pitch,
        s->format,s->clip_x,s->clip_y,s->clip_width,s->clip_height,s->extent_is_minimum};
    return d3d8_vk_rt_select(&target);
}
/* A picture between two of the title's, as the executor tries one before each
 * of its presents. The title's is uniform and so is the other one, in another
 * color. */
enum { SECOND_OFF, SECOND_SHOWN, SECOND_SKIPPED, SECOND_LATE, SECOND_REFUSED };
static unsigned second_wanted, second_pixel;
static const char *second_refusal;
static float second_bank[192*4];
static int second_rows(uint32_t id,int light,const float **bank)
{
    (void)light;
    *bank=second_bank;
    return id==1;
}
static uint32_t uniform_pixel(const PcVkFrame *frame)
{
    PcVkPixels view;
    if(!pc_vk_read_rgba(frame,&view) || !view.rgba) return 0x01010101u;
    const uint8_t *p=view.rgba;
    for(unsigned y=0;y<output_height;++y)
        for(unsigned x=0;x<output_width;++x)
            if(memcmp(p+(size_t)y*view.pitch+x*4,p,4)) return 0x02020202u;
    return ((uint32_t)p[3]<<24)|(p[0]<<16)|(p[1]<<8)|p[2];
}
static void second_try(void)
{
    static const char *const name[]={"off","shown","skipped","late","refused"};
    PcVkBetweenCost cost;
    PcVkFrame frame;
    const PcVkBetweenResult result=pc_vk_draw_between(second_rows,second_wanted==SECOND_LATE,&cost);
    int ok=second_wanted==SECOND_LATE ? result==PC_VK_BETWEEN_NO_TIME :
           second_wanted==SECOND_REFUSED ? result==PC_VK_BETWEEN_REFUSED : result==PC_VK_BETWEEN_DRAWN;
    if(ok && second_wanted==SECOND_REFUSED) ok=!strcmp(pc_vk_between_refusal(),second_refusal);
    if(ok && second_wanted==SECOND_SHOWN)
        ok=pc_vk_present_between(&frame)==PC_VK_OFFSCREEN && uniform_pixel(&frame)==second_pixel;
    printf("%s second picture %s: %s\n",ok?"PASS":"FAIL",name[second_wanted],
           result==PC_VK_BETWEEN_DRAWN?"drawn":pc_vk_between_refusal());
    failures+=!ok;
    last_submit=submissions;            /* the title's present is one more, as always */
}
static void choose_display(uint32_t address)
{
    if(second_wanted) second_try();
    selected_color=address;
    int found=pc_vk_select_display(address);
    if(found!=1 && pc_vk_select_display(0)!=1) abort();
}
static void host_display(void)
{
    PcVkFrame frame;
    PcVkPixels view;
    if(pc_vk_present(&frame)!=PC_VK_OFFSCREEN) abort();
    /* No submit on increment or when the next target is selected. The
     * additional submit required for the pixel assertion is excluded. */
    if(submissions!=last_submit+1) {
        printf("FAIL submissions before readback=%u expected=1\n",submissions-last_submit);
        ++failures;
    }
    if(!pc_vk_read_rgba(&frame,&view)) abort();
    last_submit=submissions;
    if(frame.width!=output_width || frame.height!=output_height ||
       view.pitch<output_width*4u || !view.rgba) abort();
    const uint8_t *p=view.rgba;
    presented_pixel=((uint32_t)p[3]<<24)|(p[0]<<16)|(p[1]<<8)|p[2];
    for(unsigned y=0;y<output_height;++y) {
        const uint8_t *row=p+(size_t)y*view.pitch;
        unsigned x=0;
        while(x<output_width && !memcmp(row+x*4,p,4)) ++x;
        if(x<output_width) {
            printf("FAIL nonuniform display at %u,%u\n",x,y);
            ++failures;
            break;
        }
    }
    ++display_count;
}
static uint32_t paint_zeta;             /* also a depth, cleared with the color */
static void paint(uint32_t address,uint32_t color,unsigned aa)
{
    uint32_t w=aa && logical_width==1280?640:logical_width;
    uint32_t h=aa && logical_height==720?480:logical_height;
    uint32_t pitch=w*4*(aa?2:1);
    if (pc_vk_match_stats(NULL)) {
        /* No register stream or legacy surface callback in the match.
         * Split after each word, including the middle of the clear. */
        const uint32_t args[]={
            pc_scene_marker(PC_SCENE_TARGET,1),aa?0x1128:0x0128,
            pc_scene_marker(PC_SCENE_COLOR,1),address,
            pc_scene_marker(PC_SCENE_DEPTH,1),paint_zeta,
            pc_scene_marker(PC_SCENE_PITCH,1),(pitch<<16)|pitch,
            pc_scene_marker(PC_SCENE_CLIP,2),w<<16,h<<16,
            pc_scene_marker(PC_SCENE_CLEAR,2),((pitch/4)-1)<<16,(h-1)<<16,
            pc_scene_marker(PC_SCENE_CLEAR,3),0xffffff00u,color,paint_zeta?0xf3:0xf0
        };
        const uint32_t base=0x20000u;
        memcpy(backing+base,args,sizeof args);
        for (unsigned i=0;i<sizeof args;i+=4) scene_run(base+i,base+i+4);
        return;
    }
    method(NV097_SET_SURFACE_FORMAT,aa?0x1128:0x0128);
    method(NV097_SET_SURFACE_COLOR_OFFSET,address);
    method(NV097_SET_SURFACE_ZETA_OFFSET,paint_zeta);
    method(NV097_SET_SURFACE_PITCH,(pitch<<16)|pitch);
    method(NV097_SET_SURFACE_CLIP_HORIZONTAL,w<<16);
    method(NV097_SET_SURFACE_CLIP_VERTICAL,h<<16);
    method(NV097_SET_COLOR_CLEAR_VALUE,color);
    method(NV097_CLEAR_SURFACE,paint_zeta?0xf3:0xf0);
}
static void expect_display(const char *name,uint32_t address,uint32_t pixel)
{
    unsigned previous=display_count;
    method(NV097_FLIP_STALL,0);
    int ok=selected_color==address && presented_pixel==pixel &&
           display_count==previous+1 && display_count==completed_flips;
    printf("%s %s source=%08x rgba=%08x expected=%08x/%08x\n",
           ok?"PASS":"FAIL",name,selected_color,presented_pixel,address,pixel);
    failures+=!ok;
}
/* The same picture from a draw that the second one can move or color. */
static void paint_mesh(uint32_t address,uint32_t color,unsigned aa,uint32_t revision)
{
    static const char source[]=
        "cbuffer C : register(b1) { float4 c[192]; };\n"
        "struct VS_OUT { float4 pos : SV_Position; float4 diffuse : COLOR0; float4 specular : COLOR1;\n"
        "    float4 tex0 : TEXCOORD0; float4 tex1 : TEXCOORD1; float4 tex2 : TEXCOORD2; float4 tex3 : TEXCOORD3;\n"
        "    float fog : TEXCOORD4; };\n"
        "VS_OUT main(float4 pos : ATTR0) { VS_OUT o=(VS_OUT)0; o.pos=float4(pos.xy,0.5,1); o.diffuse=c[98]; return o; }";
    static const float all[]={-1,-1,0,1, 1,-1,0,1, 1,1,0,1, -1,1,0,1};
    static const uint16_t indices[]={0,1,2,0,2,3};
    static float bank[192*4];
    paint(address,0xff000000u,aa);
    for(unsigned i=0;i<3;++i) bank[98*4+i]=(float)((color>>(16-8*i))&255u)/255.0f;
    bank[98*4+3]=1;
    const PcVkMesh mesh={.topology=PC_VK_TRIANGLES,.program=0xA5510009u,.attributes=1,.source=source,
        .constants=bank,.constant_revision=revision,.depth_scale=1,.texture_scale={1,1},
        .vertices=all,.vertex_count=4,.indices=indices,.index_count=6,.replay_id=1};
    const PcVkMeshResult result=pc_vk_draw_mesh(&mesh);
    if(result!=PC_VK_MESH_DRAWN) {printf("FAIL mesh result %d\n",(int)result);++failures;}
}
/* The same address comes back for the next picture, and the present before it
 * has to show the older content whatever became of the second picture. */
static void check_display_second(void)
{
    const uint32_t a=0x80104000u,b=0x80500000u;
    const uint32_t red=0xffff0000u,green=0xff00ff00u,white=0xffffffffu;
    uint32_t revision=1;
    for(unsigned i=0;i<3;++i) second_bank[98*4+i]=1;
    second_bank[98*4+3]=1;
    second_pixel=white;
    paint_zeta=0x81200000u;
    /* The first of each has new pipelines or a recording that began early. */
    pc_vk_keep_draws(1);
    for(unsigned i=0;i<2;++i) {
        paint_mesh(i?b:a,red,0,revision++);
        method(NV097_FLIP_INCREMENT_WRITE,0);
        expect_display("mesh",i?b:a,red);
        if(pc_vk_present(NULL)==PC_VK_FAILED) abort();      /* reading divided the recording */
        last_submit=submissions;
    }
    for(unsigned i=SECOND_SHOWN;i<=SECOND_LATE;++i) {
        const uint32_t now=i&1?red:green,next=i&1?green:red;
        paint_mesh(a,now,0,revision++);
        method(NV097_FLIP_INCREMENT_WRITE,0);
        second_wanted=i;
        expect_display("same-address-after-second",a,now);
        second_wanted=SECOND_OFF;
        paint_mesh(a,next,0,revision++);
        method(NV097_FLIP_INCREMENT_WRITE,0);
        expect_display("same-address-next",a,next);
        if(pc_vk_present(NULL)==PC_VK_FAILED) abort();
        last_submit=submissions;
    }
    /* Already written again when its turn comes: over the same image, and as
     * another surface at its address. */
    for(unsigned aa=0;aa<2;++aa) {
        paint_mesh(b,red,0,revision++);
        method(NV097_FLIP_INCREMENT_WRITE,0);
        paint(b,green,aa);
        second_wanted=SECOND_REFUSED;
        second_refusal="changed after it was finished";
        expect_display(aa?"new-generation-with-second":"overwritten-with-second",b,red);
        second_wanted=SECOND_OFF;
        method(NV097_FLIP_INCREMENT_WRITE,0);
        expect_display("and-the-next",b,green);
        if(pc_vk_present(NULL)==PC_VK_FAILED) abort();
        last_submit=submissions;
    }
    pc_vk_keep_draws(0);
    paint_zeta=0;
}
static int check_display(void)
{
    const uint32_t a=0x80104000u,b=0x80500000u,c=0x80e00000u;
    const uint32_t red=0xffff0000u,green=0xff00ff00u,blue=0xff0000ffu;
    if (pc_vk_match_stats(NULL)) {
        const uint32_t bad[4]={0,0,0,0};
        if (pc_scene_execute(PC_SCENE_CLEAR,bad,1) ||
            pc_scene_execute(PC_SCENE_CLEAR,bad,4) ||
            pc_scene_execute(PC_SCENE_TARGET,bad,2) ||
            pc_scene_execute(PC_SCENE_CLIP,bad,1)) return 1;
        pc_scene_install(pc_scene_execute);
        pgraph_d3d11_set_surface_callback(NULL);
    } else pgraph_d3d11_set_surface_callback(choose_surface);
    pgraph_d3d11_set_stage_surface_callback(pc_vk_stage_display);
    pgraph_d3d11_set_present_surface_callback(choose_display);
    pgraph_d3d11_set_frame_end_callback(host_display);
    last_submit=submissions;
    resolves=0;
    paint(a,red,0);
    method(NV097_FLIP_INCREMENT_WRITE,0);
    expect_display("immediate",a,red);
    paint(b,green,0);
    method(NV097_FLIP_INCREMENT_WRITE,0);
    method(NV097_SET_SURFACE_COLOR_OFFSET,a);
    expect_display("delayed",b,green);
    paint(c,blue,1);
    method(NV097_FLIP_INCREMENT_WRITE,0);
    method(NV097_SET_SURFACE_COLOR_OFFSET,b);
    expect_display("delayed-two-sample",c,blue);
    paint(a,green,0);
    expect_display("stall-without-increment",a,green);
    paint(b,red,0);
    method(NV097_FLIP_INCREMENT_WRITE,0);
    paint(c,blue,1);
    expect_display("deferred-before-next-clear",b,red);
    method(NV097_FLIP_INCREMENT_WRITE,0);
    expect_display("resume",c,blue);
    paint(a,red,0);
    method(NV097_FLIP_INCREMENT_WRITE,0);
    paint(a,green,1);
    expect_display("new-generation-at-same-address",a,red);
    method(NV097_FLIP_INCREMENT_WRITE,0);
    expect_display("new-generation-ready",a,green);
    method(NV097_SET_SURFACE_COLOR_OFFSET,0);
    method(NV097_FLIP_INCREMENT_WRITE,0);
    method(NV097_SET_SURFACE_COLOR_OFFSET,b);
    expect_display("canvas-before-rebind",0,green);
    paint(a,red,0);
    method(NV097_FLIP_INCREMENT_WRITE,0);
    paint(b,green,0);
    method(NV097_FLIP_INCREMENT_WRITE,0);
    method(NV097_SET_SURFACE_COLOR_OFFSET,c);
    expect_display("latest-completed",b,green);
    paint(b,blue,0);
    method(NV097_FLIP_INCREMENT_WRITE,0);
    paint(b,green,0);
    expect_display("same-image-overwritten",b,blue);
    expect_display("same-image-next",b,green);
    /* Eleven resolved targets and one extra completion before a wait.
     * Selecting the main canvas requires no intermediate transfer. */
    if(resolves!=12) {printf("FAIL %u resolves (expected 12)\n",resolves);++failures;}
    method(NV097_SET_SURFACE_COLOR_OFFSET,0x80900000u);
    method(NV097_FLIP_INCREMENT_WRITE,0);
    paint(0x80900000u,blue,0);
    expect_display("unavailable-until-next-frame",0x80900000u,green);
    expect_display("now-available",0x80900000u,blue);
    if(resolves!=13) {printf("FAIL %u resolves (expected 13)\n",resolves);++failures;}
    check_display_second();
    if(legacy_blits){printf("FAIL %u legacy framebuffer events\n",legacy_blits);++failures;}
    printf("Display checks: flips=%u GPU transfers=%u legacy=%u failures=%u\n",
           completed_flips,resolves,legacy_blits,failures);
    pgraph_d3d11_shutdown();
    return failures!=0;
}

#include "vulkan_texture_bindings.inc"
#include "vulkan_material_spans.inc"
#include "vertex_library.inc"

int main(int argc,char **argv)
{
    if (argc==3 && !strcmp(argv[1],"--vertex-library")) return check_vertex_library(argv[2]);
    pc_vk_select_match();
    if (pc_vk_match_stats(NULL)) fixture_match_begin();
    /* A refused pipeline has to reach the caller of that same draw here.
     * topspin_vulkan_pipeline covers the draws held back for the helpers. */
#ifdef _WIN32
    if (_putenv_s("TOPSPIN_HELPERS","0")) return 2;
#else
    if (setenv("TOPSPIN_HELPERS","0",1)) return 2;
#endif
    int large=argc==2 && !strcmp(argv[1],"--display-1440");
    int display=large || (argc==2 && !strcmp(argv[1],"--display"));
    int prepared=argc==2 && !strcmp(argv[1],"--prepared");
    int ordered=argc==2 && !strcmp(argv[1],"--vertex-order");
    int flow=argc==2 && !strcmp(argv[1],"--flow");
    int dynamic=argc==2 && !strcmp(argv[1],"--dynamic");
    int bench=argc==2 && !strcmp(argv[1],"--packets-bench") ? 1 :
              argc==2 && !strcmp(argv[1],"--packets-bench-scalar") ? 2 : 0;
    int packets=bench ? bench : argc==2 && !strcmp(argv[1],"--packets") ? 1 :
                argc==2 && !strcmp(argv[1],"--packets-scalar") ? 2 :
                argc==2 && !strcmp(argv[1],"--packets-observed") ? 3 : 0;
    int bindings=argc==2 && !strcmp(argv[1],"--bindings") ? 1 :
                 argc==2 && !strcmp(argv[1],"--bindings-scalar") ? 2 :
                 argc==2 && !strcmp(argv[1],"--bindings-observed") ? 3 : 0;
    int material_bench=argc==2 && !strcmp(argv[1],"--materials-bench") ? 1 :
                       argc==2 && !strcmp(argv[1],"--materials-bench-scalar") ? 2 : 0;
    int materials=argc==2 && !strcmp(argv[1],"--materials") ? 1 :
                  argc==2 && !strcmp(argv[1],"--materials-scalar") ? 2 :
                  argc==2 && !strcmp(argv[1],"--materials-observed") ? 3 : 0;
    const int scalar_materials=materials==2 || material_bench==2;
    if(argc!=1 && !ordered && !flow && !display && !prepared && !dynamic && !packets && !bindings &&
       !materials && !material_bench) return 2;
#ifdef _WIN32
    _putenv_s("RECOMP_PB_EXEC","1");
    _putenv_s("TOPSPIN_NATIVE_TEXTURES",bindings==2?"0":"1");
    _putenv_s("TOPSPIN_NATIVE_GEOMETRY",packets==2?"0":"1");
    _putenv_s("TOPSPIN_NATIVE_MATERIAL_STATE",scalar_materials?"0":"1");
    if(materials) _putenv_s("RECOMP_PB_SCAN","1");  /* survey counts are compared */
    _putenv_s("RECOMP_GUEST_TARGETS",display?"1":"");
    _putenv_s("RECOMP_GUEST_AA1","1");
    _putenv_s("RECOMP_RGBA_TARGETS","1");
    _putenv_s("RECOMP_FLIP_HZ","0");
#else
    setenv("RECOMP_PB_EXEC","1",1);
    setenv("TOPSPIN_NATIVE_TEXTURES",bindings==2?"0":"1",1);
    setenv("TOPSPIN_NATIVE_GEOMETRY",packets==2?"0":"1",1);
    setenv("TOPSPIN_NATIVE_MATERIAL_STATE",scalar_materials?"0":"1",1);
    if(materials) setenv("RECOMP_PB_SCAN","1",1);  /* survey counts are compared */
    if(display) setenv("RECOMP_GUEST_TARGETS","1",1);
    else unsetenv("RECOMP_GUEST_TARGETS");
    setenv("RECOMP_GUEST_AA1","1",1);
    setenv("RECOMP_RGBA_TARGETS","1",1);
    setenv("RECOMP_FLIP_HZ","0",1);
#endif
    if(large) {
        logical_width=1280;logical_height=720;
        output_width=2560;output_height=1440;
        if(!pc_vk_set_raster(output_width,output_height,640,480)) return 2;
    }
    if(!pc_vk_open_canvas(logical_width,logical_height)) return 2;
    pgraph_d3d11_init();
    if(ordered) return ordered_vertices();
    if(flow) return control_flow();
    if(bench) return packet_benchmark(bench);
    if(material_bench) return material_benchmark(material_bench);
    if(display) return check_display();
    method(NV097_SET_SURFACE_CLIP_HORIZONTAL,64u<<16);
    method(NV097_SET_SURFACE_CLIP_VERTICAL,32u<<16);
    method(NV097_SET_COMBINER_CONTROL,1);
    method(NV097_SET_COMBINER_SPECULAR_FOG_CW0,4);
    method(NV097_SET_COMBINER_SPECULAR_FOG_CW1,0x1400);
    immediate(5,3,"immediate triangle");
    if(bindings) return texture_images(bindings);
    if(materials) return material_images(materials);
    if(packets) return packet_images(packets);
    if(prepared || dynamic){
        vertex_program(3);
        mesh(5,3,"prepared triangle",PC_VK_TRIANGLES,3);
        vertex_program_at(3,49);
        mesh(5,3,"relocated triangle",PC_VK_TRIANGLES,3);
        printf("Vertex translations=%u meshes=%u\n",generated_programs(),mesh_draws);
        if(generated_programs()!=(prepared?0u:2u) || mesh_draws!=2) ++failures;
        unsigned before=generated_programs();
        /* A point sprite needs a distinct prologue and must never borrow the triangle program. */
        method(NV097_SET_POINT_SIZE,32);
        mesh(1,1,"prepared sized point fallback",PC_VK_POINTS,1);
        if(generated_programs()!=before+1u) ++failures;
        pgraph_d3d11_shutdown();
        return failures!=0;
    }
    immediate(1,1,"immediate point");
    immediate(2,2,"immediate line");
    buffered(5,3,1,"inline triangle");
    buffered(1,1,1,"inline point");
    buffered(2,2,1,"inline line");
    buffered(5,3,0,"array triangle");
    buffered(1,1,0,"array point");
    buffered(2,2,0,"array line");
    method(NV097_SET_POINT_SIZE,32);
    immediate(1,1,"sized point");
    vertex_program(3);
    uint32_t first=selected_program_hash();
    method(NV097_SET_TRANSFORM_PROGRAM_START,1);
    if(first==selected_program_hash()) {puts("FAIL changed program start");++failures;}
    method(NV097_SET_TRANSFORM_PROGRAM_START,0);
    if(first!=selected_program_hash()) {puts("FAIL restored program start");++failures;}
    reject_shader=1;
    immediate(5,3,"transient shader failure triangle");
    if(reject_shader || mesh_draws) {puts("FAIL shader refusal did not select host fallback");++failures;}
    reject_pipeline=2;
    immediate(5,3,"transient pipeline failure triangle");
    if(reject_pipeline || mesh_draws) {puts("FAIL pipeline refusal did not select host fallback");++failures;}
    unsigned retries=uncached_retries;
    reject_pipeline=1;
    mesh(5,3,"programmable triangle",PC_VK_TRIANGLES,3);
    if(reject_pipeline || uncached_retries!=retries+1) {puts("FAIL native pipeline retry");++failures;}
    immediate(5,3,"cached triangle");
    unsigned before_point=mesh_draws;
    reject_pipeline=2;
    immediate(1,1,"transient pipeline failure sized point");
    if(reject_pipeline || mesh_draws!=before_point) {puts("FAIL point pipeline refusal");++failures;}
    mesh(1,1,"programmable sized point",PC_VK_POINTS,1);
    vertex_program(4);
    if(first==selected_program_hash()) {puts("FAIL changed vertex program identity");++failures;}
    vertex_program(3);
    if(first!=selected_program_hash()) {puts("FAIL restored vertex program identity");++failures;}
    immediate(5,3,"restored triangle");
    mesh(6,4,"strip rectangle",PC_VK_STRIP,4);
    mesh(7,4,"fan rectangle",PC_VK_FAN,4);
    mesh(10,4,"polygon rectangle",PC_VK_FAN,4);
    mesh(8,4,"quad rectangle",PC_VK_TRIANGLES,6);
    mesh(9,4,"quad strip rectangle",PC_VK_TRIANGLES,6);
    unsigned before_line=mesh_draws;
    reject_pipeline=2;
    immediate(2,2,"transient pipeline failure line");
    if(reject_pipeline || mesh_draws!=before_line) {puts("FAIL line pipeline refusal");++failures;}
    mesh(2,2,"programmed line",PC_VK_LINES,2);
    mesh(4,3,"programmed line strip",PC_VK_LINE_STRIP,3);
    mesh(3,4,"programmed line loop",PC_VK_LINE_LOOP,4);
    printf("Vertex evaluation ordinary=%u after-injection=%u\n",
           evaluated-recovery_vertices,recovery_vertices);
    /* 3+3+1+2 transforms must be seen, or the counter is not observing. */
    if(evaluated!=recovery_vertices || recovery_vertices!=9) ++failures;
    if(legacy_meshes) {printf("FAIL %u D3D8 mesh calls\n",legacy_meshes);++failures;}
    pgraph_d3d11_shutdown();
    return failures!=0;
}
