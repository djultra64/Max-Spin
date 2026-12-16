/* PC-only Creator save regression. Own work: djultra64.
 * The product enumerates, proves and rechecks a synthetic actor. Only the
 * texture factory, executor, address epochs and disk transaction are stubs.
 * No translated game code, display, GPU, game files or real saves are used. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "material_coherence_bridge.h"
#include "material_original_probe.h"
#include "material_save_operation.h"
#include "material_save_session.h"
#include "material_save_transaction.h"
#include "material_subresource.h"
#include "material_tracking_diagnostic.h"
#include "nv2a_executor_job.h"
#include "resource_epoch_api.h"
#define RECOMP_GENERATED_CODE
#include "recomp_types.h"

RECOMP_TLS uint32_t g_eax,g_ecx,g_edx,g_esp,g_ebx,g_esi,g_edi,g_ebp,g_fs_base,g_seh_ebp;
RECOMP_TLS uint32_t g_itail_site;
RECOMP_TLS int g_df,g_fp_top,g_fp_cmp;
RECOMP_TLS uint16_t g_fp_control_word,g_fp_cc;
RECOMP_TLS double g_fp_stack[8];
RECOMP_TLS RecompXmm g_xmm0,g_xmm1,g_xmm2,g_xmm3,g_xmm4,g_xmm5,g_xmm6,g_xmm7;
RECOMP_TLS RecompMmx g_mm0,g_mm1,g_mm2,g_mm3,g_mm4,g_mm5,g_mm6,g_mm7;
ptrdiff_t g_xbox_mem_offset;

enum { ACTOR=0x12000, GROUP=0x14000, LIST=0x16000, MODEL=0x18000,
       TABLE=0x1a000, PARENT=0x25000, TEMP_VIEW=0x27000, STACK=0x30000,
       ONE_MIB=1024*1024, FULL_COUNT=24 };
static uint32_t ram[4*ONE_MIB/4];
static unsigned char pixels[ONE_MIB];
static int owner, reads, starts, commits, aborts, skip_read, change_header, change_model;
static int tracking_error, cpu_only, faults, short_output, wrong_proof;
static unsigned max_output;
static McLock last_view;
#define CHECK(c) do { if (!(c)) {fprintf(stderr, "FAIL line %d: %s\n",__LINE__,#c); faults++;} } while (0)

/* Count product-owned output buffers across the entire phase. Driver memory
 * and the C library's own allocations are deliberately outside the measure. */
static struct { void *ptr; size_t bytes; } allocations[64];
static size_t live, peak;
static int measuring;
extern void *__real_malloc(size_t);
extern void *__real_calloc(size_t,size_t);
extern void __real_free(void*);
static void *record(void *p,size_t n) {
    if(!p || !measuring) return p;
    for(unsigned i=0;i<sizeof allocations/sizeof *allocations;i++) if(!allocations[i].ptr){
        allocations[i].ptr=p; allocations[i].bytes=n;
        live+=n; if(peak<live) peak=live;
        return p;
    }
    CHECK(0); return p;
}
void *__wrap_malloc(size_t n) { return record(__real_malloc(n),n); }
void *__wrap_calloc(size_t n,size_t w) { return record(__real_calloc(n,w),n*w); }
void __wrap_free(void *p) {
    if(p) for(unsigned i=0;i<sizeof allocations/sizeof *allocations;i++)
        if(allocations[i].ptr==p){ live-=allocations[i].bytes; allocations[i].ptr=NULL; break; }
    __real_free(p);
}

McTrackingFailure topspin_material_first_failure;
int topspin_material_first_failure_ready(void){return 0;}
int topspin_creator_material_tracking_failed(void){return tracking_error;}
int mc_source_lock_failed(void){return 0;}
void mc_source_lock_operation_begin(void){}
int mc_save_transaction_begin(void){starts++;return 1;}
int mc_save_transaction_end(int ok){if(ok) commits++; else aborts++;return ok;}
int mc_save_transaction_failed(void){return 0;}
int rjp_enabled(void){return 1;}
int rjp_cpu_classify(uint32_t a,uint32_t n,uint64_t e){(void)a;(void)n;(void)e;return -1;}
int xbox_Nv2aDrainSnapshot(XboxNv2aDrainState *out){(void)out;return 0;}
void d3d8_vk_coherence_diagnostic_scope(D3D8VkCoherenceDiagnostic *d){(void)d;}
int xbox_ContiguousEpoch(uint32_t a,uint32_t n,uint32_t *b,uint32_t *s,uint64_t *e){
    if(a<0x80100000u || (uint64_t)a+n>0x84000000ull || n>ONE_MIB) return 0;
    *b=a; *s=n; *e=7; return 1;
}
int nv2a_executor_is_owner(void){return owner;}
int nv2a_executor_invoke_drained(Nv2aExecutorWork work,const void *in,uint32_t count,
                                  void *out,uint32_t bytes,uint32_t ms,int *result){
    CHECK(!owner && ms>0);
    if(max_output<bytes) max_output=bytes;
    owner=1; *result=work(in,count,out,bytes-(short_output?1u:0u)); owner=0;
    if(reads==change_header) MEM32(TEMP_VIEW+4)^=16;
    if(reads==change_model) MEM32(GROUP+8)=0;
    return NV2A_EXECUTOR_DONE;
}
int mc_original_texture_level_capture(uint32_t address,uint32_t level,
        McOriginalProbeCapture callback,void *user,McOriginalProbe *p){
    McSubresource v;
    if(!mc_subresource_at((uint32_t*)XBOX_PTR(address),level,&v))return 0;
    *p=(McOriginalProbe){v.bits,v.pitch,{0x50001,v.data,0,v.format,0,address},TEMP_VIEW,level};
    memcpy((void*)XBOX_PTR(TEMP_VIEW),p->surface_header,sizeof p->surface_header);
    return callback(user,address,p);
}
static int capture(const McLock *l,McSnapshot *s,unsigned char *dest,size_t capacity){
    size_t n=(size_t)l->height*l->pitch;
    if(!owner || capacity<n || ++reads==skip_read)return 0;
    last_view=*l;
    s->lock=*l;
    if(cpu_only)return 2;
    s->allocation=s->observed_allocation=1;
    s->guest_generation=s->observed_guest_generation=2;
    s->producer_serial=s->completed_serial=s->contents=s->observed_contents=(unsigned)reads;
    s->flags=MC_OWNER|MC_SOURCE_BOUND|MC_PRODUCER_DRAINED|MC_GUEST_GENERATION;
    s->layout=MC_RGBA8_LINEAR; s->bytes=wrong_proof?n-1:n; s->rgba=dest;
    memset(dest,reads,n);
    return 1;
}
static unsigned stale_count,stale_owned;
static void model(unsigned count,unsigned exponent){
    memset(ram,0,sizeof ram);
    MEM32(0x390a54)=MODEL;
    MEM32(MODEL+8)=1; MEM32(MODEL+12)=MODEL+16; MEM32(MODEL+16)=ACTOR;
    MEM32(ACTOR)=TABLE; MEM32(TABLE+0xcc)=0xcc710; MEM32(ACTOR+0x58)=GROUP;
    MEM32(GROUP+8)=count; MEM32(GROUP+12)=LIST;
    for(unsigned i=0;i<count;i++){
        unsigned d=0x20000+i*128, t=PARENT+i*32;
        MEM32(LIST+4*i)=d; MEM32(d+0x18)=d+64; MEM32(d+64+0x28)=t;
        MEM8(d+64+0x2c)=1; /* property owns its texture */
        MEM32(t)=0x40001; MEM32(t+4)=(i+1)*ONE_MIB;
        MEM32(t+12)=0x10620u|(exponent<<20)|(exponent<<24);
    }
    /* Issue 6: buying or cancelling a hairstyle leaves properties that only
     * borrow a texture the Creator already released. The block may be zeroed,
     * or reused by an object that is not a texture or has another format. */
    static const uint32_t freed[4][5]={{0},{0x11da220,0,0xb9b9b9b9,0x5530600,0},
        {0x40001,ONE_MIB,0,0x4403120u,0},{0x40001,0,0,0x10620u,0}};
    for(unsigned i=0;i<stale_count;i++){
        unsigned d=0x20000+i*128,p=0x28000+i*64,t=0x2a000+i*32;
        MEM32(d+64+0x1c)=p; MEM32(p+0x28)=t; MEM8(p+0x2c)=stale_owned;
        memcpy((void*)XBOX_PTR(t),freed[i%4],sizeof freed[0]);
    }
}
static void run(const char *name,unsigned count,unsigned exponent,int expect_begin,int expect_commit){
    CHECK(!live);
    reads=starts=commits=aborts=0; max_output=0; peak=0;
    model(count,exponent);
    measuring=1;
    g_esp=STACK; g_eax=1;
    CHECK(mc_save_operation_enter(MC_SAVE_OPERATION_CREATOR,ACTOR,0));
    mc_save_session_operation_begin();
    int ok=mc_save_before();
    CHECK(ok==expect_begin && starts==expect_begin);
    if(ok){
        CHECK(reads==(int)count);
        CHECK(live<ONE_MIB);
        CHECK(peak<=3u*ONE_MIB);
        if(exponent==4) CHECK(max_output<16384);
        /* The encoder must fetch a new producer. No old preflight pixels
         * may be substituted when this read fails. */
        McLock consumer=last_view; consumer.caller=0x7b93c;
        memset(pixels,0xb2,sizeof pixels);
        int copied=mc_save_source_copy(&consumer,pixels,sizeof pixels);
        CHECK(copied==(expect_commit?(cpu_only?2:1):-1));
        CHECK(pixels[0]==(expect_commit&&!cpu_only?(unsigned char)(count+1):0xb2));
        g_eax=1; mc_save_after();
    }
    CHECK(mc_save_operation_finish()==expect_commit);
    mc_save_operation_leave();
    measuring=0;
    CHECK(!live && !mc_save_active());
    CHECK(commits==expect_commit && aborts==expect_begin-expect_commit);
    printf("%s reads=%d queue=%u peak=%zu committed=%d aborted=%d\n",
        name,reads,max_output,peak,commits,aborts);
    skip_read=change_header=change_model=tracking_error=cpu_only=0;
    short_output=wrong_proof=0;
    stale_count=stale_owned=0;
}
/* A tolerated texture is not an authenticated one: if the original exporter
 * does reach it, the Save must still be rejected at that seam. */
static void stale_export(void){
    reads=starts=commits=aborts=0;
    stale_count=4; model(4,4);
    g_esp=STACK; g_eax=1; MEM32(STACK)=0xd7bf7;
    CHECK(mc_save_operation_enter(MC_SAVE_OPERATION_CREATOR,ACTOR,0));
    mc_save_session_operation_begin();
    CHECK(mc_save_before());
    /* The header looks like a supported format, so only source proof remains. */
    mc_save_export_validate(0x2a000+3*32,0x0c);
    g_eax=1; mc_save_after();
    CHECK(!mc_save_operation_finish());
    mc_save_operation_leave();
    CHECK(!commits && aborts==1);
    stale_count=0;
}
static int revalidate_linear(void *ctx,McLock *l,void **destination,size_t *capacity){
    *l=*(McLock*)ctx;
    *destination=pixels;
    *capacity=sizeof pixels;
    return 1;
}
static void linear_rows(void){
    McLock l={0};
    l.resource=TEMP_VIEW;l.caller=0x733f2;l.data=ONE_MIB;l.bits=0x80100000u;
    l.width=17;l.pitch=128;l.height=7;l.format=18;l.memory_epoch=7;
    l.header[0]=0x50001;l.header[1]=l.data;l.header[3]=0x11220u;
    l.header[4]=(1u<<24)|(6u<<12)|16u;l.header[5]=PARENT;
    memcpy(l.parent_header,l.header,sizeof l.parent_header);
    l.parent_header[0]=0x40001;
    memset(pixels,0xf7,sizeof pixels);
    reads=0;max_output=0;
    CHECK(mc_bridge_transfer(&l,revalidate_linear,&l)==1 && reads==1);
    CHECK(max_output>=7*128 && max_output<4096);
    for(unsigned i=0;i<7*128;i++) CHECK(pixels[i]==(i%128<68?1:0xf7));
    CHECK(pixels[7*128]==0xf7);
    l.pitch=64;
    CHECK(mc_bridge_transfer(&l,revalidate_linear,&l)==-1 && reads==1);
    l.pitch=UINT32_MAX;
    CHECK(mc_bridge_transfer(&l,revalidate_linear,&l)==-1 && reads==1);
    l.pitch=128;l.height=513;
    CHECK(mc_bridge_transfer(&l,revalidate_linear,&l)==-1 && reads==1);
}
int main(void){
#ifdef _WIN32
    if(_putenv_s("TOPSPIN_CREATOR_MATERIAL_COHERENCE","1"))return 2;
#else
    if(setenv("TOPSPIN_CREATOR_MATERIAL_COHERENCE","1",1))return 2;
#endif
    g_xbox_mem_offset=(ptrdiff_t)(uintptr_t)ram;
    if(!mc_save_operation_configure() || !mc_save_session_configure() || !mc_bridge_configure(capture))return 2;
    run("small",2,4,1,1);
    run("large",FULL_COUNT,9,1,1);
    cpu_only=1; run("cpu-only",3,9,1,1);
    skip_read=3; run("preflight-failure",4,4,0,0);
    change_header=3; run("surface-rebound",4,4,0,0);
    change_model=3; run("model-changed",4,4,0,0);
    tracking_error=1; run("tracking-lost",4,4,0,0);
    short_output=1; run("truncated-job",4,4,0,0);
    wrong_proof=1; run("truncated-proof",4,4,0,0);
    skip_read=5; run("encoder-failure",4,4,1,0);
    run("retry",4,4,1,1);
    stale_count=4; run("released-borrowed",4,4,1,1);
    stale_count=1; stale_owned=1; run("released-owned",4,4,0,0);
    stale_export();
    run("after-released-export",4,4,1,1);
    linear_rows();
    printf("%s save preflight (%d failed)\n",faults?"FAIL":"PASS",faults);
    return faults!=0;
}
