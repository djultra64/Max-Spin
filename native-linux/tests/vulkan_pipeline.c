/* GPU resource lifetime and fault injection using inert geometry. djultra64. */
#include "d3d/pc_vulkan.h"
#include "d3d/d3d8_xbox.h"
#include "d3d/d3d8_combiners.h"
#include "d3d/d3d8_vk.h"
#include "d3d/pc_pipeline_cache.h"
#include "kernel/resource_epoch_api.h"
#include <shaderc/shaderc.h>
#include <pthread.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int xbox_ContiguousEpoch(uint32_t a,uint32_t b,uint32_t *c,uint32_t *d,uint64_t *e)
{ (void)a;(void)b;(void)c;(void)d;(void)e;return 0; }
int xbox_Nv2aDrainSnapshot(XboxNv2aDrainState *s) { (void)s;abort(); }
int nv2a_executor_is_owner(void) { return 0; }
VKAPI_ATTR VkResult VKAPI_CALL __real_vkCreateGraphicsPipelines(VkDevice,VkPipelineCache,
    uint32_t,const VkGraphicsPipelineCreateInfo*,const VkAllocationCallbacks*,VkPipeline*);
static unsigned failures;
/* Helper threads create pipelines and shaders as well. */
static pthread_mutex_t counts = PTHREAD_MUTEX_INITIALIZER;
static struct {
    VkPipeline handle;
    unsigned fence_epoch;
} live[PC_PIPE_RESIDENT + 64];
static unsigned created, dropped, cached_calls, retry_calls, binds, submits, fence_epoch = 1;
static unsigned notices, rejected, fault_next, follow_with_loss;
static unsigned fault_key;              /* only pipelines of this kind of draw, 0 for any */
static VkResult injected;
static int lose_shader, lose_fence, reject_material;
static unsigned module_calls;
static unsigned compiler_calls, compiles, reject_compiles;
static uint64_t module_hash=UINT64_C(14695981039346656037);
static double compiler_ms;
shaderc_compiler_t __real_shaderc_compiler_initialize(void);
shaderc_compiler_t __wrap_shaderc_compiler_initialize(void)
{
    ++compiler_calls;
    return __real_shaderc_compiler_initialize();
}
shaderc_compilation_result_t __real_shaderc_compile_into_spv(shaderc_compiler_t,const char *,
    size_t,shaderc_shader_kind,const char *,const char *,shaderc_compile_options_t);
shaderc_compilation_result_t __wrap_shaderc_compile_into_spv(shaderc_compiler_t sc,const char *source,
    size_t size,shaderc_shader_kind kind,const char *name,const char *main,shaderc_compile_options_t opts)
{
    struct timespec a,b;
    pthread_mutex_lock(&counts);
    const int reject = reject_compiles != 0;
    if (reject) --reject_compiles;
    pthread_mutex_unlock(&counts);
    if (reject) return NULL;
    timespec_get(&a,TIME_UTC);
    shaderc_compilation_result_t result=__real_shaderc_compile_into_spv(sc,source,size,kind,name,main,opts);
    timespec_get(&b,TIME_UTC);
    pthread_mutex_lock(&counts);
    compiler_ms+=(b.tv_sec-a.tv_sec)*1000.0+(b.tv_nsec-a.tv_nsec)/1000000.0;
    ++compiles;
    pthread_mutex_unlock(&counts);
    return result;
}
static const char *operation;
static int32_t notice_result;

static void verify(int ok, const char *message)
{
    if (!ok) {
        fprintf(stderr, "FAIL %s\n", message);
        ++failures;
    }
}

static void device_error(const char *stage, int32_t result, void *user)
{
    (void)user;
    ++notices;
    operation = stage;
    notice_result = result;
}

VKAPI_ATTR VkResult VKAPI_CALL __wrap_vkCreateGraphicsPipelines(
    VkDevice device, VkPipelineCache cache, uint32_t count,
    const VkGraphicsPipelineCreateInfo *info, const VkAllocationCallbacks *allocator, VkPipeline *out)
{
    pthread_mutex_lock(&counts);
    if (cache) ++cached_calls;
    else ++retry_calls;
    const VkStencilOpState *stencil = info->pDepthStencilState ? &info->pDepthStencilState->front : NULL;
    const int fail = fault_next != 0 && (!fault_key || (stencil &&
        ((unsigned)stencil->failOp == (fault_key & 7) && (unsigned)stencil->depthFailOp == (fault_key >> 3 & 7))));
    if (fail) {
        --fault_next;
        ++rejected;
    }
    pthread_mutex_unlock(&counts);
    if (fail) {
        memset(out, 0, count * sizeof *out);
        if (follow_with_loss && !cache) return VK_ERROR_DEVICE_LOST;
        return injected;
    }
    VkResult result = __real_vkCreateGraphicsPipelines(device, cache, count, info, allocator, out);
    if (result == VK_SUCCESS) {
        pthread_mutex_lock(&counts);
        for (unsigned i = 0; i < count; ++i) {
            if (created >= sizeof live / sizeof live[0]) exit(4);
            live[created++].handle = out[i];
        }
        pthread_mutex_unlock(&counts);
    }
    return result;
}

VKAPI_ATTR void VKAPI_CALL __real_vkCmdBindPipeline(VkCommandBuffer,VkPipelineBindPoint,VkPipeline);
VKAPI_ATTR void VKAPI_CALL __wrap_vkCmdBindPipeline(VkCommandBuffer cmd,VkPipelineBindPoint point,VkPipeline pipe)
{
    ++binds;
    for (unsigned i = created; i > 0; --i) {
        if (live[i - 1].handle == pipe) {
            live[i - 1].fence_epoch = fence_epoch;
            __real_vkCmdBindPipeline(cmd, point, pipe);
            return;
        }
    }
    verify(0, "bound pipeline without a live handle");
}

VKAPI_ATTR void VKAPI_CALL __real_vkDestroyPipeline(VkDevice,VkPipeline,const VkAllocationCallbacks *);
VKAPI_ATTR void VKAPI_CALL __wrap_vkDestroyPipeline(
    VkDevice device,VkPipeline pipe,const VkAllocationCallbacks *allocator)
{
    for (unsigned i = created; i > 0; --i) {
        if (live[i - 1].handle == pipe) {
            verify(live[i - 1].fence_epoch != fence_epoch, "pipeline destroyed before its recording fence");
            live[i - 1].handle = VK_NULL_HANDLE;
            ++dropped;
            __real_vkDestroyPipeline(device, pipe, allocator);
            return;
        }
    }
    verify(0, "destroyed pipeline without a live handle");
}

VKAPI_ATTR VkResult VKAPI_CALL __real_vkCreateShaderModule(
    VkDevice,const VkShaderModuleCreateInfo *,const VkAllocationCallbacks *,VkShaderModule *);
VKAPI_ATTR VkResult VKAPI_CALL __wrap_vkCreateShaderModule(
    VkDevice device,const VkShaderModuleCreateInfo *info,const VkAllocationCallbacks *allocator,VkShaderModule *out)
{
    pthread_mutex_lock(&counts);
    ++module_calls;
    pthread_mutex_unlock(&counts);
    if(module_calls<=3) {
        const uint8_t *data=(const uint8_t *)info->pCode;
        for(size_t i=0;i<info->codeSize;i++)
            module_hash=(module_hash^data[i])*UINT64_C(1099511628211);
    }
    if (reject_material) {
        reject_material = 0;
        *out = VK_NULL_HANDLE;
        ++rejected;
        return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    }
    if (lose_shader) {
        lose_shader = 0;
        *out = VK_NULL_HANDLE;
        ++rejected;
        return VK_ERROR_DEVICE_LOST;
    }
    return __real_vkCreateShaderModule(device, info, allocator, out);
}

VKAPI_ATTR VkResult VKAPI_CALL __real_vkQueueSubmit(VkQueue,uint32_t,const VkSubmitInfo *,VkFence);
VKAPI_ATTR VkResult VKAPI_CALL __wrap_vkQueueSubmit(
    VkQueue queue,uint32_t count,const VkSubmitInfo *info,VkFence fence)
{
    ++submits;
    return __real_vkQueueSubmit(queue, count, info, fence);
}

VKAPI_ATTR VkResult VKAPI_CALL __real_vkWaitForFences(VkDevice,uint32_t,const VkFence *,VkBool32,uint64_t);
VKAPI_ATTR VkResult VKAPI_CALL __wrap_vkWaitForFences(
    VkDevice device,uint32_t count,const VkFence *fences,VkBool32 all,uint64_t timeout)
{
    VkResult result = __real_vkWaitForFences(device, count, fences, all, timeout);
    if (result == VK_SUCCESS) {
        if (lose_fence) {
            lose_fence = 0;
            ++rejected;
            return VK_ERROR_DEVICE_LOST;
        }
        ++fence_epoch;
    }
    return result;
}

static int draw(unsigned key, uint32_t color)
{
    const PcVkScreenVertex triangle[] = {
        {.x=0,.y=0,.z=0.5f,.w=1,.fog=1,.color=color},
        {.x=30,.y=0,.z=0.5f,.w=1,.fog=1,.color=color},
        {.x=0,.y=30,.z=0.5f,.w=1,.fog=1,.color=color}
    };
    PcVkMaterial material = {
        .cull=D3DCULL_NONE,.color_mask=15,.stencil_test=1,
        .stencil_func=1 + (key & 7),.stencil_fail=1 + ((key >> 3) & 7),
        .depth_fail=1 + ((key >> 6) & 7),.stencil_pass=1 + ((key >> 9) & 7)
    };
    return pc_vk_set_material(&material) && pc_vk_draw_screen(PC_VK_TRIANGLES, triangle, 3, 1);
}

static void pressure(int lose)
{
    const unsigned count = PC_PIPE_RESIDENT + 16;
    const uint32_t color = 0xff51ba0c;
    PcVkFrame frame;
    PcVkPixels pixels;
    verify(pc_vk_clear(NULL,PC_VK_CLEAR_COLOR,0xff112233,1,0), "clear before pressure");
    unsigned base_submits = submits;
    for (unsigned i = 0; i < count; ++i) {
        if (!draw(i, color)) {
            verify(0, "draw under real pipeline pressure");
            return;
        }
    }
    verify(created == count && dropped == 0 && submits == base_submits,
           "all pipelines stay live in the same recording");
    lose_fence = lose;
    PcVkResult result = pc_vk_present(&frame);
    verify(submits == base_submits + 1, "one actual queue submission");
    if (lose) {
        verify(result == PC_VK_FAILED && notices == 1 && notice_result == VK_ERROR_DEVICE_LOST &&
               !pc_vk_ready() && dropped == 0 && rejected == 1 && !lose_fence,
               "device loss during fence wait retains all pipeline handles");
        verify(pc_vk_present(&frame) == PC_VK_FAILED && submits == base_submits + 1,
               "device loss prevents another submit");
        printf("fence loss: created=%u destroyed=%u notices=%u\n", created, dropped, notices);
        return;
    }
    verify(result == PC_VK_OFFSCREEN && dropped == 16, "retirement of 16 pipelines after the fence");
    if (pc_vk_read_rgba(&frame,&pixels)) {
        const uint8_t *p=pixels.rgba+3*pixels.pitch+3*4;
        uint32_t argb=((uint32_t)p[3]<<24)|(p[0]<<16)|(p[1]<<8)|p[2];
        verify(argb==color, "real draw in pressured frame");
    } else verify(0, "readback after pressure");
    verify(draw(count - 1,color) && created == count, "recent pipeline stays cached");
    verify(draw(0,color) && created == count + 1, "old pipeline can be recreated after eviction");
    verify(pc_vk_present(&frame) == PC_VK_OFFSCREEN && dropped == 17, "retirement remains balanced");
    printf("pressure: created=%u destroyed=%u live=%u\n", created, dropped, created - dropped);
}

static void retry_budget(void)
{
    const uint32_t color = 0xff51ba0c;
    PcVkFrame frame;
    verify(draw(7,color) && draw(15,color) && pc_vk_present(&frame) == PC_VK_OFFSCREEN, "seed cache");
    verify(draw(7,color), "keep first pipeline in current recording");
    injected = VK_ERROR_OUT_OF_DEVICE_MEMORY;
    fault_next = 2;
    verify(!draw(23,color) && !fault_next && cached_calls == 3 && retry_calls == 1 &&
           dropped == 1 && created == 2, "one retry after evicting only the idle pipeline");
    fault_next = 1;
    verify(!draw(31,color) && !fault_next && cached_calls == 4 && retry_calls == 1,
           "distinct pipeline in the same recording has no second retry");
    verify(draw(23,color) && cached_calls == 5 && retry_calls == 1,
           "failed allocation does not poison the cache");
    verify(pc_vk_present(&frame) == PC_VK_OFFSCREEN, "submit after transient failures");
    fault_next = 1;
    verify(draw(31,color) && !fault_next && cached_calls == 6 && retry_calls == 2,
           "new submission restores the retry budget");
    verify(pc_vk_present(&frame) == PC_VK_OFFSCREEN && !notices, "transient errors keep device healthy");
    printf("retry budget: cached=%u uncached=%u injected=%u destroyed=%u\n",
           cached_calls, retry_calls, rejected, dropped);
}

/* A failed dedicated shader must not turn a frame into hundreds of
 * identical compiler or driver requests. Compare against the real general
 * material and keep unrelated shaders available. Own work: djultra64. */
static void material_failure(void)
{
    const uint32_t color = 0xff51ba0c;
    const DWORD rgb[8] = {0xc4200000u}, alpha[8] = {0xd4301010u};
    const DWORD out[8] = {0xc0u}, zero[8] = {0};
    PcVkFrame frame;
    PcVkPixels pixels = {0};
    uint8_t reference[4] = {0};
    unsigned initial_modules = module_calls;
    for (unsigned f = 0; f < 3; ++f) {
        verify(pc_vk_clear(NULL, PC_VK_CLEAR_COLOR, 0xff112233, 1, 0), "clear material frame");
        d3d8_combiners_set_nv2a(rgb,alpha,out,out,zero,zero,0x11101,0xe,0x1c80,0,0,0);
        if (!f) reject_material = 1;
        for (unsigned i = 0; i < 100; ++i)
            verify(draw(7,color), "general shader substitutes for unavailable material");
        int read = pc_vk_present(&frame) == PC_VK_OFFSCREEN && pc_vk_read_rgba(&frame,&pixels);
        verify(read, "read material fallback");
        if (read && pixels.rgba) {
            const uint8_t *p = pixels.rgba + 3*pixels.pitch + 3*4;
            if (!f) memcpy(reference,p,4);
            verify(memcmp(reference,p,4)==0 && (p[0]!=0x11 || p[1]!=0x22 || p[2]!=0x33),
                   "substitution produces the same triangle in every frame");
        }
    }
    verify(rejected == 1 && !reject_material && !notices && pc_vk_ready(),
           "one allocation failure leaves the Vulkan device usable");
    verify(module_calls == initial_modules + 2,
           "one dedicated request and one reusable general shader for 300 draws");
    const DWORD texture_rgb[8] = {0xc4c80000u}, texture_alpha[8] = {0xd4d81010u};
    d3d8_combiners_set_nv2a(texture_rgb,texture_alpha,out,out,zero,zero,0x11101,0xe,0x1c80,0,0,1);
    verify(draw(7,color) && pc_vk_present(&frame)==PC_VK_OFFSCREEN &&
           module_calls==initial_modules+3,"unrelated material remains available");
    printf("material-failure: 300 draws, module requests=%u, rejected=%u\n",
           module_calls-initial_modules, rejected);
}

static void device_loss(const char *mode)
{
    const int fragment = !strcmp(mode, "fragment-loss");
    const int vertex = !strcmp(mode, "vertex-loss");
    const int retry = !strcmp(mode, "retry-loss");
    const unsigned base_submits = submits;
    int accepted;
    if (fragment) {
        DWORD zero[8] = {0};
        d3d8_combiners_set_nv2a(zero,zero,zero,zero,zero,zero,1,1,0x1100,0,0,0);
        lose_shader = 1;
        accepted = draw(7,0xff51ba0c);
    } else if (vertex) {
        lose_shader = 1;
        accepted = pc_vk_prepare_program(123,1,0,
            "float4 main(float4 p : POSITION) : SV_Position { return p; }") != PC_VK_MESH_FAILED;
    } else {
        fault_next = retry ? 2 : 1;
        injected = retry ? VK_ERROR_OUT_OF_HOST_MEMORY : VK_ERROR_DEVICE_LOST;
        follow_with_loss = retry;
        accepted = draw(7,0xff51ba0c);
    }
    verify(!accepted, "draw or program must reject device loss");
    verify(rejected == (retry ? 2u : 1u) && !lose_shader && !fault_next &&
           notices == 1 && notice_result == VK_ERROR_DEVICE_LOST &&
           operation && (fragment || vertex ? (!strcmp(operation, "create shader module") || !strcmp(operation, "load shader module")) : !strcmp(operation, "create drawing pipeline")),
           "exactly one host notification originates at the failing Vulkan call");
    verify(cached_calls == (fragment || vertex ? 0u : 1u) && retry_calls == (unsigned)retry &&
           binds == 0 && created == 0 && dropped == 0,
           "no fallback pipeline creation, bind or destruction after device loss");
    PcVkFrame frame;
    verify(!pc_vk_ready() && !draw(7,0xff51ba0c) && pc_vk_present(&frame) == PC_VK_FAILED &&
           submits == base_submits && notices == 1,
           "device remains stopped without another submission");
    printf("%s: accepted=%d cached=%u uncached=%u binds=%u notices=%u\n",
           mode, accepted, cached_calls, retry_calls, binds, notices);
}

/* A picture whose shaders and pipelines are all new, made by the helpers with
 * its commands held back, against the same picture recorded directly. */
enum { KINDS = 60, PROGRAMS = 3 };
static int kinds_picture(uint32_t first, uint32_t *out)
{
    const DWORD out_words[8] = {0xc0u}, zero[8] = {0};
    PcVkFrame frame;
    PcVkPixels pixels = {0};
    int drawn = pc_vk_clear(NULL, PC_VK_CLEAR_COLOR | PC_VK_CLEAR_DEPTH, 0xff112233, 1, 0);
    for (unsigned i = 0; i < KINDS; ++i) {
        /* Three programs in turn: the mapping of one input differs. */
        const DWORD rgb[8] = {0x04200000u | ((first + i) % 3u) << 29}, alpha[8] = {0xd4301010u};
        d3d8_combiners_set_nv2a(rgb,alpha,out_words,out_words,zero,zero,0x11101,0xe,0x1c80,0,0,0);
        const float x = (float)(i % 10) * 6, y = (float)(i / 10) * 5;
        const uint32_t color = 0xff000000u | (i * 4u + 9u) << 16 | (255u - i * 3u) << 8 | (i * 37u & 255u);
        const PcVkScreenVertex triangle[] = {
            {.x=x,.y=y,.z=0.5f,.w=1,.fog=1,.color=color},
            {.x=x+9,.y=y,.z=0.4f,.w=1,.fog=1,.color=color},
            {.x=x,.y=y+8,.z=0.3f,.w=1,.fog=1,.color=color ^ 0x00808080u}
        };
        const unsigned key = first + i;
        PcVkMaterial material = {
            .cull=D3DCULL_NONE,.color_mask=15,.stencil_test=1,.stencil_func=8,.stencil_fail=1 + (key & 7),
            .depth_fail=1 + ((key >> 3) & 7),.stencil_pass=1
        };
        drawn &= pc_vk_set_material(&material) && pc_vk_draw_screen(PC_VK_TRIANGLES, triangle, 3, 1);
        if (i == KINDS / 2) /* a second pass and a clear inside the held list */
            drawn &= pc_vk_clear(NULL, PC_VK_CLEAR_DEPTH, 0, 1, 0);
    }
    drawn &= pc_vk_present(&frame) == PC_VK_OFFSCREEN && pc_vk_read_rgba(&frame,&pixels) && pixels.rgba;
    for (unsigned y = 0; drawn && y < 32; ++y) memcpy(out + y * 64, pixels.rgba + y * pixels.pitch, 64 * 4);
    return drawn;
}

/* Exactly the same workloads with either renderer. Only the immutable
 * blend/shader variants should survive in the dynamic pipeline cache. */
static void match_variants(void)
{
    static uint32_t first[64 * 32], next[64 * 32];
    const int dynamic = pc_vk_match_stats(NULL);
    verify(kinds_picture(0,first),"material variants");
    const unsigned pipelines = created;
    verify(pipelines == (dynamic ? PROGRAMS : KINDS) && compiles == PROGRAMS,
           "immutable state count");
    verify(kinds_picture(0,next) && !memcmp(first,next,sizeof first) && created == pipelines,
           "delayed and immediate draws give the same picture");
    unsigned painted = 0;
    uint32_t hash = 2166136261u;
    for (unsigned i=0; i<64*32; ++i) {
        painted += first[i] != 0xff332211u;
        hash = (hash ^ first[i]) * 16777619u;
    }
    verify(painted > 1000,"expected synthetic geometry");
    printf("variants=%u pipelines=%u painted=%u pixels=%08x\n", KINDS,pipelines,painted,hash);
}

static void helpers(void)
{
    static uint32_t made[64 * 32], known[64 * 32], failed[64 * 32], clear;
    unsigned painted = 0;
    verify(kinds_picture(0, made), "first picture with helpers");
    const unsigned pipelines = created, modules = module_calls;
    verify(pipelines == KINDS && compiles == PROGRAMS, "every new pipeline and program made once");
    verify(kinds_picture(0, known) && created == pipelines && module_calls == modules,
           "the second picture needs nothing new");
    verify(!memcmp(made, known, sizeof made), "held-back commands draw the same picture");
    memcpy(&clear, (const uint8_t[]){0x11,0x22,0x33,0xff}, 4);
    for (unsigned i = 0; i < 64 * 32; ++i) painted += made[i] != clear;
    verify(painted > 1000, "the picture has content");
    /* One helper is refused memory: made again in turn, nothing is lost. */
    injected = VK_ERROR_OUT_OF_DEVICE_MEMORY;
    fault_next = 1;
    /* Stencil state only: other pipelines, same colors. */
    verify(kinds_picture(KINDS, failed) && !fault_next && rejected == 1 && !notices && pc_vk_ready(),
           "a refused pipeline is made again before the submission");
    verify(!memcmp(made, failed, sizeof made), "no draw is missing after the refusal");
    printf("helpers: pipelines=%u programs=%u painted=%u\n", created, compiles, painted);
}

/* What cannot be made at all gets the substitute it has without helpers, in the
 * same picture. The colors can differ, the painted pixels cannot. */
static void helpers_refusal(void)
{
    static uint32_t whole[64 * 32], failed[64 * 32], after[64 * 32], clear;
    unsigned missing = 0;
    memcpy(&clear, (const uint8_t[]){0x11,0x22,0x33,0xff}, 4);
    reject_compiles = PROGRAMS;
    verify(kinds_picture(0, failed) && !reject_compiles && !notices && pc_vk_ready(),
           "a picture whose shaders were all rejected on helpers");
    const unsigned modules = module_calls;
    verify(kinds_picture(0, whole) && module_calls == modules + PROGRAMS,
           "the next picture makes each rejected shader again, once");
    for (unsigned i = 0; i < 64 * 32; ++i) missing += (whole[i] != clear) != (failed[i] != clear);
    verify(!missing, "every draw of a rejected shader is painted with the substitute");
    /* A refusal on the helper and again in place, for one pipeline. The draw is
     * tried once more when it is recorded, as each later draw of its kind. */
    injected = VK_ERROR_INITIALIZATION_FAILED;
    fault_key = 2 * KINDS + 5;
    fault_next = 2;
    verify(kinds_picture(2 * KINDS, after) && !fault_next && !notices && pc_vk_ready() &&
           !memcmp(whole, after, sizeof whole), "a pipeline refused twice is still in the picture");
    fault_key = 0;
    /* Stencil state and program repeat after 192 kinds: 12 of these are new. */
    const unsigned before = cached_calls;
    verify(kinds_picture(3 * KINDS, after) && !memcmp(whole, after, sizeof whole) &&
           cached_calls == before + 12, "later pictures are complete");
    printf("helpers-refusal: pipelines=%u modules=%u refused=%u\n", created, module_calls, rejected);
}

static void helpers_loss(void)
{
    static uint32_t none[64 * 32];
    const unsigned base_submits = submits;
    fault_next = 1;
    injected = VK_ERROR_DEVICE_LOST;
    verify(!kinds_picture(0, none) && !pc_vk_ready() && notices == 1 && notice_result == VK_ERROR_DEVICE_LOST &&
           submits == base_submits, "device loss on a helper stops the picture before its submission");
}

int main(int argc,char **argv)
{
    pc_vk_select_match();
    if (argc != 2) return 2;
    /* The other cases count calls draw by draw. */
#ifdef _WIN32
    _putenv_s("TOPSPIN_HELPERS",strncmp(argv[1],"helpers",7) ? "0" : "4");
#else
    setenv("TOPSPIN_HELPERS",strncmp(argv[1],"helpers",7) ? "0" : "4",1);
#endif
    if (!strncmp(argv[1],"helpers",7)) {
#ifdef _WIN32
        _putenv_s("RECOMP_SHADER_CACHE","0");
#else
        setenv("RECOMP_SHADER_CACHE","0",1);
#endif
    }
    if (!strcmp(argv[1],"precompiled")) {
#ifdef _WIN32
        _putenv_s("RECOMP_SHADER_CACHE","0");
#else
        setenv("RECOMP_SHADER_CACHE","0",1);
#endif
    }
    D3D8VkHost host = {.device_error = device_error};
    d3d8_vk_set_host(&host);
    if (!strcmp(argv[1], "init-loss")) {
        lose_shader = 1;
        verify(!pc_vk_open_canvas(64,32) && !pc_vk_ready() && !pc_vk_open_canvas(64,32),
               "lost device cannot be reused after initialization");
        verify(rejected==1 && notices==1 && module_calls==1 && !created && !binds,
               "initial shader loss stops all subsequent module creation");
        printf("%s init-loss modules=%u notices=%u\n",failures?"FAIL":"PASS",module_calls,notices);
        return failures!=0;
    }
    if (!pc_vk_open_canvas(64,32)) return 3;
    if (!strcmp(argv[1],"precompiled")) {
        PcVkFrame frame;
        verify(draw(7,0xff51ba0c) && pc_vk_present(&frame)==PC_VK_OFFSCREEN,
               "first frame with no on-disk cache");
        printf("startup modules=%u hash=%016llx compilers=%u compiles=%u compile-ms=%.3f\n",
               module_calls,(unsigned long long)module_hash,compiler_calls,compiles,compiler_ms);
        verify(module_calls==3 && !compiler_calls && !compiles,"startup must not compile shaders");
        const char *vs="float4 main(float4 p : POSITION) : SV_Position { return p; }";
        verify(pc_vk_prepare_program(123,1,0,vs)!=PC_VK_MESH_FAILED &&
               pc_vk_prepare_program(123,1,0,vs)!=PC_VK_MESH_FAILED &&
               compiler_calls==1 && compiles==1,"dynamic compiler initialized exactly once, program reused");
    }
    else if (!strcmp(argv[1], "helpers-match")) match_variants();
    else if (!strcmp(argv[1], "helpers")) helpers();
    else if (!strcmp(argv[1], "helpers-loss")) helpers_loss();
    else if (!strcmp(argv[1], "helpers-refusal")) helpers_refusal();
    else if (!strcmp(argv[1], "material-failure")) material_failure();
    else if (!strcmp(argv[1], "pressure")) pressure(0);
    else if (!strcmp(argv[1], "fence-loss")) pressure(1);
    else if (!strcmp(argv[1], "retry-budget")) retry_budget();
    else if (!strcmp(argv[1], "fragment-loss") || !strcmp(argv[1], "vertex-loss") ||
             !strcmp(argv[1], "pipeline-loss") || !strcmp(argv[1], "retry-loss")) device_loss(argv[1]);
    else return 2;
    printf("%s %s (failures=%u)\n", failures ? "FAIL" : "PASS", argv[1], failures);
    return failures != 0;
}
