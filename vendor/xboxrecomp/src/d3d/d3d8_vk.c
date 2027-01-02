#include "nv2a_executor_job.h"
#include "resource_provenance.h"
#include "resource_coherence_backend.h"
#include "resource_epoch_api.h"
#include "resource_mip_layout.h"
#include "d3d8_fog.h"
/*
 * d3d8_vk.c -- the Direct3D 8 device the push-buffer translator draws
 * through, on Vulkan.
 *
 * This is not a general Direct3D 8 implementation. A title whose own Direct3D
 * was recompiled with it never calls this interface; the translator in
 * src/nv2a/nv2a_pgraph_d3d11.c does, and it uses a small part of it:
 *
 *   - render states for depth, stencil, blending, alpha test and colour mask;
 *   - four texture stages with address and filter modes;
 *   - textures created in the title's own format and filled through LockRect;
 *   - pre-transformed vertices (XYZRHW | DIFFUSE | TEX1) by DrawPrimitiveUP;
 *   - Clear, Present, and the back buffer read back for captures;
 *   - the extras beside the interface: NV2A vertex programs
 *     (d3d8_Nv2aProgramDraw), register combiners (d3d8_combiners_set_nv2a),
 *     the surface clip, the blend colour and point sprites.
 *
 * That part is implemented here and the rest of the vtable answers without
 * doing anything.
 *
 * Native builds carry precompiled fixed and compute shaders. Setup translates
 * the local edition's vertex programs with the same emitter as the on-demand
 * path. Dynamic variants and combiners still use shaderc when needed.
 * With a cache folder set (d3d8_vk_set_cache_dir), the SPIR-V and the driver's
 * pipeline cache are kept there between runs (d3d8_vk_cache.h), so a shader
 * met in an earlier run is not compiled again.
 *
 * The picture is drawn into an off-screen target `render scale` times the
 * title's 640x480 and copied to the window at present, scaled and letterboxed.
 * Without a window (see d3d8_vk.h) it is drawn all the same.
 *
 * One executor records draws. Shutdown synchronizes with submission.
 */

#include "d3d8_xbox.h"
#include "d3d8_swizzle.h"
#include "d3d8_combiners.h"
#include "d3d8_vk.h"
#include "d3d8_present.h"  /* d3d8_canvas_width */
#include "d3d8_readback.h"
#include "d3d8_vk_cache.h"
#include "d3d8_vk_rt.h"
#include "visual_scene_wsi.h"
#include "win32_compat.h"   /* GetTickCount64 */

#include <vulkan/vulkan.h>
#include "sprite_xbr_vk.h"
#include "d3d8_vk_snapshot.h"
#include "pc_present_stats.h"
#include "vk_resource_versions.h"
_Static_assert(RJP_WRITES>=VKR_ENTRIES,"producer ledger must cover every live backend image");
#include <shaderc/shaderc.h>

#include <stdio.h>
#include <pthread.h>
#include <signal.h>
#ifndef _WIN32
#include <unistd.h>
#endif
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
static int scene_source_active(void);
static void scene_source_receipt(void);
#include "pc_vulkan.h"
#include "../kernel/pc_frame_tag.h" /* types only, no symbols */
#include "pc_gpu.h"
#include "pc_texture_bytes.h"
#include "pc_dxt.h"
static int scene_wsi_defer(void);
static int scene_wsi_wait_ok(VkResult);
static void scene_wsi_changed(void);

#ifndef D3D_OK
#define D3D_OK ((HRESULT)0)
#endif
#ifndef D3DERR_INVALIDCALL
#define D3DERR_INVALIDCALL ((HRESULT)0x8876086CL)
#endif

UINT d3d8_format_bpp(D3DFORMAT fmt);
/* Proposal disabled until explicit pre-device configure; executor owner only. */
static D3D8VkSnapshotOwner sn_owner;
static void *sn_owner_user;
static int sn_enabled,sn_live;
static uint64_t sn_device_generation=1;
static uint64_t sn_draw_serial;
static VfpGeneration sn_generation;
static VkResourceVersions sn_versions;
static VksContext *sn_context;
static int sn_accessible(void){return sn_enabled&&sn_owner&&sn_owner(sn_owner_user)&&!sn_versions.broken;}
static void sn_touch(VkImage image){
 if(!sn_enabled||!image)return;
 if(sn_live&&!sn_accessible()){sn_versions.broken=1;return;}
 (void)vkr_touch(&sn_versions,image);
}
static void sn_destroy_image(VkDevice device,VkImage image,const VkAllocationCallbacks*allocation){
 if(sn_enabled){
  if(sn_live&&!sn_accessible())sn_versions.broken=1;
  /* Copy the real identity before removal. Cached/inactive targets and
   * borrowed Surface aliases remain live and never reach this destructor. */
  if(rjp_enabled()){VksSource*source=vkr_image(&sn_versions,image);if(source)rjp_forget_allocation(source->storage_identity);}
  vkr_forget(&sn_versions,image);
 }
 vkDestroyImage(device,image,allocation);
}


/* Exact low-level writer coverage; RAW callbacks may only account/classify.
 * The original Vulkan operation still executes exactly once. djultra64. */
#include "visual_scene_journal_backend.h"
#define vkCmdDraw(...) (vsj_backend_raw(VSJ_RAW_DRAW,__func__,__LINE__),vkCmdDraw(__VA_ARGS__))
#define vkCmdDrawIndexed(...) (vsj_backend_raw(VSJ_RAW_INDEXED_DRAW,__func__,__LINE__),vkCmdDrawIndexed(__VA_ARGS__))
#define vkCmdClearAttachments(...) (vsj_backend_raw(VSJ_RAW_CLEAR_ATTACHMENTS,__func__,__LINE__),vkCmdClearAttachments(__VA_ARGS__))
#define vkCmdClearColorImage(...) (vsj_backend_raw(VSJ_RAW_CLEAR_IMAGE,__func__,__LINE__),vkCmdClearColorImage(__VA_ARGS__))
#define vkCmdCopyBufferToImage(...) (vsj_backend_raw(VSJ_RAW_UPLOAD,__func__,__LINE__),vkCmdCopyBufferToImage(__VA_ARGS__))
#define vkCmdBlitImage(...) (vsj_backend_raw(VSJ_RAW_BLIT,__func__,__LINE__),vkCmdBlitImage(__VA_ARGS__))

/* Work recorded for the presentation in progress. Render owner only: it goes
 * into that presentation's record when pc_vk_present returns. djultra64. */
enum { COPY_STAGE, COPY_FEEDBACK, COPY_MIGRATE, COPY_PACK, COPY_READ, COPY_REASONS };
enum { FLUSH_OTHER, FLUSH_RING, FLUSH_RESERVE, FLUSH_EVICT, FLUSH_READ, FLUSH_REASONS };
enum { DRAIN_ONE_SLOT, DRAIN_CAPTURE, DRAIN_SNAPSHOT, DRAIN_OVERLAY, DRAIN_WINDOW,
       DRAIN_NO_SIGNAL, DRAIN_RESIZE, DRAIN_REASONS };
typedef struct {
    /* Every counter up to upload_bytes is a sum (gpu_work_add). */
    uint32_t submissions, draws, verified, passes, barriers, clears;
    uint32_t pipeline_binds, set_binds, set_writes, set_hits, state_skips, constant_hits;
    uint32_t copies[COPY_REASONS], flushes[FLUSH_REASONS], drains[DRAIN_REASONS];
    uint32_t evictions, reduce_failures;
    uint64_t upload_bytes, peak_targets;
} GpuWork;
static GpuWork gpu_work;
#define vkCmdPipelineBarrier(...) (gpu_work.barriers++,vkCmdPipelineBarrier(__VA_ARGS__))
#define vkCmdBeginRenderPass(...) (gpu_work.passes++,vkCmdBeginRenderPass(__VA_ARGS__))

#define MAX_RS      512
#define STAGES      4
#define LOG(...)    do { fprintf(stderr, "[D3D8-VK] " __VA_ARGS__); fputc('\n', stderr); } while (0)

/* ── Host, settings ────────────────────────────────────────────────────── */

static D3D8VkHost s_host;
static int        s_have_host;

void d3d8_vk_set_host(const D3D8VkHost *host)
{
    s_have_host = host != NULL;
    if (host)
        s_host = *host;
}

static D3D8VkOverlay s_overlay;
static int            s_have_overlay;

void d3d8_vk_set_overlay(const D3D8VkOverlay *overlay)
{
    s_have_overlay = overlay != NULL && overlay->active && overlay->draw;
    if (overlay)
        s_overlay = *overlay;
}

/* The shader cache's folder (d3d8_vk.h). RECOMP_SHADER_CACHE overrides it: a
 * folder, or 0 / off for none. */
static char s_cache_dir[1024];
void d3d8_vk_set_cache_dir(const char *dir)
{
    snprintf(s_cache_dir, sizeof s_cache_dir, "%s", dir ? dir : "");
}

#define D3D8_VK_GUEST_RASTER_SCALE 1
static unsigned s_render_scale = 1;
static uint32_t s_guest_raster_num=1,s_guest_raster_den=1;
static int s_guest_raster_explicit;
static struct { uint32_t width,height,aa1_pitch,aa1_lines; } s_pc_raster;
static PcVkRasterFit s_fit_raster;
static int      s_scaling, s_keep_aspect = 1, s_linear = 1, s_vsync;
static unsigned s_aspect_num = 4, s_aspect_den = 3;
/* Widescreen canvas (d3d8_present.h): the title's target widened to num:den. */
static unsigned s_canvas_num, s_canvas_den;
/* Logical placement shared with the explicit draw and replay interfaces. */
static float s_place_kx = 1.0f, s_place_bx = 0.0f;
float d3d8_GetCanvasScaleX(void);
float d3d8_GetCanvasScaleY(void);

void d3d8_present_enable_scaling(int enable)       { s_scaling = enable; }
void d3d8_present_set_render_scale(unsigned scale) { s_render_scale = scale < 1 ? 1 : scale > 4 ? 4 : scale; }
void d3d8_present_set_canvas_aspect(unsigned num, unsigned den) { s_canvas_num = num; s_canvas_den = den; }
void d3d8_present_set_aspect(int keep, unsigned num, unsigned den)
{
    s_keep_aspect = keep;
    if (num && den) { s_aspect_num = num; s_aspect_den = den; }
}
void d3d8_present_set_vsync(int vsync)             { s_vsync = vsync; }
void d3d8_present_set_linear_filter(int linear)    { s_linear = linear; }
/* The title's own 60 Hz timer paces the frames here; the display never does. */
int  d3d8_present_display_paced(void)              { return 0; }
/* The title's gamma ramp, applied to what the window shows (gamma_pass below).
 * Captures read the picture before it and apply the ramp themselves. */
static float s_gamma[256][4];
static int   s_gamma_on, s_gamma_dirty;
void d3d8_gamma_set(const void *ramp)
{
    const D3DGAMMARAMP *r = ramp;
    int i, on = 0;
    if (!r)
        return;
    for (i = 0; i < 256; i++) {
        s_gamma[i][0] = (float)r->red[i] / 65535.0f;
        s_gamma[i][1] = (float)r->green[i] / 65535.0f;
        s_gamma[i][2] = (float)r->blue[i] / 65535.0f;
        s_gamma[i][3] = 1.0f;
        if (r->red[i] != i * 257 || r->green[i] != i * 257 || r->blue[i] != i * 257)
            on = 1;
    }
    s_gamma_on = on;
    s_gamma_dirty = 1;
}

void pc_vk_set_display_curve(const uint8_t rgb[768])
{
    D3DGAMMARAMP ramp;
    for (unsigned i = 0; i < 256; ++i) {
        ramp.red[i]   = (uint16_t)(rgb[i]       * 257u);
        ramp.green[i] = (uint16_t)(rgb[i + 256] * 257u);
        ramp.blue[i]  = (uint16_t)(rgb[i + 512] * 257u);
    }
    d3d8_gamma_set(&ramp);
}

static const char *g_window_title = "Xbox Game";
void xbox_D3D8SetWindowTitle(const char *title)    { if (title && *title) g_window_title = title; }
volatile int g_suppress_present = 0;

/* ── Vulkan state ──────────────────────────────────────────────────────── */

typedef struct {
    VkBuffer       buf;
    VkDeviceMemory mem;
    uint8_t       *map;
    VkDeviceSize   size, at;
    int            coherent;    /* 0: host-cached only; invalidate before the CPU reads */
} Ring;

typedef struct { VkImage img; VkDeviceMemory mem; VkImageView view; } Retired;

#define MAX_TEX_LEVELS 15

typedef struct VkTex {
    IDirect3DTexture8 iface;
    LONG       ref;
    int        cube;           /* six layers, same base interface prefix */
    BYTE      *faces[5];       /* contiguous mip bytes for faces 1..5 */
    uint32_t   face_have[6],face_locked[6];
    int        borrowed;       /* render-target cache owns image/allocation */
    UINT       width, height;
    D3DFORMAT  format;
    BYTE      *sys;             /* what LockRect hands out: the title's bytes */
    UINT       pitch, sys_bytes;
    /* Each face stores its mip chain in one tightly packed allocation. */
    UINT       levels;
    UINT       lvl_pitch[MAX_TEX_LEVELS];
    uint32_t   lvl_offset[MAX_TEX_LEVELS + 1];
    uint32_t   have;            /* levels the title wrote since the image was made */
    VkImage        img;
    VkDeviceMemory mem;
    VkImageView    view;
    VkImageView sprite_view;
    SxVkAuth sprite_auth;
    uint64_t sprite_storage,sprite_version;
    uint64_t   used_frame;      /* last frame a draw sampled img */
} VkTex;

static VkImageView sx_view(const VkTex*,unsigned);
static void sx_device_ready(void);
#include "d3d8_sprite_xbr.h"
static const IDirect3DTexture8Vtbl g_tex_vtbl;
static const IDirect3DCubeTexture8Vtbl g_cube_vtbl;

typedef struct {
    IDirect3DSurface8 iface;
    LONG  ref;
    BYTE *pixels;
} VkBackSurface;

#include "pc_pipeline_cache.h"
#include "pc_mesh_upload.h"
#include "pc_attachment_import.h"
#include "pc_view_import.h"

/* Entries keep their address until eviction (rt_evict), which first waits for
 * the GPU and unbinds them. A target's guest memory lifetime is the kernel's
 * contiguous allocation epoch. Own integration: djultra64. */
#define RT_COLOR_LIMIT 4096u
#define RT_DEPTH_LIMIT 1024u
#define RT_BUDGET_MIN (UINT64_C(256)*1024u*1024u)
#define RT_BUDGET_MAX (UINT64_C(1536)*1024u*1024u)
/* A raster above 2160 lines (the 2x2 supersampled ones) may take a quarter of
 * the heap up to 2 GiB. The title policy decides whether that is enough. */
#define RT_BUDGET_EXTENDED_MAX (UINT64_C(2048)*1024u*1024u)
#define RT_ORDINARY_LINES 2160u
#define RT_COMMON_USAGE (VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT)
#define RT_COLOR_USAGE (RT_COMMON_USAGE | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)
#define RT_DEPTH_USAGE (RT_COMMON_USAGE | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT)
typedef struct {
    uint64_t epoch; int tracked;    /* kernel epoch at the last select */
    uint64_t used, used_frame;      /* rt_serial and present count of last use */
    uint64_t written;               /* rt_serial of the last GPU write */
    VkDeviceSize charge;
} RtLife;
/* For the second picture: the recording whose passes into this surface are
 * drawn once more, the look through its commands that last saw it drawn into,
 * sampled by a draw that is drawn once more, and drawn into by a figure as a
 * shadow map, which of its aspects have been written completely, whether it
 * begins as a copy of the title's, and whether something has read it. */
typedef struct { uint64_t recording; uint32_t drawn, sampled, light; VkImageAspectFlags ready; uint8_t copied, read; } RtAgain;
typedef struct {
    VkTex tex;
    VkImageView stencil_view;
    VkFramebuffer framebuffer;
    VkDescriptorPool pool;
    VkDescriptorSet set;
    uint64_t written, copied;       /* copied: the recording that last refreshed it */
    RtAgain again;
    VkDeviceSize charge;
} RtPackedDepth;
typedef struct {
    uint32_t addr,w,h,pitch,zformat,raster_width,raster_height;
    VkImage img; VkDeviceMemory mem; VkImageView view;
    VkImageLayout layout;
    VkTex sample; /* borrowed image, depth-only view for sampler2D */
    RtPackedDepth *packed;
    RtLife life;
    uint64_t sampled;               /* the recording that last sampled it */
    RtAgain again;
} RtDepth;
typedef struct {
    PcAttachment desc;
    uint32_t raster_width,raster_height;
    int depth_only,current;
    int displayed;                  /* its present contents' owner reached the display */
    VkFormat color_format;
    unsigned color_bytes;
    VkTex tex;
    VkTex normalized; /* stable per-view metadata; image owned by tex/cache */
    VkImageLayout layout;
    VkRenderPass pass;
    VkFramebuffer fb;
    RtDepth *depth;
    RtLife life;
    uint64_t sampled;               /* as in RtDepth */
    RtAgain again;
    /* A copy that a draw into this target samples, as the NV2A reads the
     * surface it is writing. Refreshed only after the target changed. */
    VkTex feedback, feedback_normalized;
    uint64_t feedback_written, feedback_copied; /* copied: as in RtPackedDepth */
    RtAgain feedback_again;
    VkDeviceSize feedback_charge;
} RtColor;
/* The index may grow, but objects and embedded borrowed interfaces never move.
 * The budget covers RT allocations only (actual VkMemoryRequirements.size):
 * a quarter of the device-local heap within 256..1536MiB (2048MiB above 2160
 * lines), or
 * RECOMP_RT_BUDGET_MB. It is not reported physical VRAM; guest memory,
 * ordinary textures and the host swapchain are separate accounting domains. */
static RtDepth **rt_depths;
static RtColor **rt_colors;
static unsigned rt_color_n,rt_depth_n,rt_color_cap,rt_depth_cap;
static uint64_t rt_gpu_bytes,rt_budget,rt_serial,rt_presents;
static uint64_t read_receipt; /* includes intermediate pictures, unlike target aging */
static uint64_t rt_budget_extended;
static void **rt_index_prepare(void **old,unsigned cap,unsigned n,unsigned limit,unsigned *next_cap)
{
    *next_cap=cap;
    if(n>=limit)return NULL;
    if(n<cap)return old;
    unsigned wanted=cap?cap*2u:64u;if(wanted>limit)wanted=limit;
    void **next=malloc((size_t)wanted*sizeof *next);if(!next)return NULL;
    if(n)memcpy(next,old,(size_t)n*sizeof *next);
    *next_cap=wanted;return next;
}
static RtColor *rt_active;
static RtColor *rt_presented;
/* The PC canvas can already contain the completed frame. The active render
 * target and even its address can be reused before window presentation. */
static int rt_display_resolved;
static uint64_t rt_display_recording;
static unsigned rt_display_draws;
static uint32_t rt_missing_at_completion;
void d3d8_SetScissorRect(UINT x,UINT y,UINT width,UINT height);

typedef struct { uint32_t hash, used; int points; uint32_t shader; uint64_t last; } ProgEntry;
#define PROG_SLOTS 256
typedef struct {
    uint32_t size,shader;
    uint8_t key[sizeof(NV2ACombinerState)];
} CombEntry;
#define COMB_SLOTS 256
#define MAX_SHADERS 1024
/* Every swap chain image must be known: an acquired index names any of them. */
#define SWAP_IMAGES 32
#define DPOOL_SETS 8192 /* descriptor sets per frame before a flush */
/* Each HLSL text made into a module this run, by two hashes of it and its
 * stage: the same text gets the same module. Twice MAX_SHADERS, never full. */
typedef struct { VkcShaderId source; uint32_t id, in_place; } ShaderSeen; /* in_place: a helper failed */
#define SEEN_SLOTS (2 * MAX_SHADERS)

/* Upload and draw command buffers form one submission. Present signals
 * belong to swap images and synchronous readback storage stays shared. */
enum { FRAME_SLOTS = 2 };
/* Timestamps of one submission: before its uploads, after them, after its
 * draws, then a pair around each separately timed span. */
enum { STAMP_BEGIN, STAMP_UPLOADED, STAMP_END, GPU_STAMPS, GPU_SPANS = 16,
       GPU_QUERIES = GPU_STAMPS + 2 * GPU_SPANS,
       /* One recording in GPU_PASS_EVERY also times its first render passes. */
       GPU_PASSES = 128, GPU_PASS_EVERY = 64,
       /* A recording can go to the GPU in parts, see frame_part. The end of
        * each and the begin of the next are timed, in the last queries. */
       FRAME_PARTS = 8, PART_DRAWS = 200, GPU_PART_QUERIES = GPU_QUERIES + 2 * GPU_PASSES,
       GPU_ALL_QUERIES = GPU_PART_QUERIES + 2 * (FRAME_PARTS - 1) };
typedef struct {
    VkCommandPool pool;
    VkCommandBuffer cmd, cmd_up;
    VkFence fence;
    VkSemaphore acquired;
    VkDescriptorPool dpool;
    Ring vtx, idx, ubo, stage, gamma_ubo;
    VkDescriptorSet gamma_set;
    Retired *retired;
    int retired_n, retired_cap;
    int capture;
    uint64_t serial; /* zero until accepted, cleared only on proven completion */
    VkQueryPool queries;            /* none if the queue has no usable timestamps */
    int      outstanding;           /* submitted and its retirement not recorded; gpu_lock */
    uint64_t submitted_serial;      /* of that submission; gpu_lock */
    uint64_t presentation;          /* gpu_frame that owns the submission */
    uint64_t submitted_ns;          /* clock just before its queue submission */
    int stamped, span_open;         /* this recording has queries, open pair or -1 */
    unsigned spans, spans_lost;
    uint8_t span_stage[GPU_SPANS];
    int passes_timed, pass_open;    /* open pair, or -1 */
    unsigned passes, passes_lost;
    uint16_t pass_size[GPU_PASSES][2];
    VkCommandBuffer part[FRAME_PARTS - 1][2];   /* draws and uploads after a split */
    unsigned parts, part_draws;     /* splits of this recording, its draws at the last one */
} FrameSlot;

static struct {
    int ready;
    int device_failed;
    uint32_t max_raster_width,max_raster_height;
    VkInstance       inst;
    VkPhysicalDevice phys;
    VkDevice         dev;
    uint32_t         qfam;
    VkQueue          queue;
    VkPhysicalDeviceMemoryProperties memprops;
    VkDeviceSize     ubo_align;
    uint64_t         stamp_mask;    /* valid timestamp bits, 0 if not measured */
    double           stamp_ns;

    VkSurfaceKHR     surface;
    int              window_requested, surface_lost, prefer_fifo;
    unsigned         wsi_errors;
    VkSwapchainKHR   swap;
    VkImage          swap_img[SWAP_IMAGES];
    VkSemaphore      swap_ready[SWAP_IMAGES];
    int              must_replace_swap;
    uint32_t         swap_n;
    char             gpu_name[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE];
    VkPresentModeKHR present_mode;
    VkExtent2D       swap_ext;
    VkExtent2D       swap_drawable;  /* request before compositor constraints */
    int              refreshed_suboptimal;
    VkFormat         swap_fmt;
    VkImageUsageFlags swap_usage; /* successful swapchain image contract */
    /* The overlay's pass and, per swap-chain image, what it draws into. */
    VkRenderPass     ov_pass;
    VkFormat         ov_fmt;
    uint32_t         ov_gen;
    VkImageView      ov_view[SWAP_IMAGES];
    VkFramebuffer    ov_fb[SWAP_IMAGES];

    uint32_t lw, lh, scale, tw, th;         /* title size, scale, target size */
    VkFormat       depth_fmt;
    VkImage        color, depth;
    VkDeviceMemory color_mem, depth_mem;
    VkImageView    color_view, depth_view;
    VkRenderPass   pass;
    VkFramebuffer  fb;

    /* The picture after the gamma ramp, which is what the window is given. */
    VkImage        final;
    VkDeviceMemory final_mem;
    VkImageView    final_view;
    VkRenderPass   gamma_pass;
    VkFramebuffer  gamma_fb;
    VkDescriptorSetLayout gamma_dsl;
    VkPipelineLayout      gamma_pl;
    VkDescriptorPool      gamma_pool;
    VkPipeline            gamma_pipe;

    VkRenderPass          packed_depth_pass;
    VkDescriptorSetLayout packed_depth_dsl;
    VkPipelineLayout      packed_depth_pl;
    VkPipeline            packed_depth_pipe;

    FrameSlot slots[FRAME_SLOTS], *work;
    unsigned slot_count;
    VkCommandBuffer cmd, cmd_up; /* active slot aliases for draw helpers */
    int      frame_open, in_pass;
    uint64_t canvas_read_submission;
    uint64_t display_read_submission, display_read_receipt;
    uint64_t canvas_present_submission;
    uint64_t frame;

    Ring readback;

    VkDescriptorSetLayout dsl;
    VkPipelineLayout      pl;
    uint32_t              sets_used;    /* from dpool since frame_begin */
    VkSampler             samplers[4][4][2][2][3][2];
    float                 max_anisotropy; /* enabled device limit;1 disables */
    VkImage        dummy;
    VkDeviceMemory dummy_mem;
    VkImageView    dummy_view;
    VkImage dummy_cube;VkDeviceMemory dummy_cube_mem;VkImageView dummy_cube_view;

    shaderc_compiler_t        sc;
    shaderc_compile_options_t sc_opts;
    VkPipelineCache pcache;
    VkcDevice       pcache_dev;
    int             expand_indices;
    uint32_t        pcache_new;     /* unsaved changes since the last snapshot */
    uint64_t        pcache_hash;    /* of the data last read or written: unchanged is not written */
    ULONGLONG       pcache_last_new;
    /* What shaders and pipelines cost: counts and microseconds. */
    uint32_t spv_hits, spv_misses, spv_reused, spv_builtin, prepared_vertices, pipes_made;
    uint64_t spv_load_us, spv_compile_us, pipes_us;
    uint32_t perf_printed;
    VkShaderModule shaders[MAX_SHADERS];
    uint32_t       shader_n;
    ShaderSeen     seen[SEEN_SLOTS];
    uint32_t       vs_fixed, ps_tex, ps_notex;
    uint32_t       surface_ps[PC_MAT_COUNT];
    uint8_t        surface_rejected[PC_MAT_COUNT];

    PcPipelineCache pipelines;
    ProgEntry progs[PROG_SLOTS];
    ProgEntry *last_prog;
    int       prog_n;
    uint64_t  prog_tick;
    CombEntry combs[COMB_SLOTS];
    unsigned last_comb;

    /* What the command buffer currently has bound. */
    VkPipeline      bound_pipe;
    VkDescriptorSet bound_set;
    VkImageView     set_views[STAGES];
    VkSampler       set_samplers[STAGES];
    uint32_t        dyn_off[3];
    int             scissor_dirty;

    /* Device state as the translator set it. */
    DWORD  rs[MAX_RS];
    DWORD  tss[STAGES][32];
    VkTex *tex[STAGES];
    uint32_t scissor[4];            /* x, y, w, h in title pixels; w 0 = none */
    float  blend_color[4];
    int    polygon_offset;
    float  polygon_slope, polygon_units;
    int    points;
    float  point_size;
    uint32_t consts_version;
    uint32_t consts_off;
    int      consts_frame_valid;
} vk;

static int shutdown_lock_until(pthread_mutex_t *lock, ULONGLONG deadline)
{
    while (pthread_mutex_trylock(lock) != 0) {
        if (GetTickCount64() >= deadline) return 0;
        Sleep(1);
    }
    return 1;
}

static PcFrameTag draw_tag;
#include "d3d8_vk_helpers.inc"

static IDirect3DDevice8 g_device;
static int g_device_made;
/* Immutable after device creation: cached borrowed views remain valid until
 * exit. Added density applies to RGBA and matching depth, and in whole steps
 * to the spectators' figures (figure_steps). Other RGB565 targets and
 * independent depth-only shadow products keep their original resolution.
 * Own integration: djultra64. */
int pc_vk_set_raster(uint32_t width,uint32_t height,uint32_t aa1_width,uint32_t aa1_height)
{
    if(vk.ready || vk.dev || g_device_made || !width || !height ||
       (!!aa1_width != !!aa1_height) || aa1_width>UINT32_MAX/8u) return 0;
    s_pc_raster.width=width;
    s_pc_raster.height=height;
    s_pc_raster.aa1_pitch=aa1_width*8u; /* two RGBA samples per column */
    s_pc_raster.aa1_lines=aa1_height;
    s_guest_raster_explicit=0;
    return 1;
}

int d3d8_vk_set_guest_raster_scale(uint32_t n,uint32_t d)
{
    if(vk.ready || vk.dev || g_device_made || !n || !d || n>16384u || d>16384u
       || n<d || (uint64_t)n>3u*(uint64_t)d) return 0;
    uint32_t a=n,b=d;while(b){uint32_t r=a%b;a=b;b=r;}
    memset(&s_pc_raster,0,sizeof s_pc_raster);
    s_guest_raster_num=n/a;s_guest_raster_den=d/a;s_guest_raster_explicit=1;
    return 1;
}
/* pass_begin uses a full-attachment viewport with y=height,height=-height.
 * Thus both endpoints [0,extent] must fit the chosen device's viewport range,
 * independently of image/framebuffer limits. Never round a float bound up. */
static int raster_limits_from_properties(const VkPhysicalDeviceLimits *p,uint32_t *w,uint32_t *h)
{
    if(!p || !w || !h || !isfinite(p->viewportBoundsRange[0])
       || !isfinite(p->viewportBoundsRange[1]) || p->viewportBoundsRange[0]>0
       || p->viewportBoundsRange[1]<1) return 0;
    uint32_t x=p->maxImageDimension2D,y=x;
    if(x>p->maxFramebufferWidth)x=p->maxFramebufferWidth;
    if(y>p->maxFramebufferHeight)y=p->maxFramebufferHeight;
    if(x>p->maxViewportDimensions[0])x=p->maxViewportDimensions[0];
    if(y>p->maxViewportDimensions[1])y=p->maxViewportDimensions[1];
    double bound=floor((double)p->viewportBoundsRange[1]);
    if((double)x>bound)x=(uint32_t)bound;
    if((double)y>bound)y=(uint32_t)bound;
    if(!x||!y)return 0;
    *w=x;*h=y;return 1;
}
static int raster_size(uint32_t w,uint32_t h,int denser,uint32_t aa1_pitch,
                       uint32_t *rw,uint32_t *rh)
{
    uint32_t n=denser?s_guest_raster_num:1,d=denser?s_guest_raster_den:1;
    uint64_t x=((uint64_t)w*n+d/2u)/d,y=((uint64_t)h*n+d/2u)/d;
    if(denser && s_pc_raster.width) {
        /* Derive the line density from pitch, which is stable across clips.
         * A first partial clear can be followed by a larger viewport. Both
         * must use the same physical row spacing for color/depth migration.
         * AA0, the 720p double-width menu and small targets keep their scale. */
        uint32_t lines=aa1_pitch && aa1_pitch==s_pc_raster.aa1_pitch
                       ? s_pc_raster.aa1_lines : vk.lh;
        x=((uint64_t)w*s_pc_raster.width+vk.lw/2u)/vk.lw;
        y=((uint64_t)h*s_pc_raster.height+lines/2u)/lines;
    }
    uint32_t mw=vk.max_raster_width?vk.max_raster_width:4096u;
    uint32_t mh=vk.max_raster_height?vk.max_raster_height:4096u;
    if(!x||!y||x>mw||y>mh)return 0;
    *rw=(uint32_t)x;*rh=(uint32_t)y;return 1;
}
/* The title draws each spectator as a real figure into its own 64x128 RGB565
 * target and puts that on a card in the stands. The colors are positions in a
 * small palette and black is cut out by an exact color key, so the card must
 * be read with point sampling: averaged positions are other colors. Its steps
 * are therefore as large as the pixels of the figure, whatever the canvas
 * does. Drawing the figure itself with the density of the canvas removes them
 * and leaves the sampling, the key and the palette exact.
 * Whole steps up to FIGURE_STEPS. RECOMP_FIGURE_DENSITY=0 keeps the original
 * size, 2 to 6 is a lower limit. Own work: djultra64. */
enum { FIGURE_STEPS = 6 };
static uint32_t figure_limit = UINT32_MAX;      /* not read yet */
static struct { unsigned targets; uint64_t selections, small; uint32_t width, height; } figure_count;
static int figure_target(const PcAttachment *d)
{
    return d->color && d->zeta && d->format==PC_TARGET_RGB565 && d->depth_bits==16
        && d->color_pitch==128u && d->zeta_pitch==128u && d->width<=64u && d->height<=128u;
}
static uint32_t figure_steps(void)
{
    if(figure_limit==UINT32_MAX) {
        const char *e=getenv("RECOMP_FIGURE_DENSITY");
        figure_limit=FIGURE_STEPS;
        if(e && *e>='0' && *e<='6' && !e[1]) figure_limit=(uint32_t)(*e-'0');
    }
    const uint32_t steps=vk.lh ? (vk.th+vk.lh/2u)/vk.lh : 1u;
    const uint32_t most=steps<figure_limit?steps:figure_limit;
    return most>1u?most:1u;
}
/* Totals since the start, each time the figures drawn have doubled. */
static void figure_line(void)
{
    static uint64_t next=1;
    if(figure_count.selections<next) return;
    next=figure_count.selections*2u;
    fprintf(stderr,"  [FIGURE-AA] steps=%u targets=%u size=%ux%u drawn=%llu original_size=%llu\n",
            figure_steps(),figure_count.targets,figure_count.width,figure_count.height,
            (unsigned long long)figure_count.selections,(unsigned long long)figure_count.small);
}

int d3d8_vk_raster_limits(uint32_t *w,uint32_t *h)
{
    if(!vk.ready||!w||!h||!vk.max_raster_width||!vk.max_raster_height)return 0;
    *w=vk.max_raster_width;*h=vk.max_raster_height;return 1;
}


/* ── Small helpers ─────────────────────────────────────────────────────── */

#define VKC(call) do { VkResult r_ = (call); if (r_ != VK_SUCCESS) { \
    LOG("%s failed (%d) at line %d", #call, (int)r_, __LINE__); } } while (0)

static uint32_t mem_type(uint32_t bits, VkMemoryPropertyFlags want)
{
    uint32_t i;
    for (i = 0; i < vk.memprops.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (vk.memprops.memoryTypes[i].propertyFlags & want) == want)
            return i;
    return 0;
}

static uint32_t mem_type_any(uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags avoid)
{
    uint32_t i;
    for (i = 0; i < vk.memprops.memoryTypeCount; i++) {
        VkMemoryPropertyFlags f = vk.memprops.memoryTypes[i].propertyFlags;
        if ((bits & (1u << i)) && (f & want) == want && !(f & avoid))
            return i;
    }
    return UINT32_MAX;
}

/* `readback`: the CPU reads this buffer, so prefer host-cached memory. Plain
 * host-visible memory can be uncached (write-combined) -- the Steam Deck's APU
 * is one -- where reading a picture back costs hundreds of milliseconds.
 * Without a cached type the buffer is the plain one it always was. */
static int ring_make_ex(Ring *r, VkDeviceSize size, VkBufferUsageFlags usage, int readback)
{
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    VkMemoryRequirements mr;
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    void *p = NULL;
    uint32_t type = UINT32_MAX;
    int coherent = 1;

    bi.size = size;
    bi.usage = usage;
    if (vkCreateBuffer(vk.dev, &bi, NULL, &r->buf) != VK_SUCCESS)
        return 0;
    vkGetBufferMemoryRequirements(vk.dev, r->buf, &mr);
    ai.allocationSize = mr.size;
    if (readback) {
        type = mem_type_any(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
                            | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT, 0);
        if (type == UINT32_MAX) {
            type = mem_type_any(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
                                | VK_MEMORY_PROPERTY_HOST_CACHED_BIT, 0);
            coherent = 0;
        }
    }
    if (type == UINT32_MAX) {
        type = mem_type(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
                                           | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        coherent = 1;
    }
    ai.memoryTypeIndex = type;
    if (vkAllocateMemory(vk.dev, &ai, NULL, &r->mem) != VK_SUCCESS)
        r->mem = VK_NULL_HANDLE;
    if (!r->mem
            || vkBindBufferMemory(vk.dev, r->buf, r->mem, 0) != VK_SUCCESS
            /* An odd-sized image may end partway through a non-coherent
             * atom. Invalidate to the allocation boundary (VUID 01389). */
            || vkMapMemory(vk.dev, r->mem, 0, readback ? VK_WHOLE_SIZE : size, 0, &p) != VK_SUCCESS) {
        /* A failed readback or shot buffer is retried later: keep nothing. */
        vkDestroyBuffer(vk.dev, r->buf, NULL);
        if (r->mem)
            vkFreeMemory(vk.dev, r->mem, NULL);
        r->buf = VK_NULL_HANDLE;
        r->mem = VK_NULL_HANDLE;
        return 0;
    }
    r->map = p;
    r->size = size;
    r->at = 0;
    r->coherent = coherent;
    return 1;
}

static int ring_make(Ring *r, VkDeviceSize size, VkBufferUsageFlags usage)
{
    return ring_make_ex(r, size, usage, 0);
}

/* Nothing recorded or submitted may still name the buffer. */
static void ring_destroy(Ring *r)
{
    if (r->map) vkUnmapMemory(vk.dev, r->mem);
    if (r->buf) vkDestroyBuffer(vk.dev, r->buf, NULL);
    if (r->mem) vkFreeMemory(vk.dev, r->mem, NULL);
    *r = (Ring){0};
}

/* Make a finished GPU write visible to the CPU (a no-op on coherent memory). */
static VkResult ring_invalidate(const Ring *r)
{
    VkMappedMemoryRange range = { VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE };
    if (r->coherent)
        return VK_SUCCESS;
    range.memory = r->mem;
    range.size = VK_WHOLE_SIZE;
    return vkInvalidateMappedMemoryRanges(vk.dev, 1, &range);
}

#include "pc_texture_pages.inc"

static int image_make_layers_budget(uint32_t w, uint32_t h, uint32_t levels, uint32_t layers, int cube, VkFormat fmt, VkImageUsageFlags usage,
                             VkImageAspectFlags aspect, VkImage *img, VkDeviceMemory *mem,
                             VkImageView *view, VkDeviceSize available, VkDeviceSize *charge)
{
    VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    VkMemoryRequirements mr;
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    VkImage image=VK_NULL_HANDLE;VkDeviceMemory memory=VK_NULL_HANDLE;VkImageView image_view=VK_NULL_HANDLE;

    ii.flags = cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = fmt;
    ii.extent.width = w; ii.extent.height = h; ii.extent.depth = 1;
    ii.mipLevels = levels; ii.arrayLayers = layers;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = usage | (sn_enabled?VK_IMAGE_USAGE_TRANSFER_SRC_BIT:0);
    if (vkCreateImage(vk.dev, &ii, NULL, &image) != VK_SUCCESS)
        return 0;
    const int sampled=usage==(VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT)
        && !sn_enabled && !cube && !charge && pc_vk_match_stats(NULL);
    VkMemoryDedicatedRequirements dedicated={VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS};
    VkMemoryDedicatedAllocateInfo one={VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
    if (sampled) {
        VkImageMemoryRequirementsInfo2 query={VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2};
        VkMemoryRequirements2 result={VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2};
        query.image=image;
        result.pNext=&dedicated;
        vkGetImageMemoryRequirements2(vk.dev,&query,&result);
        mr=result.memoryRequirements;
    } else vkGetImageMemoryRequirements(vk.dev,image,&mr);
    if(mr.size>available)goto fail;
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = mem_type(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VkDeviceSize offset=0;
    if (sampled) {
        if (dedicated.requiresDedicatedAllocation || dedicated.prefersDedicatedAllocation) {
            one.image=image;
            ai.pNext=&one;
        } else memory=match_texture_slice(&mr,ai.memoryTypeIndex,&offset);
    }
    if (!memory && vkAllocateMemory(vk.dev,&ai,NULL,&memory)!=VK_SUCCESS) goto fail;
    if (vkBindImageMemory(vk.dev,image,memory,offset)!=VK_SUCCESS) goto fail;
    vi.image = image;
    vi.viewType = cube ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D;
    vi.format = fmt;
    vi.subresourceRange.aspectMask = aspect;
    vi.subresourceRange.levelCount = levels;
    vi.subresourceRange.layerCount = layers;
    if(vkCreateImageView(vk.dev,&vi,NULL,&image_view)!=VK_SUCCESS)goto fail;
    if(sn_enabled){
        VksSource source={.image=image,.format=fmt,.aspects=aspect,.usage=ii.usage,
          .flags=ii.flags,.samples=ii.samples,.width=w,.height=h,.mips=levels,
          .layers=layers,.device_generation=sn_device_generation};
        if(sn_live&&!sn_accessible())sn_versions.broken=1;
        else (void)vkr_add(&sn_versions,&source);
    }
    *img=image;*mem=memory;*view=image_view;if(charge)*charge=mr.size;return 1;
fail:
    if(image_view)vkDestroyImageView(vk.dev,image_view,NULL);
    if(image)sn_destroy_image(vk.dev,image,NULL);
    texture_memory_release(memory);
    return 0;
}

static int image_make_layers(uint32_t w,uint32_t h,uint32_t levels,uint32_t layers,int cube,VkFormat fmt,VkImageUsageFlags usage,
                             VkImageAspectFlags aspect,VkImage *img,VkDeviceMemory *mem,VkImageView *view)
{return image_make_layers_budget(w,h,levels,layers,cube,fmt,usage,aspect,img,mem,view,UINT64_MAX,NULL);}

static int image_make_levels(uint32_t w,uint32_t h,uint32_t levels,VkFormat fmt,VkImageUsageFlags usage,
                             VkImageAspectFlags aspect,VkImage *img,VkDeviceMemory *mem,VkImageView *view)
{return image_make_layers(w,h,levels,1,0,fmt,usage,aspect,img,mem,view);}

static int image_make(uint32_t w, uint32_t h, VkFormat fmt, VkImageUsageFlags usage,
                      VkImageAspectFlags aspect, VkImage *img, VkDeviceMemory *mem,
                      VkImageView *view)
{
    return image_make_levels(w, h, 1, fmt, usage, aspect, img, mem, view);
}

static void image_layout_layers(VkCommandBuffer cb, VkImage img, VkImageAspectFlags aspect,
                                VkImageLayout from, VkImageLayout to, uint32_t base, uint32_t count,
                                uint32_t layer,uint32_t layers)
{
    VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img;
    b.subresourceRange.aspectMask = aspect;
    b.subresourceRange.baseMipLevel = base;
    b.subresourceRange.levelCount = count;
    b.subresourceRange.baseArrayLayer = layer;
    b.subresourceRange.layerCount = layers;
    b.srcAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    if (cb == vk.cmd && held.active)
        put_image_barrier(&b);
    else
        vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                             0, 0, NULL, 0, NULL, 1, &b);
}

static void image_layout_levels(VkCommandBuffer cb,VkImage img,VkImageAspectFlags aspect,
                                VkImageLayout from,VkImageLayout to,uint32_t base,uint32_t count)
{image_layout_layers(cb,img,aspect,from,to,base,count,0,1);}

static void image_layout(VkCommandBuffer cb, VkImage img, VkImageAspectFlags aspect,
                         VkImageLayout from, VkImageLayout to)
{
    image_layout_levels(cb, img, aspect, from, to, 0, 1);
}

static void retire(VkImage img, VkDeviceMemory mem, VkImageView view)
{
    if (!img)
        return;
    if (vk.work->retired_n == vk.work->retired_cap) {
        int cap = vk.work->retired_cap ? vk.work->retired_cap * 2 : 1024;
        Retired *grown = realloc(vk.work->retired, (size_t)cap * sizeof *grown);
        /* Out of host memory the image leaks rather than being destroyed
         * while a command buffer may still name it. */
        if (!grown)
            return;
        vk.work->retired = grown;
        vk.work->retired_cap = cap;
    }
    Retired *r = &vk.work->retired[vk.work->retired_n++];
    r->img = img; r->mem = mem; r->view = view;
}

/* ── Frames ────────────────────────────────────────────────────────────── */

/* Never wait for a fence if its submission was rejected, or mark resources
 * retired if the GPU has not finished. A bad device must release the worker
 * so its supervisor can report the failure rather than freeze on an old image. */
#define MAXSPIN_FENCE_TIMEOUT_NS UINT64_C(30000000000)
static void cache_shutdown(void);
static void cut_line(int final);
static atomic_int cache_device_failed;
static int stop_submissions(int wait);
static void last_picture_recorded(VkImage image);
static void last_picture_submitted(void);
static int device_ok(VkResult result, const char *operation)
{
    if (result == VK_SUCCESS)
        return 1;
    if (!vk.device_failed) {
        vk.device_failed = 1;
        atomic_store(&cache_device_failed, 1);
        vk.ready = 0;
        vk.frame_open = 0;
        /* Device loss is terminal in this worker. Attempt a bounded drain
         * of accepted work before the host callback exits. Never reset or
         * destroy a slot on this path, or wait twice after a timeout. */
        LOG("[GPU] %s failed (%d). Stopping device before reusing frame resources.",
            operation, (int)result);
        stop_submissions(result != VK_TIMEOUT);
        if (s_have_host && s_host.device_error)
            s_host.device_error(operation, (int32_t)result, s_host.user);
    }
    return 0;
}

static void frame_finish(FrameSlot *slot);
static void frame_drain(void);

/* ── Measured presentations ────────────────────────────────────────────── */

/* One record per pc_vk_present, over every submission since the previous one.
 * Results are read after the normal fence wait and never cause a wait. The
 * event ring is the only part a consumer may touch, and only after the render
 * owner stopped. pc_vk_shutdown can retire the last submissions from another
 * thread, so the records are under gpu_lock. Own work: djultra64. */
enum { GPU_FRAMES = 8, GPU_EVENTS = 256, GPU_TIMES = 512 };
typedef struct {
    uint32_t passes, lost, width, height;   /* timed ones, and the size of the longest */
    uint64_t ns, worst_ns;
} GpuPasses;
typedef struct {
    PcVkFrameEvent event;
    uint64_t retired_ns;            /* when its last retirement was observed */
    uint32_t retired;               /* submissions that finished */
    int closed;                     /* its pc_vk_present returned */
    GpuWork work;                   /* complete once closed */
    GpuPasses passes;
} GpuFrame;
/* Presentations whose outcome is complete, since the last two-second lines.
 * One enters whole, with its own work, times and identity, or not yet. */
static struct {
    uint32_t presents, unsubmitted, unmeasured, measured, samples, queries_lost;
    uint64_t compile_ns, first_id, last_id, worst_id, worst_ns;
    uint64_t stage_ns[PC_VK_GPU_STAGES];
    GpuWork work;
    GpuPasses passes;
    uint32_t us[GPU_TIMES];         /* the first measured ones */
} gpu_sum;
static struct { uint64_t presents, queries_lost, flushes, evictions; } gpu_total;
/* Records, sums and the producing end of the event ring. Held briefly, never
 * across a wait or a print. Taken after submit_lock, never before it. */
static pthread_mutex_t gpu_lock = PTHREAD_MUTEX_INITIALIZER;
static GpuFrame gpu_frames[GPU_FRAMES];
static uint64_t gpu_frame;          /* being recorded, modulo GPU_FRAMES */
static uint64_t gpu_kept_frame;     /* the last one that was kept */
static uint64_t gpu_present_id;     /* pc_vk_identify_present, used once */
static uint64_t title_result_id;    /* render thread, for the synchronous callback */
static PcVkResult title_result;
static uint64_t gpu_source_id;      /* the same, or that of pc_vk_identify_between */
static uint32_t gpu_picture;        /* PcVkPicture */
static uint64_t gpu_build_us;       /* shader and pipeline creation since the previous present */
static PcVkFrameEvent gpu_events[GPU_EVENTS];
static atomic_uint gpu_event_head, gpu_event_tail;
static _Atomic uint64_t gpu_event_lost;

static uint64_t ticks_ns(int64_t ticks)
{
    static LARGE_INTEGER frequency;
    if (!frequency.QuadPart) QueryPerformanceFrequency(&frequency);
    if (frequency.QuadPart <= 0 || ticks < 0) return PC_VK_NS_UNKNOWN;
    const uint64_t hz = (uint64_t)frequency.QuadPart, n = (uint64_t)ticks;
    return n / hz * UINT64_C(1000000000) + n % hz * UINT64_C(1000000000) / hz;
}

static uint64_t clock_ns(void)
{
    LARGE_INTEGER now;
    return QueryPerformanceCounter(&now) ? ticks_ns(now.QuadPart) : PC_VK_NS_UNKNOWN;
}

/* An unknown part, or a sum that does not fit, makes the sum unknown. */
static void ns_add(uint64_t *sum, uint64_t ns)
{
    *sum = *sum >= PC_VK_NS_UNKNOWN - ns ? PC_VK_NS_UNKNOWN : *sum + ns;
}

static void gpu_event(const PcVkFrameEvent *event)
{
    const unsigned head = atomic_load_explicit(&gpu_event_head, memory_order_relaxed);
    if (head - atomic_load_explicit(&gpu_event_tail, memory_order_acquire) == GPU_EVENTS) {
        atomic_fetch_add_explicit(&gpu_event_lost, 1, memory_order_relaxed);
        return;
    }
    gpu_events[head % GPU_EVENTS] = *event;
    atomic_store_explicit(&gpu_event_head, head + 1, memory_order_release);
}

unsigned pc_vk_frame_events(PcVkFrameEvent *out, unsigned capacity, uint64_t *lost)
{
    unsigned n = 0, tail = atomic_load_explicit(&gpu_event_tail, memory_order_relaxed);
    const unsigned head = atomic_load_explicit(&gpu_event_head, memory_order_acquire);
    while (out && n < capacity && tail != head)
        out[n++] = gpu_events[tail++ % GPU_EVENTS];
    atomic_store_explicit(&gpu_event_tail, tail, memory_order_release);
    if (lost) *lost = atomic_load_explicit(&gpu_event_lost, memory_order_relaxed);
    return n;
}

void pc_vk_tag_draws(const struct PcFrameTag *tag)
{
    if (tag && tag->version == PC_FRAME_TAG_VERSION) draw_tag = *tag;
    else memset(&draw_tag, 0, sizeof draw_tag);
}

void pc_vk_identify_present(uint64_t present_id)
{
    gpu_present_id = gpu_source_id = present_id;
    gpu_picture = PC_VK_PICTURE_TITLE;
}

void pc_vk_identify_between(uint64_t source_id)
{
    gpu_present_id = 0;
    gpu_source_id = source_id;
    gpu_picture = PC_VK_PICTURE_BETWEEN;
}

static int draws_verified(void)
{
    return draw_tag.version == PC_FRAME_TAG_VERSION
        && (draw_tag.flags & (PC_TAG_VERIFIED_SCENE | PC_TAG_MIXED)) == PC_TAG_VERIFIED_SCENE;
}

/* A player's body or something it carries, in live play as well. */
static int draws_body(void)
{
    return draw_tag.version == PC_FRAME_TAG_VERSION && (draw_tag.valid & PC_TAG_HAS_ACTOR);
}

/* Whether a draw without an actor is known to be no player's. Only the images
 * of a match name their bodies, and those also name their phase. The same
 * bodies in Training and Online have no tag at all. Neither has a stretch of
 * commands whose tag was lost, and a mixed one may have lost its actor. */
static int names_bodies(void)
{
    return draw_tag.version == PC_FRAME_TAG_VERSION && (draw_tag.valid & PC_TAG_HAS_PHASE)
        && !(draw_tag.flags & PC_TAG_MIXED);
}

/* The reset comes first in the submission. Every stamp waits for the commands
 * before it, so with two slots the first one excludes the previous frame. */
static void gpu_recording_begin(void)
{
    FrameSlot *slot = vk.work;
    slot->stamped = slot->queries != VK_NULL_HANDLE;
    slot->spans = slot->spans_lost = 0;
    slot->span_open = -1;
    slot->passes = slot->passes_lost = 0;
    slot->pass_open = -1;
    slot->passes_timed = slot->stamped && vk.frame % GPU_PASS_EVERY == 0;
    if (!slot->stamped) return;
    vkCmdResetQueryPool(vk.cmd_up, slot->queries, 0,
                        slot->passes_timed ? GPU_QUERIES + 2 * GPU_PASSES : GPU_QUERIES);
    vkCmdWriteTimestamp(vk.cmd_up, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, slot->queries, STAMP_BEGIN);
}

static void gpu_span_end(void)
{
    FrameSlot *slot = vk.work;
    if (!vk.frame_open || slot->span_open < 0) return;
    put_timestamp(slot->queries, GPU_STAMPS + 2u * (unsigned)slot->span_open + 1u);
    slot->span_open = -1;
}

/* Spans never nest. The next one ends the previous one. */
static void gpu_span_begin(PcVkGpuStage stage)
{
    FrameSlot *slot = vk.work;
    if (!vk.frame_open || !slot->stamped) return;
    gpu_span_end();
    if (slot->spans == GPU_SPANS) {
        slot->spans_lost++;         /* counted with the draws */
        return;
    }
    slot->span_open = (int)slot->spans++;
    slot->span_stage[slot->span_open] = (uint8_t)stage;
    put_timestamp(slot->queries, GPU_STAMPS + 2u * (unsigned)slot->span_open);
}

/* Around the render passes that draw the title's picture. */
static void gpu_pass_begin(uint32_t width, uint32_t height)
{
    FrameSlot *slot = vk.work;
    if (!slot->passes_timed) return;
    if (slot->passes == GPU_PASSES) {
        slot->passes_lost++;
        return;
    }
    slot->pass_open = (int)slot->passes++;
    slot->pass_size[slot->pass_open][0] = (uint16_t)width;
    slot->pass_size[slot->pass_open][1] = (uint16_t)height;
    put_timestamp(slot->queries, GPU_QUERIES + 2u * (unsigned)slot->pass_open);
}

static void gpu_pass_end(void)
{
    FrameSlot *slot = vk.work;
    if (slot->pass_open < 0) return;
    put_timestamp(slot->queries, GPU_QUERIES + 2u * (unsigned)slot->pass_open + 1u);
    slot->pass_open = -1;
}

static void gpu_recording_end(void)
{
    gpu_span_end();
    if (!vk.work->stamped) return;
    if (!vk.work->parts)
        vkCmdWriteTimestamp(vk.cmd_up, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, vk.work->queries, STAMP_UPLOADED);
    vkCmdWriteTimestamp(draw_cmd(), VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, vk.work->queries, STAMP_END);
}

static void gpu_submitted(uint64_t before_ns)
{
    FrameSlot *slot = vk.work;
    PcVkFrameEvent *event = &gpu_frames[gpu_frame % GPU_FRAMES].event;
    pthread_mutex_lock(&gpu_lock);
    slot->presentation = gpu_frame;
    slot->submitted_ns = before_ns;
    slot->outstanding = 1;
    slot->submitted_serial = slot->serial;
    event->submissions++;
    event->recording = vk.frame;
    event->submission = slot->serial;
    event->slot = (uint32_t)(slot - vk.slots);
    pthread_mutex_unlock(&gpu_lock);
    gpu_work.submissions++;
    gpu_work.upload_bytes += slot->stage.at;
}

static int stamp_ns(uint64_t ticks, uint64_t *ns)
{
    const double value = (double)ticks * vk.stamp_ns;
    if (!(value >= 0.0 && value < 9e18)) return 0;
    *ns = (uint64_t)value;
    return 1;
}

/* The times of one finished submission, 0 if they cannot be trusted. The
 * counter can pass zero once, never a whole cycle: everything it timed lies
 * between the moment before the submission and the observed retirement, so a
 * longer interval than one cycle is ambiguous. Every stamp waits for the work
 * before it, so ticks out of order are not a measurement either. */
static int gpu_slot_times(const FrameSlot *slot, const uint64_t *at, uint64_t observed_ns,
                          uint64_t *total, uint64_t stage[PC_VK_GPU_STAGES])
{
    uint64_t ticks[PC_VK_GPU_STAGES] = {0}, spans = 0;
#define STAMP_TICKS(i) ((at[i] - at[STAMP_BEGIN]) & vk.stamp_mask)
    const uint64_t uploaded = STAMP_TICKS(STAMP_UPLOADED), end = STAMP_TICKS(STAMP_END);
    if (vk.stamp_mask != UINT64_MAX) {
        if (slot->submitted_ns == PC_VK_NS_UNKNOWN || observed_ns == PC_VK_NS_UNKNOWN
            || observed_ns < slot->submitted_ns
            || (double)(observed_ns - slot->submitted_ns) >= (double)vk.stamp_mask * vk.stamp_ns) return 0;
    }
    if (uploaded > end) return 0;
    uint64_t last = uploaded;
    for (unsigned i = 0; i < slot->spans; ++i) {
        const uint64_t from = STAMP_TICKS(GPU_STAMPS + 2u * i), to = STAMP_TICKS(GPU_STAMPS + 2u * i + 1u);
        if (from < last || to < from || to > end) return 0;
        ticks[slot->span_stage[i]] += to - from;
        spans += to - from;
        last = to;
    }
    /* Between its parts the GPU waited for the next one. */
    uint64_t gaps = 0;
    if (slot->parts) {
        uint64_t part[2 * (FRAME_PARTS - 1)];
        if (vkGetQueryPoolResults(vk.dev, slot->queries, GPU_PART_QUERIES, 2 * slot->parts, sizeof part, part,
                                  sizeof part[0], VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) return 0;
        for (unsigned i = 0; i < slot->parts; ++i) {
            const uint64_t from = (part[2 * i] - at[STAMP_BEGIN]) & vk.stamp_mask;
            const uint64_t to = (part[2 * i + 1] - at[STAMP_BEGIN]) & vk.stamp_mask;
            if (to < from || to > end) return 0;
            gaps += to - from;
        }
    }
#undef STAMP_TICKS
    if (spans + gaps > end - uploaded) return 0;
    ticks[PC_VK_GPU_UPLOAD] = uploaded;
    ticks[PC_VK_GPU_DRAW] = end - uploaded - spans - gaps;  /* none of them overlap */
    for (unsigned i = 0; i < PC_VK_GPU_STAGES; ++i)
        if (!stamp_ns(ticks[i], &stage[i])) return 0;
    return stamp_ns(end - gaps, total);
}

static void gpu_work_add(GpuWork *sum, const GpuWork *part)
{
    _Static_assert(offsetof(GpuWork, upload_bytes) % sizeof(uint32_t) == 0, "counters only");
    uint32_t *to = (uint32_t *)sum;
    const uint32_t *from = (const uint32_t *)part;
    for (size_t i = 0; i < offsetof(GpuWork, upload_bytes) / sizeof *to; ++i) to[i] += from[i];
    sum->upload_bytes += part->upload_bytes;
    if (part->peak_targets > sum->peak_targets) sum->peak_targets = part->peak_targets;
}

/* GPU time of recent presentations, 0 if the last one has none. Rises at once
 * and falls slowly: one of them can be no more than a copy. */
static _Atomic uint64_t gpu_recent_ns;

/* Add a finished presentation to the sums, once: closed, and with every
 * submission it made retired. */
static void gpu_settle(const GpuFrame *frame)
{
    const PcVkFrameEvent *event = &frame->event;
    if (event->submissions) {
        const uint64_t last = atomic_load_explicit(&gpu_recent_ns, memory_order_relaxed), now = event->gpu_ns;
        atomic_store_explicit(&gpu_recent_ns, now == PC_VK_NS_UNKNOWN ? 0 : now > last ? now : (last * 7u + now) / 8u,
                              memory_order_relaxed);
    }
    if (!gpu_sum.presents++) gpu_sum.first_id = event->present_id;
    gpu_sum.last_id = event->present_id;
    gpu_sum.compile_ns += event->compile_ns;
    gpu_work_add(&gpu_sum.work, &frame->work);
    gpu_total.presents++;
    for (unsigned i = 0; i < FLUSH_REASONS; ++i) gpu_total.flushes += frame->work.flushes[i];
    gpu_total.evictions += frame->work.evictions;
    if (!event->submissions) {
        gpu_sum.unsubmitted++;
        return;
    }
    gpu_sum.queries_lost += event->queries_lost;
    gpu_total.queries_lost += event->queries_lost;
    gpu_sum.passes.passes += frame->passes.passes;
    gpu_sum.passes.lost += frame->passes.lost;
    gpu_sum.passes.ns += frame->passes.ns;
    if (frame->passes.worst_ns > gpu_sum.passes.worst_ns) {
        gpu_sum.passes.worst_ns = frame->passes.worst_ns;
        gpu_sum.passes.width = frame->passes.width;
        gpu_sum.passes.height = frame->passes.height;
    }
    if (event->gpu_ns == PC_VK_NS_UNKNOWN) {
        gpu_sum.unmeasured++;
        return;
    }
    gpu_sum.measured++;
    for (unsigned i = 0; i < PC_VK_GPU_STAGES; ++i)
        gpu_sum.stage_ns[i] += event->gpu_stage_ns[i];
    if (event->gpu_ns >= gpu_sum.worst_ns) {
        gpu_sum.worst_ns = event->gpu_ns;
        gpu_sum.worst_id = event->present_id;
    }
    if (gpu_sum.samples == GPU_TIMES) return;
    const uint64_t us = event->gpu_ns / 1000u;
    gpu_sum.us[gpu_sum.samples++] = us > UINT32_MAX ? UINT32_MAX : (uint32_t)us;
}

static void gpu_event_retired(const GpuFrame *frame)
{
    PcVkFrameEvent event = frame->event;
    event.kind = PC_VK_EVENT_RETIRED;
    event.time_ns = frame->retired_ns;
    gpu_event(&event);
    gpu_settle(frame);
}

/* The passes of a recording whose own times are valid. `limit` is its length. */
static VkResult gpu_passes_read(const FrameSlot *slot, GpuPasses *out, uint64_t limit_ns)
{
    uint64_t at[2 * GPU_PASSES], ns;
    out->lost += slot->passes_lost;
    if (!slot->passes) return VK_SUCCESS;
    const VkResult read = vkGetQueryPoolResults(vk.dev, slot->queries, GPU_QUERIES, 2u * slot->passes,
                                                sizeof at, at, sizeof at[0], VK_QUERY_RESULT_64_BIT);
    for (unsigned i = 0; i < slot->passes; ++i) {
        if (read != VK_SUCCESS || !stamp_ns((at[2 * i + 1] - at[2 * i]) & vk.stamp_mask, &ns) || ns > limit_ns) {
            out->lost++;
            continue;
        }
        out->passes++;
        out->ns += ns;
        if (ns < out->worst_ns) continue;
        out->worst_ns = ns;
        out->width = slot->pass_size[i][0];
        out->height = slot->pass_size[i][1];
    }
    return read;
}

/* After the slot's fence. The results are already there or not at all. The
 * caller holds gpu_lock. */
static VkResult gpu_retire(FrameSlot *slot, uint64_t wait_ns)
{
    GpuFrame *frame = &gpu_frames[slot->presentation % GPU_FRAMES];
    PcVkFrameEvent *event = &frame->event;
    const unsigned count = GPU_STAMPS + 2u * slot->spans;
    const uint64_t observed_ns = clock_ns();
    uint64_t at[GPU_QUERIES], total, stage[PC_VK_GPU_STAGES];
    VkResult read = VK_NOT_READY;

    ns_add(&event->fence_ns, wait_ns);
    event->queries_lost += 2u * slot->spans_lost;
    if (slot->stamped)
        read = vkGetQueryPoolResults(vk.dev, slot->queries, 0, count, sizeof at, at,
                                     sizeof at[0], VK_QUERY_RESULT_64_BIT);
    if (read == VK_SUCCESS && gpu_slot_times(slot, at, observed_ns, &total, stage)) {
        ns_add(&event->gpu_ns, total);
        for (unsigned i = 0; i < PC_VK_GPU_STAGES; ++i) ns_add(&event->gpu_stage_ns[i], stage[i]);
        if (slot->passes_timed) read = gpu_passes_read(slot, &frame->passes, total);
    } else {
        frame->passes.lost += slot->passes + slot->passes_lost;
        event->queries_lost += count;       /* also when they were not requested */
        event->gpu_ns = PC_VK_NS_UNKNOWN;
        for (unsigned i = 0; i < PC_VK_GPU_STAGES; ++i)
            event->gpu_stage_ns[i] = PC_VK_NS_UNKNOWN;
    }
    frame->retired_ns = observed_ns;
    if (++frame->retired == event->submissions && frame->closed)
        gpu_event_retired(frame);
    return read;
}

static void gpu_retired(FrameSlot *slot, uint64_t wait_ns)
{
    pthread_mutex_lock(&gpu_lock);
    const int mine = slot->outstanding;
    slot->outstanding = 0;
    const VkResult read = mine ? gpu_retire(slot, wait_ns) : VK_SUCCESS;
    pthread_mutex_unlock(&gpu_lock);
    if (read == VK_ERROR_DEVICE_LOST) device_ok(read, "read GPU times");
}

/* What became of a presentation. With one slot its work has usually retired
 * already, but the queue always comes first in the ring. Under gpu_lock. */
static void gpu_present_told(GpuFrame *frame, int later)
{
    PcVkFrameEvent queued = frame->event;
    queued.kind = PC_VK_EVENT_QUEUED;
    queued.later = later != 0;
    if (!queued.time_ns) queued.time_ns = clock_ns();
    queued.fence_ns = queued.gpu_ns = PC_VK_NS_UNKNOWN;
    for (unsigned i = 0; i < PC_VK_GPU_STAGES; ++i)
        queued.gpu_stage_ns[i] = PC_VK_NS_UNKNOWN;
    gpu_event(&queued);
    frame->closed = 1;
    if (!queued.submissions) gpu_settle(frame);
    else if (frame->retired == queued.submissions) gpu_event_retired(frame);
}

static void gpu_present_kept(PcVkResult result, uint64_t time_ns)
{
    pthread_mutex_lock(&gpu_lock);
    GpuFrame *frame = &gpu_frames[gpu_kept_frame % GPU_FRAMES];
    frame->event.result = (int32_t)result;
    frame->event.time_ns = time_ns;
    gpu_present_told(frame, 1);
    pthread_mutex_unlock(&gpu_lock);
}

/* pc_vk_present returns. A picture that is kept has no outcome yet: that is told
 * by gpu_present_kept, before the next presentation is closed. */
static PcVkResult gpu_present_close(PcVkResult result)
{
    GpuFrame *frame = &gpu_frames[gpu_frame % GPU_FRAMES];

    if (rt_gpu_bytes > gpu_work.peak_targets) gpu_work.peak_targets = rt_gpu_bytes;
    pthread_mutex_lock(&gpu_lock);
    frame->event.present_id = gpu_present_id;
    frame->event.source_id = gpu_source_id;
    frame->event.picture = gpu_picture;
    frame->event.version = PC_VK_FRAME_EVENT_VERSION;
    frame->event.result = (int32_t)result;
    title_result_id = gpu_present_id;
    title_result = result;
    frame->event.compile_ns = gpu_build_us * 1000u;
    gpu_present_id = gpu_source_id = gpu_build_us = 0;
    gpu_picture = PC_VK_PICTURE_TITLE;
    frame->work = gpu_work;
    if (result == PC_VK_KEPT) gpu_kept_frame = gpu_frame;
    else gpu_present_told(frame, 0);
    memset(&gpu_frames[++gpu_frame % GPU_FRAMES], 0, sizeof *frame);
    pthread_mutex_unlock(&gpu_lock);
    memset(&gpu_work, 0, sizeof gpu_work);
    return result;
}

static int order_us(const void *a, const void *b)
{
    const uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return (x > y) - (x < y);
}

/* The two-second lines, over the presentations settled since the last ones.
 * Averages are per presentation, except the times of each GPU stage, which are
 * per measured presentation. Percentiles are nearest-rank, as in
 * pc_present_stats.h. */
static void gpu_work_lines(void)
{
    struct { uint64_t presents, queries_lost, flushes, evictions; } total;
    __typeof__(gpu_sum) sum;

    pthread_mutex_lock(&gpu_lock);
    sum = gpu_sum;
    memset(&gpu_sum, 0, sizeof gpu_sum);
    memcpy(&total, &gpu_total, sizeof total);
    pthread_mutex_unlock(&gpu_lock);
    if (!sum.presents) return;
    const GpuWork *w = &sum.work;
    const double n = sum.presents, m = sum.measured ? sum.measured * 1e6 : 1;

    qsort(sum.us, sum.samples, sizeof sum.us[0], order_us);
#define GPU_RANK(p) (sum.samples ? sum.us[(sum.samples * (p) - 1u) / 100u] / 1000.0 : 0.0)
    fprintf(stderr, "  [GPU-FRAME] time: presents=%u ids=%llu..%llu slots=%u samples=%u gpu_ms p50=%.2f p95=%.2f "
            "max=%.2f worst_id=%llu upload=%.2f draw=%.2f copy=%.2f compose=%.2f output=%.2f compile_ms=%.1f "
            "queries_lost=%u events_lost=%llu total_presents=%llu total_queries_lost=%llu "
            "measured=%u unmeasured=%u unsubmitted=%u passes_timed=%u passes_lost=%u pass_ms=%.3f "
            "pass_max=%.3f pass_max_size=%ux%u\n",
            sum.presents, (unsigned long long)sum.first_id, (unsigned long long)sum.last_id, vk.slot_count,
            sum.samples, GPU_RANK(50u), GPU_RANK(95u), (double)sum.worst_ns / 1e6, (unsigned long long)sum.worst_id,
            sum.stage_ns[PC_VK_GPU_UPLOAD] / m, sum.stage_ns[PC_VK_GPU_DRAW] / m,
            sum.stage_ns[PC_VK_GPU_STAGED_COPY] / m, sum.stage_ns[PC_VK_GPU_COMPOSE] / m,
            sum.stage_ns[PC_VK_GPU_OUTPUT] / m, sum.compile_ns / 1e6, sum.queries_lost,
            (unsigned long long)atomic_load_explicit(&gpu_event_lost, memory_order_relaxed),
            (unsigned long long)total.presents, (unsigned long long)total.queries_lost,
            sum.measured, sum.unmeasured, sum.unsubmitted, sum.passes.passes, sum.passes.lost,
            sum.passes.passes ? (double)sum.passes.ns / 1e6 / sum.passes.passes : 0.0,
            (double)sum.passes.worst_ns / 1e6, sum.passes.width, sum.passes.height);
#undef GPU_RANK
    fprintf(stderr, "  [GPU-FRAME] work: submits=%.2f draws=%.1f verified=%.1f passes=%.1f barriers=%.1f clears=%.1f "
            "pipelines=%.1f binds=%.1f sets=%.1f set_hits=%.1f state_skips=%.1f constant_hits=%.1f upload_kib=%.1f "
            "copies stage=%u feedback=%u migrate=%u pack=%u read=%u "
            "flushes other=%u ring=%u reserve=%u evict=%u read=%u "
            "drains slot=%u capture=%u snapshot=%u overlay=%u window=%u nosignal=%u resize=%u "
            "evictions=%u reduce_failed=%u peak_mib=%llu/%llu total_flushes=%llu total_evictions=%llu\n",
            w->submissions / n, w->draws / n, w->verified / n, w->passes / n, w->barriers / n, w->clears / n,
            w->pipeline_binds / n, w->set_binds / n, w->set_writes / n, w->set_hits / n,
            w->state_skips / n, w->constant_hits / n, (double)w->upload_bytes / 1024.0 / n,
            w->copies[COPY_STAGE], w->copies[COPY_FEEDBACK], w->copies[COPY_MIGRATE],
            w->copies[COPY_PACK], w->copies[COPY_READ],
            w->flushes[FLUSH_OTHER], w->flushes[FLUSH_RING], w->flushes[FLUSH_RESERVE],
            w->flushes[FLUSH_EVICT], w->flushes[FLUSH_READ],
            w->drains[DRAIN_ONE_SLOT], w->drains[DRAIN_CAPTURE], w->drains[DRAIN_SNAPSHOT],
            w->drains[DRAIN_OVERLAY], w->drains[DRAIN_WINDOW], w->drains[DRAIN_NO_SIGNAL],
            w->drains[DRAIN_RESIZE], w->evictions, w->reduce_failures,
            (unsigned long long)(w->peak_targets >> 20), (unsigned long long)(rt_budget >> 20),
            (unsigned long long)total.flushes, (unsigned long long)total.evictions);
}

static void textures_finish(void);
static int frame_parts;                 /* pc_vk_between_parts */
static int frame_part(uint64_t latest, uint64_t display);

static void frame_begin(void)
{
    VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };

    if (vk.frame_open || vk.device_failed || !vk.work)
        return;
    if (held.active) draws_release();   /* a recording that was given up */
    textures_finish();
    if (vk.device_failed) return;
    /* Rotate only after a deferred window submission. A synchronous
     * flush can restart the same slot, including inside ring_take(). */
    if (vk.work->serial) {
        if (vk.slot_count == 2)
            vk.work = vk.work == vk.slots ? &vk.slots[1] : &vk.slots[0];
        frame_finish(vk.work);
        if (vk.device_failed) return;
    }
    vk.cmd = vk.work->cmd;
    vk.cmd_up = vk.work->cmd_up;
    if (!device_ok(vkResetCommandPool(vk.dev, vk.work->pool, 0), "reset command pool") ||
        !device_ok(vkResetDescriptorPool(vk.dev, vk.work->dpool, 0), "reset descriptor pool"))
        return;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (!device_ok(vkBeginCommandBuffer(vk.cmd, &bi), "begin draw commands") ||
        !device_ok(vkBeginCommandBuffer(vk.cmd_up, &bi), "begin upload commands"))
        return;
    if (vk.slot_count == 2) {
        /* Submission order alone is not an execution or memory dependency.
         * Order all prior uses of shared attachments, video and textures
         * before this submission's first upload, including WAR and WAW. */
        VkMemoryBarrier barrier = { VK_STRUCTURE_TYPE_MEMORY_BARRIER };
        barrier.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        vkCmdPipelineBarrier(vk.cmd_up, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
            VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &barrier, 0, NULL, 0, NULL);
    }
    vk.work->parts = 0;
    vk.work->part_draws = gpu_work.draws;
    gpu_recording_begin();
    vk.work->capture = 0;
    vk.work->vtx.at = vk.work->idx.at = vk.work->ubo.at = vk.work->stage.at = 0;
    vk.sets_used = 0;
    vk.frame_open = 1;
    vk.in_pass = 0;
    vk.bound_pipe = VK_NULL_HANDLE;
    vk.bound_set = VK_NULL_HANDLE;
    vk.consts_frame_valid = 0;
    vk.frame++;
    kept_recording();
}

/* Dynamic state recorded in the current pass by bind_draw, the only place
 * that sets it there. Every pass starts with nothing known. */
static struct {
    int bias_known, blend_known, stencil_known;
    float bias[2], blend[4];
    uint32_t stencil[3];
} pass_state;

static void pass_begin(void)
{
    VkRect2D area = { { 0, 0 }, { 0, 0 } };
    VkViewport vp;

    frame_begin();
    if (!vk.frame_open || vk.in_pass)
        return;
    if (frame_parts) (void)frame_part(0, 0);
    if (vk.device_failed) return;
    area.extent.width = rt_active ? rt_active->raster_width : vk.tw;
    area.extent.height = rt_active ? rt_active->raster_height : vk.th;
    gpu_pass_begin(area.extent.width, area.extent.height);
    put_pass(rt_active ? rt_active->pass : vk.pass, rt_active ? rt_active->fb : vk.fb, area,
             rt_active ? rt_active->tex.view : vk.color_view,
             rt_active ? (rt_active->depth ? rt_active->depth->view : VK_NULL_HANDLE) : vk.depth_view);
    /* The shaders produce Direct3D clip space, y up. A viewport with a
     * negative height turns that the right way for Vulkan. */
    vp.x = 0.0f; vp.y = (float)area.extent.height;
    vp.width = (float)area.extent.width; vp.height = -(float)area.extent.height;
    vp.minDepth = 0.0f; vp.maxDepth = 1.0f;
    put_viewport(&vp);
    vk.in_pass = 1;
    memset(&pass_state, 0, sizeof pass_state);
    vk.bound_pipe = VK_NULL_HANDLE;
    vk.bound_set = VK_NULL_HANDLE;
    vk.scissor_dirty = 1;
}

static void sn_targets(unsigned flags){
 /* Every draw and clear: which surface copies are now behind. */
 if(!rt_active && (flags&1u)){rt_display_resolved=0;last_picture_recorded(vk.color);}
 if(rt_active){
  uint64_t now=++rt_serial;
  if(flags&1u)rt_active->life.written=now;
  if((flags&2u)&&rt_active->depth)rt_active->depth->life.written=now;
 }
 if(!sn_enabled)return;
 if(flags&1u)sn_touch(rt_active?(rt_active->depth_only?VK_NULL_HANDLE:rt_active->tex.img):vk.color);
 if(flags&2u)sn_touch(rt_active?(rt_active->depth?rt_active->depth->img:VK_NULL_HANDLE):vk.depth);
 if(rjp_enabled()){
  if(!rt_active)rjp_coverage_unknown();
  else for(unsigned role=0;role<2;role++)if(flags&(1u<<role)){
   RtColor*c=rt_active;uint32_t address=role?c->desc.zeta:(c->depth_only?0:c->desc.color);
   uint32_t pitch=role?c->desc.zeta_pitch:c->desc.color_pitch;
   uint64_t bytes=(uint64_t)pitch*c->desc.height;
   if(address){uint32_t base,size;uint64_t epoch=0;
    if(!bytes||bytes>UINT32_MAX)rjp_coverage_unknown();
    else {(void)xbox_ContiguousEpoch(address,(uint32_t)bytes,&base,&size,&epoch);rjp_gpu_written(address,(uint32_t)bytes,epoch);}
   }
  }
 }
 if((flags&1u)&&rjp_enabled()&&sn_accessible()&&rt_active&&!rt_active->depth_only&&
    rt_active->desc.format==PC_TARGET_RGBA8 && rt_active->desc.columns==1){
  RtColor*c=rt_active;uint32_t base,size;uint64_t epoch;
  VksSource*source=vkr_image(&sn_versions,c->tex.img);
  uint64_t span=(uint64_t)c->desc.color_pitch*c->desc.height;
  if(source&&span<=UINT32_MAX&&xbox_ContiguousEpoch(c->desc.color,(uint32_t)span,&base,&size,&epoch))
   rjp_write_native_rgba(c->desc.color,epoch,source->storage_identity,source->content_version,c->desc.width,c->desc.height,c->desc.color_pitch);
 }

}

static void pass_end(void)
{
    if (vk.in_pass) {
        put_pass_end();
        gpu_pass_end();
        vk.in_pass = 0;
    }
}

/* Hand the frame's commands to the GPU. Uploads first:
 * they were recorded apart so they need not interrupt the render pass. */
#include "driver_present_timing.inc"
static uint64_t g_fence_wait_ticks, g_acquire_ticks, g_present_ticks;   /* time spent waiting for the GPU, for the 2 s line */
static PcPresentStats g_queue_stats;
static uint64_t frame_fence_ticks;

uint64_t pc_vk_frame_timing(uint32_t *shaders, uint32_t *pipelines)
{
    static uint32_t last_shaders, last_pipelines;
    static LARGE_INTEGER frequency;
    static const char *last_mode;
    static VkExtent2D last_extent;
    if (!frequency.QuadPart) QueryPerformanceFrequency(&frequency);
    const int available = vk.swap && !vk.surface_lost && !vk.must_replace_swap;
    const char *mode = !available ? (vk.window_requested ? "unavailable" : "offscreen") :
        vk.present_mode == VK_PRESENT_MODE_MAILBOX_KHR ? "MAILBOX" :
        vk.present_mode == VK_PRESENT_MODE_IMMEDIATE_KHR ? "IMMEDIATE" : "FIFO";
    const VkExtent2D extent = available ? vk.swap_ext : (VkExtent2D){vk.tw, vk.th};
    if (!last_mode || strcmp(mode, last_mode) || extent.width != last_extent.width ||
        extent.height != last_extent.height) {
        fprintf(stderr, "[FRAME-SUMMARY] gpu=%s res=%ux%u present_mode=%s\n",
                vk.gpu_name, extent.width, extent.height, mode);
        last_mode = mode;
        last_extent = extent;
    }
    *shaders = vk.spv_misses - last_shaders;
    *pipelines = vk.pipes_made - last_pipelines;
    last_shaders = vk.spv_misses;
    last_pipelines = vk.pipes_made;
    uint64_t ticks = frame_fence_ticks;
    frame_fence_ticks = 0;
    return frequency.QuadPart ? (uint64_t)(ticks * (1e9 / frequency.QuadPart)) : 0;
}

/* Commit serials only after a successful queue submission. Reap strictly
 * oldest first, including when a readback drains both outstanding slots. */
static uint64_t g_submits_issued, g_submits_done;
uint64_t pc_vk_completed_submissions(void) { return g_submits_done; }

static void pipeline_drop(VkPipeline pipe)
{
    vkDestroyPipeline(vk.dev,pipe,NULL);
}
/* The host exits via _exit and can stop while the executor is drawing
 * or waiting for a guest flip. Publish only submitted fence handles here.
 * The host must never record, reset or retire executor-owned resources. */
static pthread_mutex_t submit_lock = PTHREAD_MUTEX_INITIALIZER;
static VkDevice submit_device;
static VkFence submit_fences[FRAME_SLOTS + 1];  /* the last one is d3d8_vk_between.inc's */
static int submit_closed;
static int submit_unfenced;             /* part of a recording is on the GPU, and its end is not */
static atomic_int host_stopping;

int pc_vk_stopping(void)
{
    return atomic_load(&host_stopping);
}

/* An executor blocked inside a driver call can still own the mutex.
 * Charge acquisition and the subsequent wait to the same deadline. */
/* Returns 1 if every accepted submission is known to have finished. */
static int stop_submissions(int wait)
{
    static int finished;            /* submit_lock */
    const ULONGLONG deadline = GetTickCount64() + 1500;
    if (!shutdown_lock_until(&submit_lock, deadline)) {
        atomic_store(&cache_device_failed, 1);
        LOG("timed out waiting for submission lock at shutdown");
        return 0;
    }
    if (!submit_closed) {
        submit_closed = 1;
        VkFence fences[FRAME_SLOTS + 1];
        unsigned count = 0;
        for (unsigned i = 0; i <= FRAME_SLOTS; ++i)
            if (submit_fences[i]) fences[count++] = submit_fences[i];
        finished = !count;
        if (wait && count) {
            const ULONGLONG now = GetTickCount64();
            const uint64_t ns = now < deadline ? (deadline - now) * UINT64_C(1000000) : 0;
            VkResult r = vkWaitForFences(submit_device, count, fences, VK_TRUE, ns);
            if (r != VK_SUCCESS) {
                atomic_store(&cache_device_failed, 1);
                LOG("shutdown fence wait failed (%d)", (int)r);
            }
            finished = r == VK_SUCCESS;
        }
        if (submit_unfenced) finished = 0;
    }
    const int result = finished;
    pthread_mutex_unlock(&submit_lock);
    return result;
}

/* Copies and filters that submit to the queue outside the inventory above. A
 * client enters before its first submission and leaves once all of them have
 * finished. One that times out, or whose work cannot be followed, never leaves.
 * Not part of a presentation. */
static unsigned queue_clients;      /* submit_lock */
static int queue_client_enter(void)
{
    pthread_mutex_lock(&submit_lock);
    const int open = !submit_closed && !pc_vk_stopping();
    if (open) queue_clients++;
    pthread_mutex_unlock(&submit_lock);
    return open;
}

static void queue_client_leave(void)
{
    pthread_mutex_lock(&submit_lock);
    queue_clients--;
    pthread_mutex_unlock(&submit_lock);
}

/* After stop_submissions: 1 if the clients that were inside have left too. */
static int queue_clients_gone(unsigned ms)
{
    const ULONGLONG deadline = GetTickCount64() + ms;
    for (;;) {
        if (!shutdown_lock_until(&submit_lock, deadline)) return 0;
        const int gone = submit_closed && !queue_clients;
        pthread_mutex_unlock(&submit_lock);
        if (gone) return 1;
        if (GetTickCount64() >= deadline) return 0;
        Sleep(1);
    }
}

/* The executor stops between a submission and its next fence wait, so the last
 * presentations have no retirement yet. Record it here when their fences are
 * proven; otherwise say how many stay open and report nothing for them. */
static void gpu_shutdown(int finished)
{
    unsigned open = 0;
    if (!shutdown_lock_until(&gpu_lock, GetTickCount64() + 200)) {
        LOG("[GPU-FRAME] the last presentations could not be examined at shutdown");
        return;
    }
    /* Oldest first, as the ring expects. */
    for (;;) {
        FrameSlot *next = NULL;
        for (unsigned i = 0; i < FRAME_SLOTS; ++i)
            if (vk.slots[i].outstanding && (!next || vk.slots[i].submitted_serial < next->submitted_serial))
                next = &vk.slots[i];
        if (!next) break;
        next->outstanding = 0;
        if (finished) gpu_retire(next, PC_VK_NS_UNKNOWN);
        else open++;
    }
    pthread_mutex_unlock(&gpu_lock);
    if (open) LOG("[GPU-FRAME] %u submissions without a proven end at shutdown", open);
    gpu_work_lines();
}

static void selector_stop(void);
void pc_vk_shutdown(void)
{
    atomic_store(&host_stopping, 1);
    gpu_shutdown(stop_submissions(1));
    selector_stop();
    if (page_images) LOG("[PC-TEXTURES] pooled=%u allocations=%u",page_images,page_allocations);
    cut_line(1);
    cache_shutdown();
}

/* What is recorded so far goes to the GPU, and the recording goes on in other
 * command buffers. It stays one recording: its sets, buffers and fence are the
 * same, and so is what is kept for a second picture. Only outside a render
 * pass. With a deadline the recording is already staged, and only an existing
 * pair of command buffers and an immediately available queue will do. */
static int frame_part(uint64_t latest, uint64_t display)
{
    FrameSlot *slot = vk.work;
    if (slot->parts == FRAME_PARTS - 1 || held.active || slot->span_open >= 0 ||
        gpu_work.draws - slot->part_draws < PART_DRAWS) return 0;
    VkCommandBuffer *next = slot->part[slot->parts];
    if (!next[0]) {
        if (latest) return 0;
        const VkCommandBufferAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
            .commandPool = slot->pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 2 };
        if (vkAllocateCommandBuffers(vk.dev, &ai, next) != VK_SUCCESS) {
            next[0] = next[1] = VK_NULL_HANDLE;
            frame_parts = 0;
            return 0;
        }
    }
    textures_finish();
    if (vk.device_failed) return 0;
    /* A refusal must leave both buffers open for the ordinary submit.
     * After writing the final timestamps the split has to run to completion. */
    if (latest) {
        if (pthread_mutex_trylock(&submit_lock)) return 0;
        if (submit_closed || pc_vk_stopping() || display != pc_vk_display_generation() || clock_ns() >= latest) {
            pthread_mutex_unlock(&submit_lock);
            return 0;
        }
    }
    const uint32_t query = GPU_PART_QUERIES + 2u * slot->parts;
    if (slot->stamped) {
        if (!slot->parts) {
            vkCmdResetQueryPool(vk.cmd, slot->queries, GPU_PART_QUERIES, GPU_ALL_QUERIES - GPU_PART_QUERIES);
            vkCmdWriteTimestamp(vk.cmd_up, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, slot->queries, STAMP_UPLOADED);
        }
        vkCmdWriteTimestamp(vk.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, slot->queries, query);
    }
    const VkResult uploaded = vkEndCommandBuffer(vk.cmd_up);
    const VkResult drawn = uploaded == VK_SUCCESS ? vkEndCommandBuffer(vk.cmd) : uploaded;
    if (drawn != VK_SUCCESS) {
        if (latest) pthread_mutex_unlock(&submit_lock);
        device_ok(drawn, uploaded != VK_SUCCESS ? "end uploads of a part" : "end a part");
        return 0;
    }
    const VkCommandBuffer done[2] = { vk.cmd_up, vk.cmd };
    const VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 2, .pCommandBuffers = done };
    if (!latest) pthread_mutex_lock(&submit_lock);
    if (submit_closed || pc_vk_stopping()) {
        pthread_mutex_unlock(&submit_lock);
        vk.ready = vk.frame_open = 0;
        vk.device_failed = 1;
        return 0;
    }
    const VkResult result = vkQueueSubmit(vk.queue, 1, &si, VK_NULL_HANDLE);
    if (result == VK_SUCCESS) {
        submit_unfenced = 1;
        last_picture_submitted();       /* a staged copy can overwrite the old canvas now */
    }
    pthread_mutex_unlock(&submit_lock);
    gpu_work.submissions += result == VK_SUCCESS;
    const VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                          .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    if (!device_ok(result, "submit a part") || !device_ok(vkBeginCommandBuffer(next[0], &bi), "begin a part") ||
        !device_ok(vkBeginCommandBuffer(next[1], &bi), "begin uploads of a part")) return 0;
    vk.cmd = next[0];
    vk.cmd_up = next[1];
    /* Its uploads come after draws now. */
    const VkMemoryBarrier barrier = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
                                      .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT };
    vkCmdPipelineBarrier(vk.cmd_up, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &barrier,
                         0, NULL, 0, NULL);
    if (slot->stamped)
        vkCmdWriteTimestamp(vk.cmd_up, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, slot->queries, query + 1u);
    ++slot->parts;
    slot->part_draws = gpu_work.draws;
    return 1;
}

/* The semaphores of one image of the window, or of two; none is VK_NULL_HANDLE. */
static void frame_enqueue_two(const VkSemaphore wait[2], const VkSemaphore signal[2])
{
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    VkCommandBuffer cbs[2];
    static const VkPipelineStageFlags stage[2] = { VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT };

    if (!vk.frame_open)
        return;
    pass_end();
    gpu_recording_end();
    draw_cmd();
    textures_finish();
    if (vk.device_failed) return;
    if (!DPT_VKC(DPT_COMMAND, vkEndCommandBuffer(vk.cmd_up)) ||
        !DPT_VKC(DPT_COMMAND, vkEndCommandBuffer(vk.cmd)))
        return;
    cbs[0] = vk.cmd_up;
    cbs[1] = vk.cmd;
    si.commandBufferCount = 2;
    si.pCommandBuffers = cbs;
    if (wait[0]) {
        si.waitSemaphoreCount = wait[1] ? 2 : 1;
        si.pWaitSemaphores = wait;
        si.pWaitDstStageMask = stage;
    }
    if (signal[0]) {
        si.signalSemaphoreCount = signal[1] ? 2 : 1;
        si.pSignalSemaphores = signal;
    }
    pthread_mutex_lock(&submit_lock);
    if (submit_closed || pc_vk_stopping()) {
        pthread_mutex_unlock(&submit_lock);
        vk.ready = vk.frame_open = 0;
        vk.device_failed = 1;
        return;
    }
    VkResult result = vkResetFences(vk.dev, 1, &vk.work->fence);
    dpt_result(DPT_COMMAND, (int32_t)result);
    const int reset = result == VK_SUCCESS;
    if (reset) {
        const uint64_t before_ns = clock_ns();
        result = vkQueueSubmit(vk.queue, 1, &si, vk.work->fence);
        dpt_result(DPT_SUBMIT, (int32_t)result);
        if (result == VK_SUCCESS) {
            submit_device = vk.dev;
            submit_fences[vk.work - vk.slots] = vk.work->fence;
            submit_unfenced = 0;        /* a fence covers all that was submitted before it */
            vk.work->serial = ++g_submits_issued;
            pc_pipeline_submitted(&vk.pipelines);
            gpu_submitted(before_ns);
            last_picture_submitted();
            vk.frame_open = 0;
        }
    }
    pthread_mutex_unlock(&submit_lock);
    device_ok(result, reset ? "vkQueueSubmit" : "vkResetFences");
}

static void frame_enqueue(VkSemaphore wait, VkSemaphore signal)
{
    frame_enqueue_two((const VkSemaphore[2]){ wait, VK_NULL_HANDLE }, (const VkSemaphore[2]){ signal, VK_NULL_HANDLE });
}

/* The slot whose draws a second picture in flight still uses, or NULL. */
static const FrameSlot *between_slot;
static uint64_t between_blit;           /* the submission that showed the last one */
static uint64_t pair_blit;              /* the same if the title's own picture was in it */
static int between_settle(int wait);
static int between_shown_wait(const FrameSlot *slot);

static void frame_finish(FrameSlot *slot)
{
    uint64_t wait_ns = PC_VK_NS_UNKNOWN;
    if (!slot->serial || vk.device_failed) return;
    if (between_slot == slot && !between_settle(1)) return;
    if (between_blit == slot->serial && !between_shown_wait(slot)) return;
    {
        LARGE_INTEGER a, b;
        int dpt_a_ok=QueryPerformanceCounter(&a);
        if (!DPT_VKC(DPT_FENCE, vkWaitForFences(vk.dev, 1, &slot->fence, VK_TRUE,
                                               MAXSPIN_FENCE_TIMEOUT_NS))) return;
        int dpt_b_ok=QueryPerformanceCounter(&b);
        dpt_ticks(DPT_FENCE,dpt_a_ok&&dpt_b_ok,dpt_a_ok?a.QuadPart:0,dpt_b_ok?b.QuadPart:0);
        if (dpt_a_ok && dpt_b_ok) {
            g_fence_wait_ticks += (uint64_t)(b.QuadPart - a.QuadPart);
            frame_fence_ticks += (uint64_t)(b.QuadPart - a.QuadPart);
            wait_ns = ticks_ns(b.QuadPart - a.QuadPart);
        }
    }
    pthread_mutex_lock(&submit_lock);
    submit_fences[slot - vk.slots] = VK_NULL_HANDLE;
    pthread_mutex_unlock(&submit_lock);
    g_submits_done = slot->serial;
    if (between_blit == slot->serial) between_blit = 0;
    slot->serial = 0;
    gpu_retired(slot, wait_ns);
    pc_pipeline_retire(&vk.pipelines,PC_PIPE_RESIDENT,pipeline_drop);
    for (int i = 0; i < slot->retired_n; ++i) {
        vkDestroyImageView(vk.dev, slot->retired[i].view, NULL);
        sn_destroy_image(vk.dev, slot->retired[i].img, NULL);
        texture_memory_release(slot->retired[i].mem);
    }
    slot->retired_n = 0;
}

static void frame_drain(void)
{
    /* work is the latest submitted or currently recording slot. Resize
     * can occur while recording and must leave that command buffer open. */
    for (unsigned i = 0; i < vk.slot_count; ++i)
        if (&vk.slots[i] != vk.work) frame_finish(&vk.slots[i]);
    if (vk.work) frame_finish(vk.work);
}

/* The same, with its reason when there is something to wait for. */
static void frame_drain_for(unsigned reason)
{
    for (unsigned i = 0; i < vk.slot_count; ++i)
        if (vk.slots[i].serial) {
            gpu_work.drains[reason]++;
            break;
        }
    frame_drain();
}

static void frame_submit_wait(VkSemaphore wait)
{
    frame_enqueue(wait,VK_NULL_HANDLE);
    frame_drain();
}

/* A timeout closes recording but does not retire the submitted work. Only
 * this positive result lets a caller release or reuse its resources. */
static int frame_flush(unsigned reason)
{
    if (vk.device_failed) return 0;
    if (vk.frame_open) gpu_work.flushes[reason]++;
    frame_submit_wait(VK_NULL_HANDLE);
    return !vk.device_failed && g_submits_done == g_submits_issued;
}

static int frame_submit(void) { return frame_flush(FLUSH_OTHER); }

int pc_vk_guest_complete(void)
{
    if (vk.slot_count != FRAME_SLOTS) return 1;
    /* The executor has copied guest inputs into private storage before
     * publishing progress. No queued command reads the guest's buffers.
     * Pixel consumers synchronize their own copies through frame_submit. */
    return !vk.device_failed;
}

static int rt_transfer_begin(void)
{
    frame_begin();
    if (!vk.frame_open) return 0;
    pass_end();
    return 1;
}

/* Cache catalog membership only. Allocation reuse, format, snapshots and
 * readback still consult the live target on every use. Own work: djultra64. */
#define RT_COLOR_LOOKUP_SLOTS 512u
typedef struct {
    uint32_t addr;
    int valid;
    RtColor *color;
} RtColorLookup;
static RtColorLookup rt_color_lookup[RT_COLOR_LOOKUP_SLOTS];

static RtColorLookup *rt_color_slot(uint32_t addr)
{
    return &rt_color_lookup[((addr >> 6) ^ (addr >> 15) ^ addr) &
                            (RT_COLOR_LOOKUP_SLOTS - 1)];
}

static RtColor *rt_find(uint32_t addr)
{
    RtColorLookup *slot = rt_color_slot(addr);
    if (slot->valid && slot->addr == addr) return slot->color;
    RtColor *color = NULL;
    for (unsigned i = 0; i < rt_color_n; i++) {
        if (rt_colors[i]->current && rt_colors[i]->desc.color == addr) {
            color = rt_colors[i];
            break;
        }
    }
    *slot = (RtColorLookup){addr, 1, color};
    return color;
}

static void rt_color_make_current(RtColor *color)
{
    uint32_t addr = color->desc.color;
    RtColor *previous = rt_find(addr);
    if (previous) previous->current = 0;
    color->current = 1;
    *rt_color_slot(addr) = (RtColorLookup){addr, 1, color};
}

static void rt_color_forget(RtColor *color)
{
    RtColorLookup *slot = rt_color_slot(color->desc.color);
    if (slot->color == color) *slot = (RtColorLookup){0};
}

/* End writes before sampling, and end reads before attachment writes. All
 * targets use the same graphics queue and command buffer as ordinary draws. */
static void rt_layout(RtColor *c,VkImageLayout to)
{
    if(c->layout==to) return;
    if (!rt_transfer_begin()) return;
    image_layout(vk.cmd,c->tex.img,VK_IMAGE_ASPECT_COLOR_BIT,c->layout,to);
    c->layout=to;
    vk.bound_set=VK_NULL_HANDLE;
}

static void rt_depth_layout(RtDepth *z, VkImageLayout to)
{
    if (z->layout == to) return;
    if (!rt_transfer_begin()) return;
    image_layout(vk.cmd,z->img,VK_IMAGE_ASPECT_DEPTH_BIT|VK_IMAGE_ASPECT_STENCIL_BIT,z->layout,to);
    z->layout=to;
    vk.bound_set=VK_NULL_HANDLE;
}

/* A shared zeta image can stay in attachment layout across different render
 * passes. That still needs an execution AND memory dependency: a layout
 * transition on the unrelated color image does not synchronize its writes. */
static int rt_attachment_barrier(void)
{
    VkMemoryBarrier b={VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    if (!rt_transfer_begin()) return 0;
    b.srcAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    b.dstAccessMask=VK_ACCESS_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
                  |VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    put_barrier(VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT,VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT,&b);
    return 1;
}

/* ── Target lifetime, budget and reclaim. Own work: djultra64. ─────────── */

static int rt_epoch(uint32_t address,uint64_t *epoch)
{
    uint32_t base,size;
    return address && xbox_ContiguousEpoch(address,1,&base,&size,epoch);
}

/* 1 when the kernel tracked the allocation and has since freed or reused it:
 * first in line to be reclaimed. */
static int rt_dead(uint32_t address,const RtLife *life)
{
    uint64_t now=0;
    return life->tracked && (!rt_epoch(address,&now) || now!=life->epoch);
}

/* 1 when the memory belongs to a later allocation, so the target no longer
 * stands for it. Freed alone does not count: until it is reused, the console
 * still reads there what was drawn. */
static int rt_reused(uint32_t address,const RtLife *life)
{
    uint64_t now=0;
    return life->tracked && rt_epoch(address,&now) && now!=life->epoch;
}

static int rt_color_dead(const RtColor *c)
{
    return c->desc.color ? rt_dead(c->desc.color,&c->life)
                         : c->depth && rt_dead(c->depth->addr,&c->depth->life);
}

static int rt_color_reused(const RtColor *c)
{
    return c->desc.color ? rt_reused(c->desc.color,&c->life)
                         : c->depth && rt_reused(c->depth->addr,&c->depth->life);
}

/* 1 when a depth buffer of the address's current allocation exists. */
static int rt_depth_current(uint32_t address)
{
    for(unsigned i=0;i<rt_depth_n;i++)
        if(rt_depths[i]->addr==address && !rt_reused(address,&rt_depths[i]->life)) return 1;
    return 0;
}

static void rt_note_use(RtLife *life)
{
    life->used=++rt_serial;
    life->used_frame=rt_presents;
}

/* A free alone may precede the last display of a completed frame. Keep
 * the identity until the address actually belongs to a different owner. */
static int rt_claim(RtLife *life,uint32_t addr)
{
    uint64_t epoch;
    rt_note_use(life);
    if(!rt_epoch(addr,&epoch)) return 0;
    int replaced=life->tracked && life->epoch!=epoch;
    life->tracked=1;
    life->epoch=epoch;
    if(replaced) life->written=0;
    return replaced;
}

/* After every charge: an eviction can lower the total before the next pass. */
static void rt_note_peak(void)
{
    if (rt_gpu_bytes > gpu_work.peak_targets) gpu_work.peak_targets = rt_gpu_bytes;
}

static uint64_t rt_available(void)
{
    if(!rt_budget) {
        const char *e=getenv("RECOMP_RT_BUDGET_MB");
        unsigned long mb=e?strtoul(e,NULL,10):0;
        uint64_t heap=0;
        for(uint32_t i=0;i<vk.memprops.memoryHeapCount;i++)
            if((vk.memprops.memoryHeaps[i].flags&VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
               && vk.memprops.memoryHeaps[i].size>heap) heap=vk.memprops.memoryHeaps[i].size;
        rt_budget=heap/4u;
        if(rt_budget<RT_BUDGET_MIN) rt_budget=RT_BUDGET_MIN;
        rt_budget_extended=rt_budget;
        if(rt_budget>RT_BUDGET_MAX) rt_budget=RT_BUDGET_MAX;
        if(rt_budget_extended>RT_BUDGET_EXTENDED_MAX) rt_budget_extended=RT_BUDGET_EXTENDED_MAX;
        if(mb>=16 && mb<=65536) rt_budget=rt_budget_extended=(uint64_t)mb<<20;
        LOG("render-target budget %llu MiB (device-local heap %llu MiB)",
            (unsigned long long)(rt_budget>>20),(unsigned long long)(heap>>20));
    }
    return rt_budget>rt_gpu_bytes ? rt_budget-rt_gpu_bytes : 0;
}

static int rt_color_holds(const RtColor *c,const VkTex *t)
{
    return t==&c->tex || t==&c->normalized || t==&c->feedback || t==&c->feedback_normalized;
}

static int rt_color_bound(const RtColor *c)
{
    for(unsigned i=0;i<STAGES;i++) if(vk.tex[i] && rt_color_holds(c,vk.tex[i])) return 1;
    return 0;
}

static void rt_image_destroy(VkImage img,VkDeviceMemory mem,VkImageView view)
{
    if(view) vkDestroyImageView(vk.dev,view,NULL);
    if(img) sn_destroy_image(vk.dev,img,NULL);
    if(mem) vkFreeMemory(vk.dev,mem,NULL);
}

/* The GPU must be idle: callers submit first. */
static void rt_destroy_color(unsigned at)
{
    RtColor *c=rt_colors[at];
    for(unsigned i=0;i<STAGES;i++) if(vk.tex[i] && rt_color_holds(c,vk.tex[i])) vk.tex[i]=NULL;
    if(c->fb) vkDestroyFramebuffer(vk.dev,c->fb,NULL);
    if(c->pass) vkDestroyRenderPass(vk.dev,c->pass,NULL);
    rt_image_destroy(c->tex.img,c->tex.mem,c->tex.view);
    rt_image_destroy(c->feedback.img,c->feedback.mem,c->feedback.view);
    rt_gpu_bytes-=c->life.charge+c->feedback_charge;
    rt_color_forget(c);
    rt_colors[at]=rt_colors[--rt_color_n];
    free(c);
}

static void rt_destroy_packed_depth(RtPackedDepth *packed)
{
    vkDestroyDescriptorPool(vk.dev,packed->pool,NULL);
    vkDestroyFramebuffer(vk.dev,packed->framebuffer,NULL);
    vkDestroyImageView(vk.dev,packed->stencil_view,NULL);
    rt_image_destroy(packed->tex.img,packed->tex.mem,packed->tex.view);
    free(packed);
}

static void rt_destroy_depth(unsigned at)
{
    RtDepth *z=rt_depths[at];
    for(unsigned i=0;i<STAGES;i++)
        if(vk.tex[i]==&z->sample || (z->packed && vk.tex[i]==&z->packed->tex))
            vk.tex[i]=NULL;
    if(z->packed) {
        rt_gpu_bytes-=z->packed->charge;
        rt_destroy_packed_depth(z->packed);
    }
    if(z->sample.view) vkDestroyImageView(vk.dev,z->sample.view,NULL);
    rt_image_destroy(z->img,z->mem,z->view);
    rt_gpu_bytes-=z->life.charge;
    rt_depths[at]=rt_depths[--rt_depth_n];
    free(z);
}

/* Free one target the title is unlikely to miss: first one whose guest memory
 * was freed, then, of those last used before the current frame, one replaced at
 * its address (or a depth nothing draws with), then the least recently used.
 * The active, presented and bound ones and the caller's own stay. 0 when
 * nothing qualifies. */
static int between_reclaim(void);
static int rt_evict(const RtColor *keep,const RtDepth *keep_depth)
{
    if(between_reclaim()) return 1;
    if(vk.device_failed || pc_vk_stopping()) return 0;
    int best_tier=3,best_depth=0;
    unsigned best=0;
    uint64_t best_used=UINT64_MAX;
    for(unsigned i=0;i<rt_color_n;i++) {
        const RtColor *c=rt_colors[i];
        int tier;
        if(c==keep || c==rt_active || c==rt_presented || rt_color_bound(c)) continue;
        if(rt_color_dead(c)) tier=0;
        else if(c->life.used_frame<rt_presents) tier=c->current?2:1;
        else continue;
        if(tier<best_tier || (tier==best_tier && c->life.used<best_used)) {
            best_tier=tier;best=i;best_used=c->life.used;best_depth=0;
        }
    }
    for(unsigned j=0;j<rt_depth_n;j++) {
        const RtDepth *z=rt_depths[j];
        int tier,used=0;
        if(z==keep_depth || (z->packed && z->packed->tex.ref>1)) continue;
        for(unsigned i=0;i<rt_color_n && !used;i++) used=rt_colors[i]->depth==z;
        for(unsigned i=0;i<STAGES;i++)
            used|=vk.tex[i]==&z->sample || (z->packed && vk.tex[i]==&z->packed->tex);
        if(used) continue;
        if(rt_dead(z->addr,&z->life)) tier=0;
        else if(z->life.used_frame<rt_presents) tier=1;
        else continue;
        if(tier<best_tier || (tier==best_tier && z->life.used<best_used)) {
            best_tier=tier;best=j;best_used=z->life.used;best_depth=1;
        }
    }
    if(best_tier==3) return 0;
    vsj_backend_untracked(); /* a scene capture cannot follow a lost target */
    if (!frame_flush(FLUSH_EVICT)) return 0; /* The GPU may still be using this target. */
    gpu_work.evictions++;
    {
        static unsigned reclaimed;
        if(reclaimed++<8 || !(reclaimed&(reclaimed-1)))
            LOG("[RT] reclaimed a %s target (tier %d, #%u)",best_depth?"depth":"color",best_tier,reclaimed);
    }
    if(best_depth) rt_destroy_depth(best);
    else rt_destroy_color(best);
    return 1;
}

/* CPU-only bounded failure evidence; own work: djultra64. No readback,
 * allocation, eviction or extra Vulkan query. Manual runs need no new flag. */
static int rt_select_failure(const PcAttachment *d,const char *reason,int result)
{
    static int enabled=-1;
    static unsigned reported;
    if(enabled<0) { const char *e=getenv("RECOMP_RT_FAILURE_TRACE"); enabled=!e || strcmp(e,"0"); }
    if(enabled && reported<8) {
        const PcAttachment zero={0};
        if(!d)d=&zero;
        reported++;
        LOG("[RT-FAIL] reason=%s result=%d colors=%u/%u depths=%u/%u color=%08X zeta=%08X format=%08X extent=%ux%u pitch=%u/%u clip=%ux%u+%u+%u minimum=%u gpu_bytes=%llu gpu_budget=%llu",
            reason,result,rt_color_n,RT_COLOR_LIMIT,rt_depth_n,RT_DEPTH_LIMIT,
            d->color,d->zeta,d->format,d->width,d->height,d->color_pitch,d->zeta_pitch,
            d->clip_width,d->clip_height,d->clip_x,d->clip_y,d->extent_is_minimum,
            (unsigned long long)rt_gpu_bytes,(unsigned long long)rt_budget);
    }
    return result;
}

/* New images start cleared, not with whatever the memory held. Called
 * directly: there is no earlier content the scene journal could reproduce. */
static void rt_clear_new(RtColor *c,RtDepth *z)
{
    if (!rt_transfer_begin()) return;
    gpu_work.clears+=(unsigned)(c && !c->depth_only)+(z!=NULL);
    if(c && !c->depth_only) {
        VkClearColorValue zero;
        memset(&zero,0,sizeof zero);
        rt_layout(c,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        put_clear_color(c->tex.img,&zero);
        sn_touch(c->tex.img);
    }
    if(z) {
        VkClearDepthStencilValue far_value={1.0f,0};
        rt_depth_layout(z,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        put_clear_depth(z->img,&far_value);
        sn_touch(z->img);
    }
}

/* Descriptor equality is insufficient across menu and scene loads. An
 * allocation may be recycled without changing its address, pitch or size.
 * Invalidate each attachment independently, including the active fast path.
 * A new owner starts with the same values as a newly allocated target. */
static int rt_adopt(RtColor *c)
{
    int color=rt_claim(&c->life,c->desc.color);
    RtDepth *z=c->depth;
    int depth=z && rt_claim(&z->life,z->addr);
    if(!color && !depth) return 0;
    vsj_backend_untracked();
    if(color) c->displayed=0;
    if(color && c->feedback.img) c->feedback_written=UINT64_MAX;
    if(depth && z->packed) {
        for(unsigned i=0;i<STAGES;i++)
            if(vk.tex[i]==&z->packed->tex) vk.tex[i]=NULL;
        /* A packed value with version zero is already the initial clear.
         * Keep the tracked image layout for the next packing pass. */
    }
    rt_clear_new(color?c:NULL,depth?z:NULL);
    return 1;
}

static void rt_copy(VkImage from,VkImage to,VkImageAspectFlags aspect,uint32_t w,uint32_t h)
{
    VkImageCopy r;
    memset(&r,0,sizeof r);
    r.srcSubresource.aspectMask=r.dstSubresource.aspectMask=aspect;
    r.srcSubresource.layerCount=r.dstSubresource.layerCount=1;
    r.extent.width=w;r.extent.height=h;r.extent.depth=1;
    put_copy(from,to,&r);
    sn_touch(to);
}

/* One guest surface grew: what is newer in the smaller generation, color and
 * depth, moves into the larger one before anything is drawn there. */
static void rt_migrate(RtColor *from,RtColor *to)
{
    uint32_t w=from->raster_width<to->raster_width?from->raster_width:to->raster_width;
    uint32_t h=from->raster_height<to->raster_height?from->raster_height:to->raster_height;
    RtDepth *a=from->depth,*b=to->depth;
    /* A figure can be denser than what replaces it, and this copy does not
     * scale. The new images are clear: better empty than one enlarged corner. */
    const int fits=(!figure_target(&from->desc) && !figure_target(&to->desc))
        || (uint64_t)from->raster_height*to->tex.height==(uint64_t)to->raster_height*from->tex.height;
    vsj_backend_untracked();
    if (!rt_transfer_begin()) return;
    {
        /* A new destination was just cleared by a transfer write. */
        VkMemoryBarrier m={VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        m.srcAccessMask=VK_ACCESS_MEMORY_WRITE_BIT;
        m.dstAccessMask=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT;
        put_barrier(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,&m);
    }
    if(fits && !from->depth_only && !to->depth_only && from->life.written>to->life.written) {
        rt_layout(from,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        rt_layout(to,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        rt_copy(from->tex.img,to->tex.img,VK_IMAGE_ASPECT_COLOR_BIT,w,h);
        gpu_work.copies[COPY_MIGRATE]++;
        to->life.written=from->life.written;
    }
    if(fits && a && b && a!=b && a->life.written>b->life.written && !rt_reused(a->addr,&a->life)) {
        rt_depth_layout(a,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        rt_depth_layout(b,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        rt_copy(a->img,b->img,VK_IMAGE_ASPECT_DEPTH_BIT|VK_IMAGE_ASPECT_STENCIL_BIT,w,h);
        gpu_work.copies[COPY_MIGRATE]++;
        b->life.written=a->life.written;
    }
    /* A stage still naming the smaller images would sample them in a transfer
     * layout; every batch binds its textures again. */
    for(unsigned i=0;i<STAGES;i++)
        if(vk.tex[i] && (rt_color_holds(from,vk.tex[i]) || (a && a!=b && vk.tex[i]==&a->sample))) {
            vk.tex[i]=NULL;vk.bound_set=VK_NULL_HANDLE;
        }
    if(rt_presented==from) rt_presented=to;
}

/* The copy a stage reads when it samples the active target. */
static int rt_snapshot(RtColor *c)
{
    VkDeviceSize charge=0;
    if(c->feedback.img) return 1;
    while(!image_make_layers_budget(c->raster_width,c->raster_height,1,1,0,c->color_format,
              VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,VK_IMAGE_ASPECT_COLOR_BIT,
              &c->feedback.img,&c->feedback.mem,&c->feedback.view,rt_available(),&charge))
        if(!rt_evict(c,c->depth)) return rt_select_failure(&c->desc,"feedback_image_or_budget",0);
    c->feedback.iface.lpVtbl=&g_tex_vtbl;c->feedback.ref=1;c->feedback.borrowed=1;
    c->feedback.width=c->tex.width;c->feedback.height=c->tex.height;c->feedback.format=c->tex.format;
    c->feedback_normalized=c->feedback;
    c->feedback_normalized.format=c->normalized.format?c->normalized.format:c->tex.format;
    c->feedback_charge=charge;rt_gpu_bytes+=charge;rt_note_peak();
    c->feedback_written=UINT64_MAX; /* never copied */
    if (!rt_transfer_begin()) return 0;
    image_layout(vk.cmd,c->feedback.img,VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    return 1;
}

/* Before a draw opens its pass: copy the target for stages it really samples
 * (stage 0 as well for the fixed shaders), if drawn into since the copy. */
static void rt_feedback_resolve(void)
{
    RtColor *c=rt_active;
    const NV2ACombinerState *cs;
    unsigned i;
    if(!c || !c->feedback.img || c->feedback_written==c->life.written) return;
    cs=d3d8_combiners_binding(NULL);
    for(i=0;i<STAGES;i++) {
        unsigned mode=cs?(cs->texture_program>>(i*5))&31u:0;
        if((vk.tex[i]==&c->feedback || vk.tex[i]==&c->feedback_normalized)
           && (i==0 || (mode && mode!=4 && mode!=17))) break;
    }
    if(i==STAGES) return;
    vsj_backend_untracked();
    kept_copy(&c->feedback_copied);
    rt_layout(c,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    image_layout(vk.cmd,c->feedback.img,VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    rt_copy(c->tex.img,c->feedback.img,VK_IMAGE_ASPECT_COLOR_BIT,c->raster_width,c->raster_height);
    gpu_work.copies[COPY_FEEDBACK]++;
    image_layout(vk.cmd,c->feedback.img,VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    rt_layout(c,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    c->feedback_written=c->life.written;
}

int pc_vk_select_attachment(const PcAttachment *d)
{
    RtColor *c; RtDepth *z=NULL;
    unsigned i;
    const PcAttachment *requested=d;
    const VkImageAspectFlags za=VK_IMAGE_ASPECT_DEPTH_BIT|VK_IMAGE_ASPECT_STENCIL_BIT;
    if(!vk.ready) return rt_select_failure(requested,"not_ready",-1);
    if(!d) {
        if(!rt_active)return 1;
        for(i=0;i<STAGES;i++) if(vk.tex[i]==&rt_active->feedback || vk.tex[i]==&rt_active->feedback_normalized) vk.tex[i]=NULL;
        if (!rt_attachment_barrier()) return -1;
        rt_active=NULL; return 1;
    }
    PcAttachment canonical;
    uint32_t cx=d->clip_x,cy=d->clip_y,cw=d->clip_width,ch=d->clip_height;
    int clipped=cw && ch;
    int minimum=d->extent_is_minimum!=0;
    canonical=*d;
    canonical.clip_x=canonical.clip_y=canonical.clip_width=canonical.clip_height=0;
    canonical.extent_is_minimum=0;
    d=&canonical;
    /* Surface clip is a minimum bound, not a new allocation declaration.
     * Preserve a compatible known allocation and its screen-space mapping.
     * Explicit dimensions (legacy callers/real redefinitions) stay exact. */
    RtColor *previous=rt_find(d->color);
    int grown=0;
    if(minimum && previous && previous->desc.format==d->format && previous->desc.columns==d->columns
       && previous->desc.storage==d->storage && previous->desc.depth_bits==d->depth_bits
       && previous->desc.zeta==d->zeta && previous->desc.color_pitch==d->color_pitch
       && previous->desc.zeta_pitch==d->zeta_pitch
       && (canonical.width!=previous->desc.width || canonical.height!=previous->desc.height)
       && !rt_color_reused(previous)) {
        if(canonical.width<previous->desc.width) canonical.width=previous->desc.width;
        if(canonical.height<previous->desc.height) canonical.height=previous->desc.height;
        grown=canonical.width>previous->desc.width || canonical.height>previous->desc.height;
    }
    if(clipped && ((uint64_t)cx+cw>d->width || (uint64_t)cy+ch>d->height)) return rt_select_failure(requested,"clip_bounds",-1);
    const int aa1=d->columns==2;
    const int rgba=d->format==PC_TARGET_RGBA8;
    const int depth_only=d->format==PC_TARGET_DEPTH;
    if ((d->columns!=1 && !aa1) || (!rgba && aa1) ||
        (!rgba && !depth_only && d->format!=PC_TARGET_RGB565) ||
        (depth_only && d->color) || d->depth_bits!=(rgba?24u:16u))
        return rt_select_failure(requested,"unsupported_format",0);
    unsigned color_bytes=rgba?4:2;
    VkFormat color_format=rgba?VK_FORMAT_R8G8B8A8_UNORM:VK_FORMAT_R5G6B5_UNORM_PACK16;
    uint64_t backing_width=(uint64_t)d->width*(aa1?2u:1u);
    if((!d->color && !depth_only) || (!d->zeta && !rgba) || !d->width || !d->height || backing_width>4096 || d->height>4096
       || d->color_pitch<backing_width*color_bytes
       || (d->zeta && d->zeta_pitch<backing_width*(rgba?4u:2u))) return rt_select_failure(requested,"invalid_descriptor",-1);
    uint32_t gw=(uint32_t)backing_width,gh=d->height,pw,ph;
    if(!raster_size(gw,gh,rgba,aa1?d->color_pitch:0,&pw,&ph))return rt_select_failure(requested,"raster_device_limits",-1);
    const int figure=!rgba && !depth_only && figure_target(d);
    if(figure) { pw*=figure_steps();ph*=figure_steps(); }
    c=rt_find(d->color);
    if(c && memcmp(&c->desc,d,sizeof *d)) {
        /* Guest allocation addresses are reused for different image extents.
         * Keep prior generations stable for recorded GPU commands and held
         * texture interfaces; reuse an existing compatible generation when
         * the title alternates known descriptors. Never retag a live image. */
        c=NULL;
        for(i=0;i<rt_color_n;i++)
            if(rt_colors[i]->desc.color==d->color && !memcmp(&rt_colors[i]->desc,d,sizeof *d)) {
                c=rt_colors[i];break;
            }
    }
    if(c && rt_active==c && !rt_adopt(c)) {
        if(clipped) d3d8_SetScissorRect(cx,cy,cw,ch);
        return 1;
    }
    if(!c) {
        VkFormatProperties props;
        VkAttachmentDescription ad[2];
        VkAttachmentReference cr={0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkAttachmentReference zr={1,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub={0};
        VkRenderPassCreateInfo pi={VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        VkFramebufferCreateInfo fi={VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        VkImageView views[2];
        /* A failed creation reclaims a target and starts over. */
        const RtColor *migrate_from=grown?previous:NULL;
        while(rt_color_n==RT_COLOR_LIMIT)
            if(!rt_evict(migrate_from,NULL)) return rt_select_failure(requested,"color_pool_full",-1);
        if(!depth_only) {
            vkGetPhysicalDeviceFormatProperties(vk.phys,color_format,&props);
            if((props.optimalTilingFeatures&(VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT|VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT))
               !=(VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT|VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) return rt_select_failure(requested,"unsupported_color_features",0);
        }
retry_new:
        c=NULL;z=NULL;
        for(i=0;d->zeta && i<rt_depth_n;i++) if(rt_depths[i]->addr==d->zeta) {
            z=rt_depths[i];
            if(z->w!=gw || z->h!=gh || z->raster_width!=pw || z->raster_height!=ph || z->pitch!=d->zeta_pitch
               || z->zformat!=d->depth_bits) { z=NULL;continue; }
            break;
        }
        /* Prepare metadata transactionally. Neither index nor counts become
         * visible until every Vulkan resource succeeds. No GPU command can
         * reference these new images before commit. */
        RtDepth *fresh_z=NULL;
        RtColor **next_colors=NULL;
        RtDepth **next_depths=rt_depths;
        unsigned color_cap=rt_color_cap,depth_cap=rt_depth_cap;
        VkDeviceSize color_charge=0,depth_charge=0;
        const char *failure="metadata_allocation";
        int short_of_memory=0;
        if(d->zeta && !z && rt_depth_n==RT_DEPTH_LIMIT) {
            if(rt_evict(migrate_from,NULL)) goto retry_new;
            return rt_select_failure(requested,"depth_pool_full",-1);
        }
        next_colors=(RtColor**)rt_index_prepare((void**)rt_colors,rt_color_cap,rt_color_n,RT_COLOR_LIMIT,&color_cap);
        if(!next_colors)goto rt_new_fail;
        c=calloc(1,sizeof *c);if(!c)goto rt_new_fail;
        if(d->zeta && !z) {
            next_depths=(RtDepth**)rt_index_prepare((void**)rt_depths,rt_depth_cap,rt_depth_n,RT_DEPTH_LIMIT,&depth_cap);
            if(!next_depths)goto rt_new_fail;
            fresh_z=calloc(1,sizeof *fresh_z);if(!fresh_z)goto rt_new_fail;
            z=fresh_z;failure="depth_image_or_budget";short_of_memory=1;
            if(!image_make_layers_budget(pw,ph,1,1,0,vk.depth_fmt,RT_DEPTH_USAGE,
                           za,&z->img,&z->mem,&z->view,rt_available(),&depth_charge))goto rt_new_fail;
            short_of_memory=0;
            VkImageViewCreateInfo sv={VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            sv.image=z->img;sv.viewType=VK_IMAGE_VIEW_TYPE_2D;sv.format=vk.depth_fmt;
            sv.subresourceRange.aspectMask=VK_IMAGE_ASPECT_DEPTH_BIT;
            sv.subresourceRange.levelCount=sv.subresourceRange.layerCount=1;
            failure="depth_sample_view";
            if(vkCreateImageView(vk.dev,&sv,NULL,&z->sample.view)!=VK_SUCCESS)goto rt_new_fail;
            z->sample.iface.lpVtbl=&g_tex_vtbl;z->sample.ref=1;z->sample.borrowed=1;
            z->sample.img=z->img;z->sample.width=gw;z->sample.height=gh;
            z->sample.format=D3DFMT_LIN_D16;
            z->addr=d->zeta;z->w=gw;z->h=gh;z->raster_width=pw;z->raster_height=ph;z->pitch=d->zeta_pitch;
            z->zformat=d->depth_bits;
            z->layout=VK_IMAGE_LAYOUT_UNDEFINED;
        }
        c->desc=*d;c->depth=z;c->depth_only=depth_only;c->raster_width=pw;c->raster_height=ph;
        c->color_format=color_format;c->color_bytes=color_bytes;
        if(aa1) {
            static unsigned reported;
            if(reported++<4) LOG("experimental AA1 horizontal backing logical %ux%u, physical %ux%u; NV2A sample locations unverified",d->width,d->height,pw,ph);
        }
        failure="color_image_or_budget";short_of_memory=1;
        {
            uint64_t available=rt_available();
            available=available>depth_charge?available-depth_charge:0;
            if(!depth_only && !image_make_layers_budget(pw,ph,1,1,0,color_format,RT_COLOR_USAGE,
                          VK_IMAGE_ASPECT_COLOR_BIT,&c->tex.img,&c->tex.mem,&c->tex.view,
                          available,&color_charge))goto rt_new_fail;
        }
        short_of_memory=0;
        c->tex.iface.lpVtbl=&g_tex_vtbl;c->tex.ref=1;c->tex.borrowed=1;
        c->tex.width=gw;c->tex.height=gh;c->tex.format=rgba?D3DFMT_LIN_A8R8G8B8:D3DFMT_R5G6B5;
        if(rgba) { c->normalized=c->tex;c->normalized.format=D3DFMT_A8R8G8B8; }
        memset(ad,0,sizeof ad);
        ad[0].format=color_format;ad[1].format=vk.depth_fmt;
        for(i=0;i<2;i++) {
            ad[i].samples=VK_SAMPLE_COUNT_1_BIT;
            ad[i].loadOp=ad[i].stencilLoadOp=VK_ATTACHMENT_LOAD_OP_LOAD;
            ad[i].storeOp=ad[i].stencilStoreOp=VK_ATTACHMENT_STORE_OP_STORE;
        }
        ad[0].initialLayout=ad[0].finalLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        ad[1].initialLayout=ad[1].finalLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        sub.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;
        if(depth_only) zr.attachment=0;
        sub.colorAttachmentCount=depth_only?0:1;sub.pColorAttachments=depth_only?NULL:&cr;sub.pDepthStencilAttachment=z?&zr:NULL;
        pi.attachmentCount=depth_only?1:(z?2:1);pi.pAttachments=depth_only?&ad[1]:ad;pi.subpassCount=1;pi.pSubpasses=&sub;
        failure="render_pass";
        if(vkCreateRenderPass(vk.dev,&pi,NULL,&c->pass)!=VK_SUCCESS)goto rt_new_fail;
        views[0]=c->tex.view;views[1]=z?z->view:VK_NULL_HANDLE;
        fi.renderPass=c->pass;fi.attachmentCount=depth_only?1:(z?2:1);fi.pAttachments=depth_only?&views[1]:views;
        fi.width=pw;fi.height=ph;fi.layers=1;
        failure="framebuffer";
        if(vkCreateFramebuffer(vk.dev,&fi,NULL,&c->fb)!=VK_SUCCESS)goto rt_new_fail;
        c->layout=VK_IMAGE_LAYOUT_UNDEFINED;
        if(next_colors!=rt_colors){free(rt_colors);rt_colors=next_colors;rt_color_cap=color_cap;}
        if(fresh_z){
            if(next_depths!=rt_depths){free(rt_depths);rt_depths=next_depths;rt_depth_cap=depth_cap;}
            rt_depths[rt_depth_n++]=fresh_z;
        }
        rt_colors[rt_color_n++]=c;rt_gpu_bytes+=color_charge+depth_charge;rt_note_peak();
        c->life.charge=color_charge;
        if(fresh_z) fresh_z->life.charge=depth_charge;
        if(figure) {
            figure_count.targets++;
            figure_count.width=pw;figure_count.height=ph;
        }
        rt_clear_new(c,fresh_z);
        goto rt_new_done;
rt_new_fail:
        /* Unpublished images have no recorded command references. Existing
         * targets, bindings, layout state and accounting remain unchanged. */
        {
        const RtDepth *shared_z=fresh_z?NULL:z;
        if(c){
            if(c->fb)vkDestroyFramebuffer(vk.dev,c->fb,NULL);
            if(c->pass)vkDestroyRenderPass(vk.dev,c->pass,NULL);
            if(c->tex.view)vkDestroyImageView(vk.dev,c->tex.view,NULL);
            if(c->tex.img)sn_destroy_image(vk.dev,c->tex.img,NULL);
            if(c->tex.mem)vkFreeMemory(vk.dev,c->tex.mem,NULL);
            free(c);
        }
        if(fresh_z){
            if(fresh_z->sample.view)vkDestroyImageView(vk.dev,fresh_z->sample.view,NULL);
            if(fresh_z->view)vkDestroyImageView(vk.dev,fresh_z->view,NULL);
            if(fresh_z->img)sn_destroy_image(vk.dev,fresh_z->img,NULL);
            if(fresh_z->mem)vkFreeMemory(vk.dev,fresh_z->mem,NULL);
            free(fresh_z);
        }
        if(next_colors!=rt_colors)free(next_colors);
        if(next_depths!=rt_depths)free(next_depths);
        if(short_of_memory && rt_evict(migrate_from,shared_z)) goto retry_new;
        if(figure && figure_steps()>1u) {
            /* No room for the larger figure: from here on the original size. */
            LOG("[FIGURE] no room at %ux%u, new figures keep %ux%u",pw,ph,gw,gh);
            figure_limit=1;
            pw=gw;ph=gh;
            goto retry_new;
        }
        return rt_select_failure(requested,failure,-1);
        }
rt_new_done: ;
    }
    if(c!=rt_active) rt_adopt(c);
    if(grown && previous!=c) rt_migrate(previous,c);
    if (!rt_attachment_barrier()) return -1;
    rt_color_make_current(c);
    /* Prevent accidental texture feedback after selecting a sampled target;
     * stages that sample the written target get its snapshot from rt_bind.
     * The copy a stage held of the previous target is no longer refreshed. */
    for(i=0;i<STAGES;i++) if(vk.tex[i] && (rt_color_holds(c,vk.tex[i])
                             || (c->depth && vk.tex[i]==&c->depth->sample)
                             || (rt_active && (vk.tex[i]==&rt_active->feedback
                                               || vk.tex[i]==&rt_active->feedback_normalized)))) vk.tex[i]=NULL;
    if(c->depth) rt_depth_layout(c->depth,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    if(!depth_only) rt_layout(c,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    rt_active=c;
    if(figure) {
        figure_count.selections++;
        figure_count.small+=(unsigned)(c->raster_width==gw);
    }
    if(clipped) d3d8_SetScissorRect(cx,cy,cw,ch);
    return 1;
}
int d3d8_vk_rt_select_vsj_body(const D3D8VkTarget *d)
{
    if (!d) return pc_vk_select_attachment(NULL);
    PcAttachment target={
        .color=d->color,.zeta=d->zeta,.width=d->width,.height=d->height,
        .color_pitch=d->color_pitch,.zeta_pitch=d->zeta_pitch,
        .clip_x=d->clip_x,.clip_y=d->clip_y,.clip_width=d->clip_width,
        .clip_height=d->clip_height,.extent_is_minimum=d->extent_is_minimum
    };
    if (!pc_import_target(&target,d->format))
        return rt_select_failure(&target,"unsupported_format",0);
    if (target.columns==2) {
        const char *e=getenv("RECOMP_GUEST_AA1");
        if (!e || strcmp(e,"1")) return rt_select_failure(&target,"aa1_disabled",0);
    }
    return pc_vk_select_attachment(&target);
}

int d3d8_vk_rt_select(const D3D8VkTarget*d){
 int result=d3d8_vk_rt_select_vsj_body(d);
 if(vsj_backend_enabled())vsj_backend_event(VSJ_TARGET_SELECT,VSJ_POST,d,d?sizeof*d:0,result,__func__);
 return result;
}


int d3d8_vk_rt_present_vsj_body(uint32_t addr)
{
    if(!vk.ready) return -1;
    const uint32_t missing=rt_missing_at_completion;
    rt_missing_at_completion=0;
    if(addr && addr==missing) return 0;
    if(rt_display_resolved && rt_presented && rt_presented->desc.color==addr) return 1;
    rt_display_resolved=0;
    if(!addr) { rt_presented=NULL;return 1; }
    RtColor *c=rt_find(addr);
    if(!c || c->depth_only || c->color_bytes!=4) return 0;
    rt_presented=c;
    c->displayed=1;
    rt_note_use(&c->life);
    return 1;
}
int pc_vk_select_display(uint32_t address){
 int result=d3d8_vk_rt_present_vsj_body(address);
 if(vsj_backend_enabled())vsj_backend_event(VSJ_FINAL_TARGET,VSJ_POST,&address,sizeof address,result,__func__);
 return result;
}
int d3d8_vk_rt_present(uint32_t address){return pc_vk_select_display(address);}


static int rt_snapshot_packed_depth(RtDepth *z);

int d3d8_vk_rt_bind_pitched(unsigned stage,uint32_t addr,uint32_t w,uint32_t h,uint32_t fmt,uint32_t pitch)
{
    return pc_vk_sample_attachment(stage,pc_import_view(addr,w,h,fmt,pitch));
}

int pc_vk_sample_attachment(unsigned stage,PcImageView view)
{
    const uint32_t addr=view.allocation,w=view.width,h=view.height,pitch=view.pitch;
    RtColor *c;
    if(stage>=STAGES || vk.device_failed) return -1;
    /* The title reads the active AA0 Z24S8 storage as linear ABGR. Snapshot
     * both aspects to avoid sampling a writable Vulkan attachment. djultra64. */
    RtDepth *active_depth=rt_active?rt_active->depth:NULL;
    if(view.type==PC_VIEW_PACKED_DEPTH && active_depth && active_depth->addr==addr
       && !rt_reused(addr,&active_depth->life)) {
        const uint64_t packed=active_depth->packed?active_depth->packed->written:UINT64_MAX;
        if(active_depth->zformat!=24 || rt_active->desc.columns!=1
           || active_depth->w!=w || active_depth->h!=h || active_depth->pitch!=pitch
           || pitch!=w*4u || !rt_snapshot_packed_depth(active_depth)) return -1;
        rt_note_peak();
        gpu_work.copies[COPY_PACK]+=active_depth->packed->written!=packed;
        vsj_backend_untracked();
        vk.tex[stage]=&active_depth->packed->tex;
        vk.bound_set=VK_NULL_HANDLE;
        rt_note_use(&active_depth->life);
        return 1;
    }
    if(view.type==PC_VIEW_DEPTH) {
        int known=0;
        for(unsigned i=0;i<rt_depth_n;i++) {
            RtDepth *z=rt_depths[i];
            if(z->addr!=addr || rt_reused(addr,&z->life))continue;
            known=1;
            if(rt_active && rt_active->depth && rt_active->depth->addr==addr)return -1;
            if(z->zformat!=16 || z->w!=w || z->h!=h)continue;
            rt_depth_layout(z,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            if(vk.device_failed) return -1;
            z->sampled=vk.frame;
            vk.tex[stage]=&z->sample;vk.bound_set=VK_NULL_HANDLE;
            rt_note_use(&z->life);
            return 1;
        }
        return known?-1:0;
    }
    c=rt_find(addr);
    if(!c) return 0;
    /* The title reused the memory: the target no longer stands for it, so the
     * guest bytes are read, unless they now serve as depth. */
    if(rt_color_reused(c)) return rt_depth_current(addr)?-1:0;
    if(c->depth_only) return -1; /* sampled depth is a separate future path */
    if(c->tex.width!=w || c->tex.height!=h) return -1;
    if(c->desc.format==PC_TARGET_RGB565 ? view.type!=PC_VIEW_RGB565
       : (view.type!=PC_VIEW_RGBA_PIXELS && view.type!=PC_VIEW_RGBA_NORMALIZED)) return -1;
    if(c==rt_active) {
        /* Sampling the written target: the stage reads a copy of it. */
        if(!rt_snapshot(c)) return -1;
        vk.tex[stage]=view.type==PC_VIEW_RGBA_NORMALIZED?&c->feedback_normalized:&c->feedback;
    } else {
        rt_layout(c,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        if(vk.device_failed) return -1;
        c->sampled=vk.frame;
        vk.tex[stage]=view.type==PC_VIEW_RGBA_NORMALIZED?&c->normalized:&c->tex;
    }
    vk.bound_set=VK_NULL_HANDLE;
    rt_note_use(&c->life);
    return 1;
}

int d3d8_vk_rt_bind(unsigned stage,uint32_t addr,uint32_t w,uint32_t h,uint32_t fmt)
{
    return d3d8_vk_rt_bind_pitched(stage,addr,w,h,fmt,0);
}

int d3d8_vk_rt_diagnostic_rgb565(uint32_t *addresses,uint32_t capacity,uint32_t *total)
{
    if(!vk.ready || !total || (capacity && !addresses))return 0;
    uint32_t count=0;
    for(unsigned i=0;i<rt_color_n;i++) {
        const RtColor *c=rt_colors[i];
        if(!c->current || c->depth_only || c->color_bytes!=2 ||
           c->tex.width!=64 || c->tex.height!=128 || c->tex.format!=D3DFMT_R5G6B5)continue;
        if(count<capacity)addresses[count]=c->desc.color;
        count++;
    }
    *total=count;return 1;
}

int d3d8_vk_rt_extent(uint32_t addr,D3D8VkRasterExtent *out)
{
    RtColor*c=rt_find(addr);if(!vk.ready||!c||!out)return 0;
    D3D8VkRasterExtent e={c->tex.width,c->tex.height,c->raster_width,c->raster_height};
    *out=e;return 1;
}

int d3d8_vk_rt_readback(uint32_t addr,void *rgba,uint32_t pitch)
{
    RtColor *c=rt_find(addr);
    Ring tmp={0};VkBufferImageCopy cp={0};uint32_t x,y;
    VkImageLayout old;
    if(vk.device_failed) return -1;
    if(!c || c->depth_only || !rgba || pitch<c->tex.width*4u) return 0;
    /* An auxiliary transfer on an idle queue changes neither the canvas
     * nor an existing readback. Never extend a receipt across new draws. */
    int completed=!vk.frame_open && vk.canvas_present_submission==vk.frame;
    int cached=completed && vk.canvas_read_submission && vk.canvas_read_submission==vk.frame;
    int result=-1;
    if(!ring_make_ex(&tmp,(VkDeviceSize)c->raster_width*c->raster_height*c->color_bytes,VK_BUFFER_USAGE_TRANSFER_DST_BIT,1)) return -1;
    frame_begin();
    if(!vk.frame_open) goto release_tmp;
    old=c->layout;
    rt_layout(c,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    cp.imageSubresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;cp.imageSubresource.layerCount=1;
    cp.imageExtent.width=c->raster_width;cp.imageExtent.height=c->raster_height;cp.imageExtent.depth=1;
    vkCmdCopyImageToBuffer(draw_cmd(),c->tex.img,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,tmp.buf,1,&cp);
    rt_layout(c,old);
    gpu_work.copies[COPY_READ]++;
    frame_flush(FLUSH_READ);
    /* A timed-out transfer can still be writing this memory. The worker
     * exits on device failure. Never publish its pixels or retire a buffer
     * while the device might still reference it. */
    if(vk.work->serial) return -1;
    if(vk.device_failed || !device_ok(ring_invalidate(&tmp),"invalidate render target readback"))
        goto release_tmp;
    if(completed) vk.canvas_present_submission=vk.frame;
    if(cached) vk.canvas_read_submission=vk.frame;
    for(y=0;y<c->tex.height;y++) for(x=0;x<c->tex.width;x++) {
        uint8_t *v=(uint8_t*)rgba+(size_t)y*pitch+(size_t)x*4u;
        uint32_t px=(uint32_t)(((uint64_t)x*2u+1u)*c->raster_width/(2u*c->tex.width));
        uint32_t py=(uint32_t)(((uint64_t)y*2u+1u)*c->raster_height/(2u*c->tex.height));
        size_t at=(size_t)py*c->raster_width+px;
        if(c->color_bytes==4) { memcpy(v,tmp.map+at*4u,4);continue; }
        uint16_t p=((uint16_t*)tmp.map)[at];
        v[0]=(uint8_t)(((p>>11)&31u)*255u/31u);v[1]=(uint8_t)(((p>>5)&63u)*255u/63u);
        v[2]=(uint8_t)((p&31u)*255u/31u);v[3]=255;
    }
    result=1;
release_tmp:
    vkUnmapMemory(vk.dev,tmp.mem);vkDestroyBuffer(vk.dev,tmp.buf,NULL);vkFreeMemory(vk.dev,tmp.mem,NULL);
    return result;
}

/* Space in a ring, flushing the frame so far when it is full. The rings are
 * sized so that a frame does not fill them; the flush is the safety net. A flush ends
 * the render pass and restarts every ring, so draws reserve all they need with
 * draw_reserve before they take or bind anything. */
static VkDeviceSize ring_take(Ring *r, VkDeviceSize bytes, VkDeviceSize align)
{
    VkDeviceSize at = (r->at + align - 1) / align * align;
    if (at + bytes > r->size) {
        frame_flush(FLUSH_RING);
        frame_begin();
        at = 0;
    }
    r->at = at + bytes;
    return at;
}

/* Room for one draw: its vertices, indices, constants and descriptor set. A
 * flush taken halfway would restart the rings over data this draw already
 * wrote. 0 when the draw cannot fit at all. Own work: djultra64. */
static int draw_reserve(VkDeviceSize vtx, VkDeviceSize idx, VkDeviceSize ubo)
{
    if (!vk.work) return 0;
    if (vtx > vk.work->vtx.size || idx > vk.work->idx.size || ubo > vk.work->ubo.size)
        return 0;
    frame_begin();
    if (vk.work->vtx.at + vtx > vk.work->vtx.size || vk.work->idx.at + idx > vk.work->idx.size
            || vk.work->ubo.at + ubo > vk.work->ubo.size || vk.sets_used >= DPOOL_SETS) {
        frame_flush(FLUSH_RESERVE);
        frame_begin();
    }
    return vk.frame_open && !vk.device_failed;
}

/* ── Shaders ───────────────────────────────────────────────────────────── */

#include "pc_fixed_shaders.h"
#include "pc_shader_compile.h"
#include "pc_vertex_cache.h"
#ifdef MAXSPIN_STATIC_SPIRV
#include "pc_static_spirv.h"
#endif

static uint64_t usec_now(void)
{
    LARGE_INTEGER q, f;
    QueryPerformanceCounter(&q);
    QueryPerformanceFrequency(&f);
    return (uint64_t)((double)q.QuadPart * 1e6 / (double)f.QuadPart);
}

/* The module already made from this text this run, or the slot to note it in.
 * Different programs (a vertex program's hash, a combiner state) often
 * translate to the same text; they share one module, and so their pipelines. */
static ShaderSeen *shader_slot(VkcShaderId key)
{
    for (uint32_t i=0;i<SEEN_SLOTS;i++) {
        ShaderSeen *e=&vk.seen[(key.key+i)%SEEN_SLOTS];
        if (!e->id && !e->in_place) {
            e->source=key;
            return e;
        }
        if (!memcmp(&e->source,&key,sizeof key)) return e;
    }
    return NULL;
}

static int shader_compiler(void)
{
    if (!vk.sc) vk.sc = shaderc_compiler_initialize();
    if (!vk.sc_opts) vk.sc_opts = pc_hlsl_options();
    return vk.sc && vk.sc_opts;
}

static const uint32_t *fixed_spirv(const char *source,int vertex,size_t *bytes)
{
#ifdef MAXSPIN_STATIC_SPIRV
#define MATCH_SHADER(text,vs,label) \
    if(source==text && vertex==vs) { *bytes=sizeof pc_spv_##text; return pc_spv_##text; }
    PC_FIXED_SHADERS(MATCH_SHADER)
#undef MATCH_SHADER
#endif
    return NULL;
}

/* ── Shaders and pipelines on the helpers ──────────────────────────────── */

/* A pixel shader and the pipelines using it, met for the first time in the
 * picture being recorded. Both tables are emptied by draws_release. */
typedef struct {
    HelpJob job;
    char *text;
    size_t len;
    const char *name;
    ShaderSeen *seen;
    uint32_t id;
    int compiled;
    VkResult status;
    uint64_t us;
    char message[240];                  /* what the compiler says about a rejected text */
} ShaderJob;
typedef struct {
    HelpJob job;
    PipeKey key;
    VkRenderPass pass;
    ShaderJob *shader;                  /* its pixel shader, if that is missing too */
    int optional;                       /* as cut_optional */
    VkPipeline pipe;
    VkResult status;
    uint64_t us;
} PipeJob;
enum { SHADER_JOBS = 128, PIPE_JOBS = 512, PIPES_REFUSED = 16 };
static ShaderJob shader_jobs[SHADER_JOBS];
static PipeJob pipe_jobs[PIPE_JOBS];
static unsigned shader_jobs_n, pipe_jobs_n;
/* What a helper could not make is only made on the executor from then on: a
 * shader is marked in vk.seen, a pipeline here. With too many of those, every
 * pipeline is made there. */
static PipeKey pipes_refused[PIPES_REFUSED];
static unsigned pipes_refused_n;
static struct { uint32_t shaders, pipelines, textures, held; uint64_t texture_bytes, wait_us; } first_use;

/* Only inside a pass, where the draws that use the result can be held back.
 * The scene diagnostics follow single commands and keep the direct order. */
static int help_available(void)
{
    return help.threads && vk.in_pass && pipes_refused_n < PIPES_REFUSED && !sn_enabled && !vsj_backend_enabled();
}

static void shader_job_run(HelpJob *job)
{
    ShaderJob *j = (ShaderJob *)job;
    VkShaderModuleCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    const uint64_t t0 = usec_now();
    size_t bytes;
    uint32_t *cached = vkc_spirv_load(j->text, j->len, 0, &bytes);

    j->status = VK_ERROR_UNKNOWN;
    if (cached) {
        ci.codeSize = bytes;
        ci.pCode = cached;
        j->status = vkCreateShaderModule(vk.dev, &ci, NULL, &vk.shaders[j->id - 1]);
        free(cached);
    }
    if (j->status != VK_SUCCESS && j->status != VK_ERROR_DEVICE_LOST) {
        shaderc_compile_options_t options = pc_hlsl_options();
        shaderc_compilation_result_t res = options
            ? shaderc_compile_into_spv(vk.sc, j->text, j->len, shaderc_fragment_shader, j->name, "main", options)
            : NULL;
        j->compiled = 1;
        if (!res || shaderc_result_get_compilation_status(res) != shaderc_compilation_status_success) {
            snprintf(j->message, sizeof j->message, "%s", res ? shaderc_result_get_error_message(res) : "no result");
        } else {
            ci.codeSize = shaderc_result_get_length(res);
            ci.pCode = (const uint32_t *)shaderc_result_get_bytes(res);
            j->status = vkCreateShaderModule(vk.dev, &ci, NULL, &vk.shaders[j->id - 1]);
            if (j->status == VK_SUCCESS) vkc_spirv_store(j->text, j->len, 0, ci.pCode, ci.codeSize);
        }
        if (res) shaderc_result_release(res);
        if (options) shaderc_compile_options_release(options);
    }
    if (j->status != VK_SUCCESS) vk.shaders[j->id - 1] = VK_NULL_HANDLE;
    j->us = usec_now() - t0;
}

/* The fixed programs are the substitutes, or have a substitute that is chosen
 * when they fail: the caller must know at once. */
static int shader_fixed(const char *text)
{
#define MATCH_TEXT(name, vs, label) if (text == name) return 1;
    PC_FIXED_SHADERS(MATCH_TEXT)
#undef MATCH_TEXT
    return 0;
}

/* The id a pixel shader will have, or 0 to make it here and now. */
static uint32_t shader_later(const char *hlsl, size_t len, const char *name, ShaderSeen *seen)
{
    if (!seen || seen->in_place || shader_jobs_n == SHADER_JOBS || shader_fixed(hlsl) ||
        !help_available() || !shader_compiler()) return 0;
    char *text = malloc(len + 1);
    if (!text) return 0;
    memcpy(text, hlsl, len);
    text[len] = 0;
    ShaderJob *j = &shader_jobs[shader_jobs_n++];
    memset(j, 0, sizeof *j);
    j->job.run = shader_job_run;
    j->text = text;
    j->len = len;
    j->name = name;
    j->seen = seen;
    j->id = seen->id = ++vk.shader_n;
    vk.shaders[j->id - 1] = VK_NULL_HANDLE;
    held.active = 1;
    kept.broken = "new pipeline";       /* names pipelines that do not exist yet */
    help_add(&j->job);
    return j->id;
}

/* Try SPIR-V first. A binary program key is only ever a lookup: on a
 * miss the caller must supply real translated source. A lost device or
 * allocation failure must not be mistaken for a cache miss. */
static uint32_t shader_module(const char *hlsl,size_t len,int vertex,const char *name,
                              int *unsupported,int *missing)
{
    if (vk.device_failed) return 0;
    shaderc_compilation_result_t res;
    VkShaderModuleCreateInfo ci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    uint32_t id = 0, *cached;
    size_t bytes;
    uint64_t t0 = usec_now();
    ShaderSeen *seen = shader_slot(vkc_shader_id(hlsl,len,vertex));

    if (seen && seen->id) {
        vk.spv_reused++;
        return seen->id;
    }
    if (vk.shader_n >= MAX_SHADERS)
        return 0;
    const uint32_t *builtin = fixed_spirv(hlsl,vertex,&bytes);
    if (!builtin && !vertex && (id = shader_later(hlsl, len, name, seen)) != 0)
        return id;
    cached = builtin ? NULL : seen ? vkc_spirv_by_id(seen->source,&bytes)
                                   : vkc_spirv_load(hlsl,len,vertex,&bytes);
    if (builtin || cached) {
        ci.codeSize = bytes;
        ci.pCode = builtin ? builtin : cached;
        VkResult status=vkCreateShaderModule(vk.dev,&ci,NULL,&vk.shaders[vk.shader_n]);
        if (status==VK_SUCCESS)
            id = ++vk.shader_n;
        free(cached);
        if(status==VK_ERROR_DEVICE_LOST) device_ok(status,"load shader module");
        if(status==VK_ERROR_OUT_OF_DEVICE_MEMORY || status==VK_ERROR_OUT_OF_HOST_MEMORY ||
           status==VK_ERROR_DEVICE_LOST) return 0;
        if (id) {
            if (builtin) vk.spv_builtin++;
            else {
                vk.spv_hits++;
                vk.spv_load_us += usec_now() - t0;
            }
            gpu_build_us += usec_now() - t0;
            if (seen)
                seen->id = id;
            return id;
        }
    }
    if (missing) { *missing=1; return 0; }
    if (!shader_compiler()) return 0;
    res = shaderc_compile_into_spv(vk.sc, hlsl, len,
                                   vertex ? shaderc_vertex_shader : shaderc_fragment_shader,
                                   name, "main", vk.sc_opts);
    if (!res) {
        LOG("%s compiler returned no result",name);
        return 0;
    }
    shaderc_compilation_status compilation=shaderc_result_get_compilation_status(res);
    if (compilation != shaderc_compilation_status_success) {
        static int told;
        if(unsupported && compilation==shaderc_compilation_status_compilation_error) *unsupported=1;
        if (told++ < 6)
            LOG("%s did not compile: %s", name, shaderc_result_get_error_message(res));
    } else {
        ci.codeSize = shaderc_result_get_length(res);
        ci.pCode = (const uint32_t *)shaderc_result_get_bytes(res);
        VkResult status=vkCreateShaderModule(vk.dev,&ci,NULL,&vk.shaders[vk.shader_n]);
        if (status==VK_SUCCESS) {
            id = ++vk.shader_n;
            vkc_spirv_store(hlsl, len, vertex, ci.pCode, ci.codeSize);
            if (seen)
                seen->id = id;
        } else {
            static unsigned failed;
            if(failed++<6) LOG("%s module creation failed (%d)",name,(int)status);
            if(status==VK_ERROR_DEVICE_LOST) device_ok(status,"create shader module");
        }
    }
    shaderc_result_release(res);
    vk.spv_misses++;
    vk.spv_compile_us += usec_now() - t0;
    gpu_build_us += usec_now() - t0;
    return id;
}

static uint32_t compile_module(const char *hlsl,int vertex,const char *name,int *unsupported)
{
    return shader_module(hlsl,strlen(hlsl),vertex,name,unsupported,NULL);
}

static uint32_t shader_make(const char *hlsl,int vertex,const char *name)
{
    return compile_module(hlsl,vertex,name,NULL);
}

/* Only instructions and the texture/shadow interpretation determine the
 * fragment source. Color factors are uniforms uploaded by ps_constants()
 * every draw, and registers above num_stages do not execute. */
static unsigned fragment_key(uint8_t *dst,const NV2ACombinerState *st)
{
    if(st->num_stages<0 || st->num_stages>NV2A_MAX_COMBINER_STAGES) return 0;
    size_t bytes=offsetof(NV2ACombinerState,stages)+
                 (size_t)st->num_stages*sizeof st->stages[0];
    memcpy(dst,st,bytes);
    memcpy(dst+bytes,st->final_input,sizeof st->final_input);
    bytes+=sizeof st->final_input;
    size_t start=offsetof(NV2ACombinerState,tex_mode);
    memcpy(dst+bytes,(const uint8_t *)st+start,sizeof *st-start);
    return (unsigned)(bytes+sizeof *st-start);
}

/* The binding can change between draws without a new material declaration.
 * Check texture views here, after the four descriptors have been resolved.
 * Depth comparison, keyed colors and scaled secondary UVs stay on the
 * general path. None of the built-in materials needs texture dimensions. */
static const char *pc_surface_shader(const NV2ACombinerState *st, PcMaterialProgram program)
{
    if (!st->explicit_nv2a || program == PC_MAT_DYNAMIC) return NULL;
    for (unsigned i = 0; i < 4; ++i) {
        unsigned mode = (st->texture_program >> (5 * i)) & 31u;
        if (!mode) continue;
        if ((st->texture_control[i] & 3u) || !st->texture_info[i].valid ||
            st->texture_info[i].format == D3DFMT_D16 ||
            st->texture_info[i].format == D3DFMT_LIN_D16) return NULL;
        int reflection = mode == 3 && i == 2;
        if (!!st->texture_info[i].cubemap != reflection ||
            (!reflection && i && st->texture_info[i].linear)) return NULL;
    }
    switch (program) {
    case PC_MAT_TEXTURE_LIGHT:    return s_ps_texture_light;
    case PC_MAT_VERTEX_LIGHT:     return s_ps_vertex_light;
    case PC_MAT_TEXTURE_DIFFUSE:  return s_ps_texture_diffuse;
    case PC_MAT_TEXTURE_TINT:     return s_ps_texture_tint;
    case PC_MAT_CHANNEL_MIX:      return s_ps_channel_mix;
    case PC_MAT_ENVIRONMENT:      return s_ps_environment;
    case PC_MAT_ENVIRONMENT_MASK: return s_ps_environment_mask;
    case PC_MAT_DUAL_TEXTURE:     return s_ps_dual_texture;
    case PC_MAT_COURT:            return s_ps_court;
    default:                      return NULL;
    }
}

#include "pc_surface_import.inc"
#include "pc_match_fragment.inc"

static int emit_surface(const PcSurfacePlan *plan,char *buffer,int capacity)
{
    const int n=match_fragment(plan,buffer,capacity);
    pc_vk_match_shader(n<0?0:2);
    return n;
}

static int fragment_source(const NV2ACombinerState *m,char *buffer,int capacity)
{
    if (!match_vk.enabled) return d3d8_combiners_generate_hlsl(m,buffer,capacity);
    PcSurfacePlan plan;
    return emit_surface(import_surface(&plan,m)?&plan:NULL,buffer,capacity);
}

/* The combiner program in force as a pixel shader, 0 for none. */
static uint32_t combiner_shader(void)
{
    PcMaterialProgram program;
    const NV2ACombinerState *st = d3d8_combiners_binding(&program);
    uint32_t h = 2166136261u, i, slot;
    uint8_t key[sizeof *st];

    if (!st)
        return 0;
    const char *surface = pc_surface_shader(st, program);
    if (surface && !vk.surface_rejected[program]) {
        uint32_t *id = &vk.surface_ps[program];
        if (!*id) *id = shader_make(surface, 0, "ps_material");
        if (*id || vk.device_failed) return *id;
        /* Only the failed specialization falls back for this device. Do
         * not attempt to compile it again for every triangle in the scene. */
        vk.surface_rejected[program] = 1;
    }
    st = d3d8_combiners_nv2a_state();
    PcSurfacePlan plan;
    _Static_assert(sizeof plan<=sizeof key,"surface key capacity");
    unsigned size;
    if (match_vk.enabled) {
        size=import_surface(&plan,st);
        if (!size) pc_vk_match_shader(0);
        memcpy(key,&plan,size);
    } else size=fragment_key(key,st);
    if(!size) return 0;
    CombEntry *last=&vk.combs[vk.last_comb];
    if(last->size==size && !memcmp(last->key,key,size)) return last->shader;
    for (i = 0; i < size; i++)
        h = (h ^ key[i]) * 16777619u;
    for (i = 0; i < COMB_SLOTS; i++) {
        slot=(h+i)%COMB_SLOTS;
        CombEntry *e = &vk.combs[slot];
        if (!e->size) {
            static char hlsl[32768];
            if ((match_vk.enabled ? emit_surface(&plan,hlsl,sizeof hlsl)
                                  : fragment_source(st,hlsl,sizeof hlsl)) < 0)
                return 0;
            {
                /* RECOMP_COMBINER_DUMP=<n>: the first n generated shaders. */
                static int left = -1;
                if (left < 0) {
                    const char *env = getenv("RECOMP_COMBINER_DUMP");
                    left = env ? atoi(env) : 0;
                }
                if (left > 0) {
                    left--;
                    fprintf(stderr, "[COMBINER] new shader (%d stages):\n%s\n[COMBINER] end\n",
                            st->num_stages, hlsl);
                }
            }
            e->shader = shader_make(hlsl, 0, "ps_combiner");
            if(!e->shader) return 0;
            memcpy(e->key,key,size);
            e->size=size;
            vk.last_comb=slot;
            return e->shader;
        }
        if (e->size==size && !memcmp(e->key,key,size)) {
            vk.last_comb=slot;
            return e->shader;
        }
    }
    /* Full: reuse the home slot. A title has a few dozen of these. */
    slot = h % COMB_SLOTS;
    vk.combs[slot].size = 0;
    return combiner_shader();
}

/* ── Cutout edges ──────────────────────────────────────────────────────── */

/* Plants, seats and fences are flat cards whose shape comes from an alpha
 * test. One test is one yes or no for a whole canvas pixel, which leaves two
 * kinds of steps that more canvas pixels cannot remove:
 *
 * CUT_COVER: a texture with one-bit alpha, tested at its middle, not blended.
 * The filtered alpha runs from 0 to 1 across one texel and the test keeps
 * only the line in the middle, a staircase as large as the texels. Here the
 * four canvas pixels of an output pixel test different heights of that ramp,
 * so the edge gets five levels over most of a texel. The transparent texels
 * of these textures are black: the color is divided by the alpha to leave
 * them out. A texel with alpha 1 keeps its color and is always drawn.
 *
 * CUT_FRINGE: alpha blending that also writes depth, tested near zero. The
 * almost invisible border of a card hides every card drawn later behind it,
 * with the outline of the texels. Here all of the card is blended as always,
 * but of the four canvas pixels only the share that the alpha covers writes
 * depth: they are drawn first, and the rest by a second draw of the same
 * triangles that leaves the depth alone. What was drawn before a card is seen
 * exactly as it was, and what comes later behind it shows through its border.
 *
 * Where a texture is enlarged, the outline itself is drawn again (CUT_FIELD).
 * Filtered alpha follows the sides of the texels, so a slanted edge stays a
 * staircase of whole texels at any canvas size. There the alpha is averaged
 * along the direction of the edge, found from the 4x4 texels around the point:
 * the steps cancel out, and a stem or a wire one texel wide keeps its width.
 * CUT_COVER then asks only on which side of the outline each canvas pixel is,
 * at four places that share no row and no column. CUT_FRINGE blends with the
 * new alpha. Only colors next to the edge change, and transparent texels do
 * not count in them. A texture that is not enlarged keeps the plain ramp, and
 * the program passes from one to the other between 1 and 4/3 canvas pixels
 * for each texel.
 *
 * Both need exactly 2x2 canvas pixels in each output pixel (cut_half), and
 * the program is chosen for a draw, so a draw without an alpha test keeps its
 * own. RECOMP_CUTOUT_AA=0 turns both off, and 3 leaves out only the new
 * outlines. The players are left out unless it is 2: their hair comes before
 * the scene behind it, so its borders would get thinner. Where nothing tells
 * the players apart, as in Training and Online, every draw is left as it is.
 * Own work: djultra64. */
enum { CUT_COVER, CUT_FRINGE, CUT_MODES };
/* The programs of these modes: one for the first, two for the second. Each
 * exists without and with the new outlines. */
enum { CUT_PS_COVER, CUT_PS_SOLID, CUT_PS_REST, CUT_PROGRAMS };
enum { CUT_FILTERED, CUT_CONTOUR, CUT_OUTLINES };
enum { CUT_APPLIED, CUT_OFF, CUT_RATIO, CUT_SHADER, CUT_UNNAMED, CUT_PLAYER, CUT_VERTICES, CUT_TARGET,
       CUT_DEPTH, CUT_TEST, CUT_BLEND, CUT_TEXTURE, CUT_SMOOTH, CUT_ALPHA, CUT_KEY, CUT_PLAIN, CUT_RESULTS };
static const char *const cut_names[CUT_RESULTS] = {
    "applied", "off", "ratio", "shader", "unnamed", "player", "vertices", "target",
    "depth", "test", "blend", "texture", "smooth", "alpha", "key", "plain" };
static struct {
    uint64_t results[CUT_RESULTS];
    uint64_t modes[CUT_MODES];              /* applied ones */
    uint64_t contours;                      /* of them, with the new outlines */
    uint64_t players_live;                  /* of the results, outside replays and scenes */
    unsigned variants;
} cut_count;

/* By the draw's ordinary program, outline and mode. */
typedef struct {
    uint32_t shader[CUT_PROGRAMS];
    uint8_t tried[CUT_MODES], refused[CUT_MODES];
} CutVariant;
static CutVariant cut_variants[MAX_SHADERS + 1][CUT_OUTLINES];
/* Kinds of draws to print: those that can be improved, and the others. */
enum { CUT_SHADER_RESERVE = 256, CUT_KINDS = 32 };
static int cut_optional;                    /* the pipeline being made has an ordinary substitute */
static VkPipeline cut_first, cut_rest;      /* of a mesh that is drawn twice; cut_rest is 0 otherwise */
static int cut_half(void);

static int cut_setting(void)
{
    static int setting = -1;
    if (setting < 0) {
        const char *e = getenv("RECOMP_CUTOUT_AA");
        setting = e && !strcmp(e, "0") ? 0 : e && !strcmp(e, "2") ? 2 : e && !strcmp(e, "3") ? 3 : 1;
    }
    return setting;
}

/* Whether the alpha that is tested is the alpha of texture 0, alone or times
 * a factor. Otherwise a transparent texel says nothing about the test. */
static int cut_alpha_from_texture(const NV2ACombinerState *st, PcMaterialProgram program)
{
    switch (program) {
    case PC_MAT_TEXTURE_LIGHT: case PC_MAT_TEXTURE_DIFFUSE: case PC_MAT_TEXTURE_TINT:
    case PC_MAT_CHANNEL_MIX: case PC_MAT_ENVIRONMENT_MASK: case PC_MAT_COURT:
        return 1;
    default:
        return st->explicit_nv2a && st->final_input[6].reg == NV2A_REG_T0
            && st->final_input[6].mapping == NV2A_MAP_UNSIGNED_IDENTITY;
    }
}

/* One line for each different kind of alpha-tested draw. The kinds that can be
 * improved, players included, have their own places: menus and scores would
 * take them all. `draw` is its place in the image when it was first seen. */
static void cut_trace(unsigned result, const NV2ACombinerState *st, PcMaterialProgram program)
{
    static uint32_t seen[2][CUT_KINDS][12];
    static unsigned count[2], full[2];
    const unsigned refused = result > CUT_PLAYER;
    const VkTex *t = vk.tex[0];
    const uint32_t now[12] = {
        result, (uint32_t)program, st ? st->texture_program : 0,
        vk.rs[D3DRS_ALPHAFUNC], vk.rs[D3DRS_ALPHAREF] & 0xFF, vk.rs[D3DRS_ALPHABLENDENABLE] != 0,
        (vk.rs[D3DRS_ZENABLE] != 0) | (vk.rs[D3DRS_ZWRITEENABLE] != 0) << 1, vk.rs[D3DRS_ZFUNC],
        t ? (uint32_t)t->format : 0, t ? t->width << 16 | t->height : 0, vk.tss[0][16],
        st ? (uint32_t)st->final_input[6].reg : 0 };
    for (unsigned i = 0; i < count[refused]; ++i)
        if (!memcmp(seen[refused][i], now, sizeof now)) return;
    if (count[refused] == CUT_KINDS) {
        if (!full[refused]++)
            fprintf(stderr, "  [CUTOUT-KIND] more than %d %s kinds, the rest are only counted\n",
                    CUT_KINDS, refused ? "refused" : "eligible");
        return;
    }
    memcpy(seen[refused][count[refused]++], now, sizeof now);
    fprintf(stderr, "  [CUTOUT-KIND] %s %u: result=%s material=%u stages=%05x test=%u ref=%u blend=%u z=%u zfunc=%u "
            "texture=%02x %ux%u mag=%u alpha_from=%u vertex=%08X draw=%u\n",
            refused ? "refused" : "eligible", count[refused], cut_names[result], now[1], now[2], now[3], now[4],
            now[5], now[6], now[7], now[8], now[9] >> 16, now[9] & 0xFFFFu, now[10], now[11],
            vk.last_prog ? vk.last_prog->hash : 0, (unsigned)gpu_work.draws);
}

/* What this draw is, from its state alone. `ordinary` means its own pixel
 * program over its own vertices. CUT_APPLIED: it can be improved, in `mode`. */
static unsigned cut_check(VkPrimitiveTopology topo, int ordinary, const NV2ACombinerState *st,
                          PcMaterialProgram program, unsigned *mode)
{
    const DWORD test = vk.rs[D3DRS_ALPHAFUNC], ref = vk.rs[D3DRS_ALPHAREF] & 0xFF;
    const VkTex *t = vk.tex[0];

    if (!ordinary || !st || (topo != VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST
                             && topo != VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP
                             && topo != VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN)) return CUT_VERTICES;
    /* A displayed picture with one guest sample per pixel, at canvas size. */
    if (!rt_active || rt_active->depth_only || !rt_active->depth || !rt_active->displayed
        || rt_active->desc.format!=PC_TARGET_RGBA8 || rt_active->desc.columns!=1
        || rt_active->desc.width != vk.lw || rt_active->desc.height != vk.lh
        || rt_active->raster_width != vk.tw || rt_active->raster_height != vk.th) return CUT_TARGET;
    /* Objects in the scene, never the flat menus and scores. */
    if (!vk.rs[D3DRS_ZENABLE] || !vk.rs[D3DRS_ZWRITEENABLE]
        || (vk.rs[D3DRS_ZFUNC] != D3DCMP_LESS && vk.rs[D3DRS_ZFUNC] != D3DCMP_LESSEQUAL)
        || (vk.rs[D3DRS_COLORWRITEENABLE] & 7u) != 7u) return CUT_DEPTH;
    if (test != D3DCMP_GREATER && test != D3DCMP_GREATEREQUAL) return CUT_TEST;
    if (vk.rs[D3DRS_ALPHABLENDENABLE]) {
        *mode = CUT_FRINGE;
        /* Under LESS the original blends a triangle that comes twice only
         * once, but the pixels that write no depth would take both. */
        if (vk.rs[D3DRS_ZFUNC] != D3DCMP_LESSEQUAL) return CUT_DEPTH;
        return vk.rs[D3DRS_SRCBLEND] == D3DBLEND_SRCALPHA && vk.rs[D3DRS_DESTBLEND] == D3DBLEND_INVSRCALPHA
            && vk.rs[D3DRS_BLENDOP] == 1 ? CUT_APPLIED : CUT_BLEND;
    }
    *mode = CUT_COVER;
    if (ref < 64 || ref > 192) return CUT_TEST;
    if ((st->texture_program & 31u) != 1u || (st->texture_control[0] & 3u) || !st->texture_info[0].valid
        || !t || !t->img || t->cube || t->borrowed || t->sprite_view || vk.tss[0][16] == 1) return CUT_TEXTURE;
    /* The ramp of the other formats is their own soft alpha. */
    if (t->format != D3DFMT_DXT1) return CUT_SMOOTH;
    return cut_alpha_from_texture(st, program) ? CUT_APPLIED : CUT_ALPHA;
}

/* Whether the outline of an eligible draw can be made again: texture 0 is
 * read with a filter and its alpha is what is tested. CUT_COVER already asks
 * for that. A player's hair comes here only with setting 2. */
static int cut_outline(const NV2ACombinerState *st, PcMaterialProgram program, unsigned mode)
{
    const VkTex *t = vk.tex[0];
    if (cut_setting() == 3) return CUT_FILTERED;
    if (mode == CUT_COVER) return CUT_CONTOUR;
    return (st->texture_program & 31u) == 1u && !(st->texture_control[0] & 3u) && st->texture_info[0].valid
        && t && t->img && !t->cube && !t->borrowed && !t->sprite_view && vk.tss[0][16] != 1
        && (t->format == D3DFMT_DXT3 || t->format == D3DFMT_DXT5)
        && cut_alpha_from_texture(st, program) ? CUT_CONTOUR : CUT_FILTERED;
}

/* The pattern of the four canvas pixels of an output pixel. */
#define CUT_ORDER \
    "    uint2 corner = (uint2)input.pos.xy & 1u;\n" \
    "    float order = (float)(corner.x == corner.y ? corner.x : 2u + corner.y);\n"

/* Texture 0 at `at`, in texels, averaged along the edge that passes there:
 * its alpha, and its color without the transparent part. The direction comes
 * from the slopes between the 4x4 texels around the point, weighted so that
 * nothing jumps when the 4x4 move on. Where they show no single direction, as
 * at a corner or a lone texel, the average gets as short as needed. Without
 * any slope it is the filtered texture. `keyed`: transparent texels are black,
 * so the filtered color already contains the alpha. Four gathers and four
 * reads, always of the largest level. */
#define CUT_TAP(place) \
    "    s = tex0.SampleLevel(samp0, (at + " place " * along) / size, 0.0);\n" \
    "    sum += float4(keyed ? s.rgb : s.rgb * s.a, s.a);\n"
#define CUT_FIELD \
    "float3 cut_slopes(float4 up, float4 low, float3 weight) {\n" \
    "    float3 over = 0.5 * (up.yzw - up.xyz + low.yzw - low.xyz);\n" \
    "    float3 down = 0.5 * (low.xyz - up.xyz + low.yzw - up.yzw);\n" \
    "    return float3(dot(weight, over * over), dot(weight, down * down), dot(weight, over * down));\n" \
    "}\n" \
    "float4 cut_contour(float2 at, float2 size, bool keyed) {\n" \
    "    float2 cell = floor(at - 0.5);\n" \
    "    float2 f = at - 0.5 - cell;\n" \
    "    float4 a = tex0.GatherAlpha(samp0, cell / size);\n" \
    "    float4 b = tex0.GatherAlpha(samp0, float2(cell.x + 2.0, cell.y) / size);\n" \
    "    float4 c = tex0.GatherAlpha(samp0, float2(cell.x, cell.y + 2.0) / size);\n" \
    "    float4 d = tex0.GatherAlpha(samp0, (cell + 2.0) / size);\n" \
    "    float4 r0 = float4(a.w, a.z, b.w, b.z);\n" \
    "    float4 r1 = float4(a.x, a.y, b.x, b.y);\n" \
    "    float4 r2 = float4(c.w, c.z, d.w, d.z);\n" \
    "    float4 r3 = float4(c.x, c.y, d.x, d.y);\n" \
    "    float3 wx = float3(-0.5, 0.5, 1.5) - f.x;\n" \
    "    float3 wy = float3(-0.5, 0.5, 1.5) - f.y;\n" \
    "    wx = 1.0 - wx * wx / 2.25; wx = wx * wx;\n" \
    "    wy = 1.0 - wy * wy / 2.25; wy = wy * wy;\n" \
    "    float3 slope = wy.x * cut_slopes(r0, r1, wx) + wy.y * cut_slopes(r1, r2, wx) + wy.z * cut_slopes(r2, r3, wx);\n" \
    "    float4 s;\n" \
    "    if (slope.x + slope.y < 0.000001) {\n" \
    "        s = tex0.SampleLevel(samp0, at / size, 0.0);\n" \
    "        return float4(keyed ? saturate(s.rgb / max(s.a, 0.0001)) : s.rgb, s.a);\n" \
    "    }\n" \
    /* Twice the angle of the edge; the length is 1 for a single direction. */ \
    "    float2 turn = float2(slope.y - slope.x, -2.0 * slope.z) / (slope.x + slope.y + 0.02);\n" \
    "    float single = length(turn);\n" \
    "    float2 along = turn.x >= 0.0 ? float2(single + turn.x, turn.y) : float2(turn.y, single - turn.x);\n" \
    "    along = along * (2.0 * single / max(length(along), 0.000001));\n" \
    "    float4 sum = float4(0, 0, 0, 0);\n" \
    CUT_TAP("-0.75") CUT_TAP("-0.25") CUT_TAP("0.25") CUT_TAP("0.75") \
    "    return float4(saturate(sum.rgb / max(sum.a, 0.0001)), 0.25 * sum.a);\n" \
    "}\n"

/* `enlarged` is 0 up to one texel for each canvas pixel and 1 from 3/4. */
#define CUT_SCALE(uv) \
    "    uint wide, high;\n" \
    "    tex0.GetDimensions(wide, high);\n" \
    "    float2 texels = float2(wide, high);\n" \
    "    float2 at = " uv " * texels;\n" \
    "    float2 right = ddx(at);\n" \
    "    float2 down = ddy(at);\n" \
    "    float enlarged = saturate(4.0 - 4.0 * max(length(right), length(down)));\n"

#define CUT_READ_COVER(name) \
    CUT_ORDER \
    "    float cover = " name ".a;\n" \
    "    float margin = cover - (0.25 + order / 6.0);\n" \
    "    " name " = cover > 0.0 ? float4(saturate(" name ".rgb / cover), 1.0) : float4(0, 0, 0, 0);\n"
/* Most texels have four equal neighbors: one gather more than before. */
#define CUT_READ_COVER_CONTOUR(name, uv) \
    CUT_READ_COVER(name) CUT_SCALE(uv) \
    "    if (enlarged > 0.0) {\n" \
    "        at += (0.25 - 0.5 * (float)corner.y) * right + (0.5 * (float)corner.x - 0.25) * down;\n" \
    "        float4 near4 = tex0.GatherAlpha(samp0, (floor(at - 0.5) + 1.0) / texels);\n" \
    "        float4 edge = float4(" name ".rgb, near4.x);\n" \
    "        if (any(near4 != near4.xxxx)) edge = cut_contour(at, texels, true);\n" \
    "        margin = lerp(margin, edge.a - 0.5, enlarged);\n" \
    "        " name " = float4(lerp(" name ".rgb, edge.rgb,\n" \
    "            cover > 0.0 ? enlarged * saturate(2.0 - 2.0 * cover) : 1.0), 1.0);\n" \
    "    }\n"
#define CUT_READ_FRINGE_CONTOUR(name, uv) \
    CUT_SCALE(uv) \
    "    if (enlarged > 0.0) {\n" \
    "        float4 edge = cut_contour(at, texels, false);\n" \
    "        " name " = float4(lerp(" name ".rgb, edge.rgb, enlarged * saturate(2.0 - 2.0 * " name ".a)),\n" \
    "            lerp(" name ".a, edge.a, enlarged));\n" \
    "    }\n"

/* The draw's own program changed into `which`, or NULL unless the text is
 * exactly the expected one. Each canvas pixel belongs to one of CUT_PS_SOLID
 * and CUT_PS_REST, whatever its alpha. */
static const char *cut_source(const char *text, unsigned which, int contour)
{
    static const char tail[] = "    return result;\n}\n";
    static const char entry[] = "float4 main(PS_IN input) : SV_TARGET {\n";
    static const char field[] = CUT_FIELD;
    static const char *const tests[CUT_PROGRAMS] = {
        "    if (margin <= 0.0) discard;\n",
        CUT_ORDER "    if (!(result.a * 4.0 > order + 0.5)) discard;\n",
        CUT_ORDER "    if (result.a * 4.0 > order + 0.5) discard;\n" };
    static const struct { const char *read, *cover, *cover_contour, *fringe_contour; } reads[] = {
        { "    float4 r_t0 = tex0.Sample(samp0, uv0);\n", CUT_READ_COVER("r_t0"),
          CUT_READ_COVER_CONTOUR("r_t0", "uv0"), CUT_READ_FRINGE_CONTOUR("r_t0", "uv0") },
        { "    float4 layer0 = expand_sample(tex0.Sample(samp0, input.tc0.xy/input.tc0.w),alpha_only[0]);\n",
          CUT_READ_COVER("layer0"), CUT_READ_COVER_CONTOUR("layer0", "(input.tc0.xy/input.tc0.w)"),
          CUT_READ_FRINGE_CONTOUR("layer0", "(input.tc0.xy/input.tc0.w)") } };
    static char out[40 * 1024];
    const char *end = strstr(text, tail), *top = strstr(text, entry), *read = NULL, *add = "";
    size_t before = 0, head = 0;

    if (!end || end[sizeof tail - 1] || !strstr(text, "float4 pos")) return NULL;
    if (which == CUT_PS_COVER || contour) {
        for (unsigned i = 0; i < 2 && !read; ++i)
            if ((read = strstr(text, reads[i].read)) != NULL) {
                before = (size_t)(read - text) + strlen(reads[i].read);
                add = which != CUT_PS_COVER ? reads[i].fringe_contour
                    : contour ? reads[i].cover_contour : reads[i].cover;
            }
        if (!read || read > end) return NULL;
        /* The function needs the texture declared above it. */
        if (contour) {
            if (!top || top > read) return NULL;
            head = (size_t)(top - text);
        }
    }
    const int n = snprintf(out, sizeof out, "%.*s%s%.*s%s%.*s%s%s", (int)head, text, contour ? field : "",
                           (int)(before - head), text + head, add,
                           (int)((size_t)(end - text) - before), text + before,
                           tests[which], tail);
    return n > 0 && (size_t)n < sizeof out ? out : NULL;
}

/* Makes the programs of one outline once. Zero if they cannot be used. */
static int cut_make(CutVariant *v, const NV2ACombinerState *st, PcMaterialProgram program, unsigned mode, int contour)
{
    const unsigned first = mode == CUT_COVER ? CUT_PS_COVER : CUT_PS_SOLID;
    const unsigned last = mode == CUT_COVER ? CUT_PS_COVER : CUT_PS_REST;
    /* The title's own programs come first. */
    if (!v->tried[mode] && vk.shader_n + CUT_SHADER_RESERVE < MAX_SHADERS) {
        static char hlsl[32768];
        const char *text = pc_surface_shader(st, program);
        v->tried[mode] = 1;
        if (!text || vk.surface_rejected[program])
            text = fragment_source(d3d8_combiners_nv2a_state(), hlsl, (int)sizeof hlsl) < 0
                ? NULL : hlsl;
        for (unsigned i = first; text && i <= last; ++i) {
            const char *changed = cut_source(text, i, contour);
            if (changed) v->shader[i] = shader_make(changed, 0, "ps_cutout");
            cut_count.variants += v->shader[i] != 0;
        }
    }
    return v->shader[first] && v->shader[last] && !v->refused[mode];
}

/* The programs to use in place of `ps`, or NULL to keep it. bind_draw counts
 * the result once it knows whether the pipelines could be made. If the new
 * outlines cannot be had, the program without them is the next choice. */
static CutVariant *cut_choose(uint32_t ps, VkPrimitiveTopology topo, int ordinary, unsigned *result, unsigned *mode)
{
    PcMaterialProgram program = PC_MAT_DYNAMIC;
    const NV2ACombinerState *st = d3d8_combiners_binding(&program);

    *mode = CUT_COVER;
    if (!vk.rs[D3DRS_ALPHATESTENABLE] || !vk.rs[D3DRS_ALPHAFUNC] || vk.rs[D3DRS_ALPHAFUNC] == D3DCMP_ALWAYS) {
        *result = st && st->texture_control[0] & 3u ? CUT_KEY : CUT_PLAIN;
        return NULL;
    }
    *result = cut_check(topo, ordinary, st, program, mode);
    if (*result == CUT_APPLIED) {
        if (draws_body() && cut_setting() != 2) *result = CUT_PLAYER;
        else if (!names_bodies() && cut_setting() != 2) *result = CUT_UNNAMED;
        else if (!cut_setting()) *result = CUT_OFF;
        else if (!cut_half()) *result = CUT_RATIO;
    }
    cut_trace(*result, st, program);
    if (*result != CUT_APPLIED) return NULL;

    for (int contour = cut_outline(st, program, *mode); contour >= CUT_FILTERED; --contour) {
        CutVariant *v = &cut_variants[ps][contour];
        if (cut_make(v, st, program, *mode, contour)) return v;
        if (vk.device_failed) break;
    }
    *result = CUT_SHADER;
    return NULL;
}

/* Report on doubling, on the first interval with a decision and at exit.
 * An intro may account for most alpha tests before the first eligible draw.
 * `eligible` draws can be improved,
 * whatever happened to them. `contour` counts the applied ones whose program
 * has the new outlines; whether a texture is enlarged is decided in it. The
 * other names are the reason each remaining alpha-tested draw was left as it
 * is; "key" and "plain" have no alpha test. "player" counts only draws that
 * would have been changed, and players_live those of them outside replays and
 * scenes. "unnamed" counts the ones that
 * would have been changed if anything told whether they are a player's. */
static void cut_line(int final)
{
    static uint64_t next_draws = 1, last_tested, last_eligible, last_applied;
    const uint64_t *n = cut_count.results;
    uint64_t tested = 0;
    for (unsigned i = 0; i < CUT_KEY; ++i) tested += n[i];
    const uint64_t eligible = n[CUT_APPLIED] + n[CUT_OFF] + n[CUT_RATIO] + n[CUT_SHADER];
    if (tested >= next_draws || (final && tested != last_tested) ||
        (eligible && !last_eligible) || (n[CUT_APPLIED] && !last_applied)) {
        last_tested = tested;
        last_eligible = eligible;
        last_applied = n[CUT_APPLIED];
        next_draws = tested * 2u;
        fprintf(stderr, "  [CUTOUT-AA] setting=%d tested=%llu eligible=%llu cover=%llu fringe=%llu "
                "contour=%llu variants=%u players_live=%llu",
                cut_setting(), (unsigned long long)tested,
                (unsigned long long)eligible,
                (unsigned long long)cut_count.modes[CUT_COVER], (unsigned long long)cut_count.modes[CUT_FRINGE],
                (unsigned long long)cut_count.contours, cut_count.variants,
                (unsigned long long)cut_count.players_live);
        for (unsigned i = 0; i < CUT_RESULTS; ++i)
            fprintf(stderr, " %s=%llu", cut_names[i], (unsigned long long)n[i]);
        fputc('\n', stderr);
    }
}

/* ── Pipelines ─────────────────────────────────────────────────────────── */

static VkBlendFactor blend_factor(DWORD b)
{
    switch (b) {
    case D3DBLEND_ZERO:             return VK_BLEND_FACTOR_ZERO;
    case D3DBLEND_ONE:              return VK_BLEND_FACTOR_ONE;
    case D3DBLEND_SRCCOLOR:         return VK_BLEND_FACTOR_SRC_COLOR;
    case D3DBLEND_INVSRCCOLOR:      return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case D3DBLEND_SRCALPHA:         return VK_BLEND_FACTOR_SRC_ALPHA;
    case D3DBLEND_INVSRCALPHA:      return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case D3DBLEND_DESTALPHA:        return VK_BLEND_FACTOR_DST_ALPHA;
    case D3DBLEND_INVDESTALPHA:     return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case D3DBLEND_DESTCOLOR:        return VK_BLEND_FACTOR_DST_COLOR;
    case D3DBLEND_INVDESTCOLOR:     return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case D3DBLEND_SRCALPHASAT:      return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    case D3DBLEND_CONSTANTCOLOR:    return VK_BLEND_FACTOR_CONSTANT_COLOR;
    case D3DBLEND_INVCONSTANTCOLOR: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
    case D3DBLEND_CONSTANTALPHA:    return VK_BLEND_FACTOR_CONSTANT_ALPHA;
    case D3DBLEND_INVCONSTANTALPHA: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA;
    default:                        return VK_BLEND_FACTOR_ONE;
    }
}

/* The alpha half of a factor: the colour-named ones read alpha there. */
static VkBlendFactor blend_factor_alpha(DWORD b)
{
    switch (b) {
    case D3DBLEND_SRCALPHASAT: return VK_BLEND_FACTOR_ONE;
    default:                   return blend_factor(b);
    }
}

static VkBlendOp blend_op(DWORD op)
{
    switch (op) {
    case 2:  return VK_BLEND_OP_SUBTRACT;
    case 3:  return VK_BLEND_OP_REVERSE_SUBTRACT;
    case 4:  return VK_BLEND_OP_MIN;
    case 5:  return VK_BLEND_OP_MAX;
    default: return VK_BLEND_OP_ADD;
    }
}

static VkCompareOp compare_op(DWORD f)
{
    switch (f) {
    case D3DCMP_NEVER:        return VK_COMPARE_OP_NEVER;
    case D3DCMP_LESS:         return VK_COMPARE_OP_LESS;
    case D3DCMP_EQUAL:        return VK_COMPARE_OP_EQUAL;
    case D3DCMP_LESSEQUAL:    return VK_COMPARE_OP_LESS_OR_EQUAL;
    case D3DCMP_GREATER:      return VK_COMPARE_OP_GREATER;
    case D3DCMP_NOTEQUAL:     return VK_COMPARE_OP_NOT_EQUAL;
    case D3DCMP_GREATEREQUAL: return VK_COMPARE_OP_GREATER_OR_EQUAL;
    default:                  return VK_COMPARE_OP_ALWAYS;
    }
}

static VkStencilOp stencil_op(DWORD op)
{
    switch (op) {
    case 2:  return VK_STENCIL_OP_ZERO;
    case 3:  return VK_STENCIL_OP_REPLACE;
    case 4:  return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
    case 5:  return VK_STENCIL_OP_DECREMENT_AND_CLAMP;
    case 6:  return VK_STENCIL_OP_INVERT;
    case 7:  return VK_STENCIL_OP_INCREMENT_AND_WRAP;
    case 8:  return VK_STENCIL_OP_DECREMENT_AND_WRAP;
    default: return VK_STENCIL_OP_KEEP;
    }
}

/* Shutdown can take its final snapshot on the host while the executor is
 * still assembling a draw. Serialize access to the driver cache only at
 * pipeline creation and snapshot time. The writer never calls Vulkan. */
static pthread_mutex_t cache_lock = PTHREAD_MUTEX_INITIALIZER;
static int cache_online, cache_closed;
static unsigned cache_failures;
/* Taken on the calling thread, not the disk writes. Shutdown can take the last
 * one while the executor prints these totals, so both are atomic. */
static atomic_uint cache_snapshots;
static _Atomic uint64_t cache_snapshot_us;

/* With cache_lock held. */
static void cache_grew(void)
{
    cache_failures = 0;
    vk.pcache_new++;
    vk.pcache_last_new = GetTickCount64();
}

static VkResult create_cached_pipeline(const VkGraphicsPipelineCreateInfo *ci, VkPipeline *pipe)
{
    const uint64_t t0 = usec_now();
    pthread_mutex_lock(&cache_lock);
    VkPipelineCache cache = cache_closed ? VK_NULL_HANDLE : vk.pcache;
    VkResult result = vkCreateGraphicsPipelines(vk.dev, cache, 1, ci, NULL, pipe);
    if (cache && result == VK_SUCCESS) cache_grew();
    pthread_mutex_unlock(&cache_lock);
    gpu_build_us += usec_now() - t0;
    return result;
}

/* The same on a helper. The driver synchronizes the cache object itself, so
 * several are created at once; shutdown waits for the helpers before it takes
 * the final snapshot. */
static VkResult create_helped_pipeline(const VkGraphicsPipelineCreateInfo *ci, VkPipeline *pipe)
{
    pthread_mutex_lock(&cache_lock);
    VkPipelineCache cache = cache_closed ? VK_NULL_HANDLE : vk.pcache;
    pthread_mutex_unlock(&cache_lock);
    VkResult result = vkCreateGraphicsPipelines(vk.dev, cache, 1, ci, NULL, pipe);
    if (cache && result == VK_SUCCESS) {
        pthread_mutex_lock(&cache_lock);
        cache_grew();
        pthread_mutex_unlock(&cache_lock);
    }
    return result;
}

/* Reads nothing that a draw changes: helpers use it too. */
static VkResult pipeline_create(const PipeKey *k, VkRenderPass pass,
                                VkResult (*create)(const VkGraphicsPipelineCreateInfo *, VkPipeline *),
                                VkPipeline *pipe)
{
    VkGraphicsPipelineCreateInfo ci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    VkPipelineShaderStageCreateInfo st[2];
    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkPipelineViewportStateCreateInfo vps = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkPipelineDepthStencilStateCreateInfo ds = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkPipelineDynamicStateCreateInfo dy = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkPipelineColorBlendAttachmentState att;
    VkVertexInputBindingDescription bind;
    VkVertexInputAttributeDescription attr[16];
    static const VkDynamicState dyn[] = {
        VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_BLEND_CONSTANTS,
        VK_DYNAMIC_STATE_STENCIL_REFERENCE, VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK,
        VK_DYNAMIC_STATE_STENCIL_WRITE_MASK, VK_DYNAMIC_STATE_DEPTH_BIAS,
    };
    uint32_t n = 0, a;

    *pipe = VK_NULL_HANDLE;
    memset(st, 0, sizeof st);
    st[0].sType = st[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    st[0].module = vk.shaders[k->vs - 1];
    st[0].pName = "main";
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    st[1].module = vk.shaders[k->ps - 1];
    st[1].pName = "main";

    memset(&bind, 0, sizeof bind);
    memset(attr, 0, sizeof attr);
    bind.inputRate = k->instanced ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX;
    if (k->layout == 0) {
        bind.stride = 32;
        attr[0].location = 0; attr[0].format = VK_FORMAT_R32G32B32A32_SFLOAT; attr[0].offset = 0;
        attr[1].location = 1; attr[1].format = VK_FORMAT_B8G8R8A8_UNORM;      attr[1].offset = 16;
        attr[2].location = 2; attr[2].format = VK_FORMAT_R32G32_SFLOAT;       attr[2].offset = 20;
        attr[3].location = 3; attr[3].format = VK_FORMAT_R32_SFLOAT; attr[3].offset = 28;
        n = 4;
    } else {
        bind.stride = (uint32_t)k->layout * 16;
        for (a = 0; a < k->layout; a++) {
            attr[a].location = a;
            attr[a].format = VK_FORMAT_R32G32B32A32_SFLOAT;
            attr[a].offset = a * 16;
        }
        n = k->layout;
    }
    vi.vertexBindingDescriptionCount = 1;
    vi.pVertexBindingDescriptions = &bind;
    vi.vertexAttributeDescriptionCount = n;
    vi.pVertexAttributeDescriptions = attr;
    if (match_vk.enabled)
        return match_pipeline(k, st, &vi, create, pipe);

    ia.topology = (VkPrimitiveTopology)k->topology;
    vps.viewportCount = 1;
    vps.scissorCount = 1;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.depthBiasEnable = k->polygon_offset;
    rs.cullMode = k->cull==D3DCULL_CW ? VK_CULL_MODE_FRONT_BIT
                : k->cull==D3DCULL_CCW ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_CLOCKWISE;
    rs.lineWidth = 1.0f;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    ds.depthTestEnable = k->ztest;
    ds.depthWriteEnable = k->ztest && k->zwrite;
    ds.depthCompareOp = compare_op(k->zfunc);
    ds.stencilTestEnable = k->stencil;
    ds.front.failOp = stencil_op(k->sfail);
    ds.front.depthFailOp = stencil_op(k->szfail);
    ds.front.passOp = stencil_op(k->spass);
    ds.front.compareOp = compare_op(k->sfunc);
    ds.back = ds.front;

    memset(&att, 0, sizeof att);
    att.blendEnable = k->blend;
    att.srcColorBlendFactor = blend_factor(k->src);
    att.dstColorBlendFactor = blend_factor(k->dst);
    att.srcAlphaBlendFactor = blend_factor_alpha(k->src);
    att.dstAlphaBlendFactor = blend_factor_alpha(k->dst);
    att.colorBlendOp = att.alphaBlendOp = blend_op(k->op);
    /* D3DCOLORWRITEENABLE: red 1, green 2, blue 4, alpha 8 -- Vulkan's bits. */
    att.colorWriteMask = k->cw & 0xF;
    /* bind_draw names no color format for a target without color. */
    cb.attachmentCount = k->color_format == VK_FORMAT_UNDEFINED ? 0 : 1;
    cb.pAttachments = cb.attachmentCount ? &att : NULL;
    dy.dynamicStateCount = sizeof dyn / sizeof dyn[0];
    dy.pDynamicStates = dyn;

    ci.stageCount = 2;
    ci.pStages = st;
    ci.pVertexInputState = &vi;
    ci.pInputAssemblyState = &ia;
    ci.pViewportState = &vps;
    ci.pRasterizationState = &rs;
    ci.pMultisampleState = &ms;
    ci.pDepthStencilState = &ds;
    ci.pColorBlendState = &cb;
    ci.pDynamicState = &dy;
    ci.layout = vk.pl;
    ci.renderPass = pass;
    return create ? create(&ci, pipe) : vkCreateGraphicsPipelines(vk.dev, VK_NULL_HANDLE, 1, &ci, NULL, pipe);
}

static VkPipeline pipeline_make_for(const PipeKey *k, VkRenderPass pass)
{
    VkPipeline pipe = VK_NULL_HANDLE;
    const uint64_t t0 = usec_now();
    VkResult status=pipeline_create(k, pass, create_cached_pipeline, &pipe);
    if ((status==VK_ERROR_OUT_OF_HOST_MEMORY || status==VK_ERROR_OUT_OF_DEVICE_MEMORY) &&
        !vk.pipelines.retried && !cut_optional) {
        /* Keep the original shaders, render pass and material. Drop only
         * idle pipelines, and avoid growing the driver cache on retry.
         * Limit allocation pressure to one retry per submission. */
        vk.pipelines.retried=1;
        size_t prior=vk.pipelines.count;
        const uint64_t again=usec_now();
        pc_pipeline_trim_idle(&vk.pipelines,prior>128 ? prior-128 : 0,pipeline_drop);
        status=pipeline_create(k, pass, NULL, &pipe);
        gpu_build_us+=usec_now()-again;
        static unsigned attempts;
        if(attempts++<4) LOG("pipeline memory retry: released %zu idle, result %d",
                            prior-vk.pipelines.count,(int)status);
    }
    if (status != VK_SUCCESS) {
        static int told;
        if (told++ < 6)
            LOG("pipeline creation failed (%d, vs %u ps %u)",(int)status,k->vs,k->ps);
        if(status==VK_ERROR_DEVICE_LOST) device_ok(status,"create drawing pipeline");
        return VK_NULL_HANDLE;
    }
    vk.pipes_us += usec_now() - t0;
    vk.pipes_made++;
    return pipe;
}

static void pipe_job_run(HelpJob *job)
{
    PipeJob *j = (PipeJob *)job;
    if (j->shader && !help_wait(&j->shader->job)) return;
    const uint64_t t0 = usec_now();
    if (vk.shaders[j->key.ps - 1])
        j->status = pipeline_create(&j->key, j->pass, create_helped_pipeline, &j->pipe);
    j->us = usec_now() - t0;
}

/* While a pipeline is being made, the address of its job stands for it. That
 * is only ever seen by bind_draw and the list of held-back commands. */
static PipeJob *pipe_pending(VkPipeline pipe)
{
    const uintptr_t at = (uintptr_t)pipe - (uintptr_t)pipe_jobs;
    return pipe && at < sizeof pipe_jobs ? &pipe_jobs[at / sizeof *pipe_jobs] : NULL;
}

#include "pc_match_prepare.inc"

static VkPipeline pipeline_make(const PipeKey *k)
{
    if (match_vk.enabled) pc_remember(k);
    const VkRenderPass pass = rt_active ? rt_active->pass : vk.pass;
    ShaderJob *shader = NULL;

    for (unsigned i = 0; i < shader_jobs_n; ++i)
        if (shader_jobs[i].id == k->ps) shader = &shader_jobs[i];
    int here = pipe_jobs_n == PIPE_JOBS || !help_available();
    for (unsigned i = 0; i < pipes_refused_n && !here; ++i) here = !memcmp(&pipes_refused[i], k, sizeof *k);
    if (here) {
        if (shader && !help_wait(&shader->job)) return VK_NULL_HANDLE;
        return vk.shaders[k->ps - 1] ? pipeline_make_for(k, pass) : VK_NULL_HANDLE;
    }
    PipeJob *j = &pipe_jobs[pipe_jobs_n++];
    memset(j, 0, sizeof *j);
    j->job.run = pipe_job_run;
    j->key = *k;
    j->pass = pass;
    j->shader = shader;
    j->optional = cut_optional;
    j->status = VK_ERROR_UNKNOWN;
    held.active = 1;
    kept.broken = "new pipeline";       /* names pipelines that do not exist yet */
    help_add(&j->job);
    return (VkPipeline)(uintptr_t)j;
}

static VkPipeline pipeline_get(const PipeKey *k)
{
    if (!match_vk.enabled) return pc_pipeline_get(&vk.pipelines,k,pipeline_make);
    const PipeKey immutable = match_static_key(*k);
    return pc_pipeline_get(&vk.pipelines, &immutable, pipeline_make);
}

static VkRenderPass held_pass;
static VkPipeline pipeline_make_held(const PipeKey *k) { return pipeline_make_for(k, held_pass); }

/* What a recorded pipeline command binds, VK_NULL_HANDLE to leave its draw out.
 * A finished job keeps its result until its place is used again, so this also
 * holds for a command recorded directly after an early release. */
static VkPipeline held_pipeline(const HeldPipeline *p)
{
    const PipeJob *job = pipe_pending(p->pipe), *other = pipe_pending(p->other);
    const VkPipeline pipe = job ? job->pipe : p->pipe;
    if (pipe && (!p->other || !other || other->pipe)) return pipe;
    if (p->second || !p->pass || vk.device_failed) return VK_NULL_HANDLE;
    PipeKey k = p->ordinary;
    if (!vk.shaders[k.ps - 1]) k.ps = p->plain;
    if (!k.ps) return VK_NULL_HANDLE;
    held_pass = p->pass;
    if (match_vk.enabled) k = match_static_key(k);
    return pc_pipeline_get(&vk.pipelines, &k, pipeline_make_held);
}

/* Shutdown came first: nothing is submitted any more, and helpers may still
 * use the jobs and their memory. */
static void recording_abandon(void)
{
    held.active = 0;
    held.count = 0;
    vk.ready = vk.frame_open = 0;
    vk.device_failed = 1;
}

/* The next draw of its kind makes the shader again on the executor, with the
 * substitutes that belong there. Nothing may go on naming this id. */
static void shader_job_failed(ShaderJob *j)
{
    static unsigned told;
    if (told++ < 6)
        LOG("%s could not be made by a helper (%d) %s", j->name, (int)j->status, j->message);
    if (j->status == VK_ERROR_DEVICE_LOST) device_ok(j->status, "create shader module");
    j->seen->id = 0;
    j->seen->in_place = 1;
    for (unsigned i = 0; i < COMB_SLOTS; ++i)
        if (vk.combs[i].shader == j->id) vk.combs[i].size = vk.combs[i].shader = 0;
    for (unsigned i = 0; i <= MAX_SHADERS; ++i)
        for (unsigned o = 0; o < CUT_OUTLINES; ++o)
            for (unsigned p = 0; p < CUT_PROGRAMS; ++p)
                if (cut_variants[i][o].shader[p] == j->id) {
                    cut_variants[i][o].shader[p] = 0;
                    cut_count.variants--;
                }
}

/* Made again here, or left to the substitute of each of its draws. */
static void pipe_job_failed(PipeJob *j)
{
    if (j->status == VK_ERROR_DEVICE_LOST) device_ok(j->status, "create drawing pipeline");
    if (vk.device_failed || !vk.shaders[j->key.ps - 1]) return;
    const int optional = cut_optional;
    cut_optional = j->optional;
    j->pipe = pipeline_make_for(&j->key, j->pass);
    cut_optional = optional;
    if (!j->pipe && pipes_refused_n < PIPES_REFUSED) pipes_refused[pipes_refused_n++] = j->key;
    static unsigned told;
    if (told++ < 6)
        LOG("a helper could not make a pipeline (%d), %s", (int)j->status,
            j->pipe ? "made on the drawing thread" : j->optional ? "the ordinary edges are used" : "refused again");
    static int off;
    if (pipes_refused_n == PIPES_REFUSED && !off++)
        LOG("%u pipelines refused on helpers: all are made on the drawing thread from now on", pipes_refused_n);
}

/* Wait for what the held-back commands need and record them. */
static void draws_release(void)
{
    const uint64_t t0 = usec_now();

    if (!held.active) return;
    for (unsigned i = 0; i < shader_jobs_n; ++i) {
        ShaderJob *j = &shader_jobs[i];
        if (!help_wait(&j->job)) {
            recording_abandon();
            return;
        }
        free(j->text);
        if (j->compiled) {
            vk.spv_misses++;
            vk.spv_compile_us += j->us;
        } else {
            vk.spv_hits++;
            vk.spv_load_us += j->us;
        }
        if (j->status != VK_SUCCESS) shader_job_failed(j);
    }
    for (unsigned i = 0; i < pipe_jobs_n; ++i) {
        PipeJob *j = &pipe_jobs[i];
        if (!help_wait(&j->job)) {
            recording_abandon();
            return;
        }
        if (j->status == VK_SUCCESS) {
            vk.pipes_made++;
            vk.pipes_us += j->us;
        } else pipe_job_failed(j);
        pc_pipeline_settle(&vk.pipelines, &j->key, j->pipe);
    }
    first_use.shaders += shader_jobs_n;
    first_use.pipelines += pipe_jobs_n;
    first_use.held += (uint32_t)held.count;
    first_use.wait_us += usec_now() - t0;
    gpu_build_us += usec_now() - t0;

    held.active = 0;
    for (size_t i = 0; i < held.count && !vk.device_failed; ++i) held_record(&held.list[i]);
    held.count = 0;
    shader_jobs_n = pipe_jobs_n = 0;
    /* A pass can go on after this. It may have a job's address bound. */
    vk.bound_pipe = VK_NULL_HANDLE;
}

void pc_vk_finish_draws(void)
{
    if (vk.ready && !vk.device_failed) draws_release();
}

/* ── The cache on disk ─────────────────────────────────────────────────── */

/* The folder and seed, and the pipeline cache with what an earlier run saved
 * in it. With no folder the pipeline cache still exists, for this run only. */
static void cache_open(void)
{
    VkPipelineCacheCreateInfo ci = { VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO };
    VkPhysicalDeviceProperties props;
    const char *env = vkc_environment_dir();
    const char *dir = env ? env : s_cache_dir;
    void *data = NULL;
    size_t size = 0;

    if (!strcmp(dir, "0") || !strcmp(dir, "off"))
        dir = "";
    if (*dir && !vkc_open(dir, pc_shader_cache_seed()))
        LOG("the shader cache folder %s cannot be used; shaders are compiled every run", dir);

    vkGetPhysicalDeviceProperties(vk.phys, &props);
    memset(&vk.pcache_dev, 0, sizeof vk.pcache_dev);
    vk.pcache_dev.vendor_id = props.vendorID;
    vk.pcache_dev.device_id = props.deviceID;
    vk.expand_indices = pc_expand_mesh_indices(props.vendorID, props.deviceID);
    if (vk.expand_indices) LOG("[PC-MESH] Raphael: using ordered vertex streams");
    vk.pcache_dev.driver_version = props.driverVersion;
    memcpy(vk.pcache_dev.uuid, props.pipelineCacheUUID, 16);
    data = vkc_pipeline_load(&vk.pcache_dev, &size);
    vk.pcache_hash = data ? vkc_hash64(data, size, VKC_HASH_SEED) : 0;
    ci.initialDataSize = size;
    ci.pInitialData = data;
    if (vkCreatePipelineCache(vk.dev, &ci, NULL, &vk.pcache) != VK_SUCCESS) {
        ci.initialDataSize = 0;
        ci.pInitialData = NULL;
        if (vkCreatePipelineCache(vk.dev, &ci, NULL, &vk.pcache) != VK_SUCCESS)
            vk.pcache = VK_NULL_HANDLE;
        size = 0;
    }
    free(data);
    if (vkc_enabled())
        LOG("shader cache in %s (pipeline cache %s, %zu bytes)", dir,
            size ? "loaded" : "empty", size);
}

/* At most one snapshot is outstanding. Further pipeline creations mark
 * the next snapshot dirty without ever waiting for disk IO. The worker
 * owns every input until joined and never needs cache_lock. */
typedef struct {
    char path[1200];
    VkcDevice device;
    void *bytes;
    size_t size;
    uint64_t previous, hash;
    int ok, final;
    char match_path[1200];
    size_t match_bytes;
    PcWarmFile match;
} CacheWrite;
static CacheWrite cache_write;
static pthread_t cache_writer;
static atomic_int cache_written;
static int cache_writing;

static void *cache_write_file(void *arg)
{
    CacheWrite *job = arg;
    uint64_t t0 = usec_now();
    job->hash = vkc_hash64(job->bytes, job->size, VKC_HASH_SEED);
    job->ok = job->hash == job->previous ||
        vkc_pipeline_store_at(job->path, &job->device, job->bytes, job->size);
    free(job->bytes);
    if (job->match_bytes) {
        int stored=vkc_match_store_at(job->match_path,&job->match,job->match_bytes);
        LOG("[PC-WARM] saved=%u",stored ? job->match.count : 0);
    }
    if (job->hash != job->previous)
        LOG("pipeline cache %s (%s): %zu bytes in %.1f ms",
            job->ok ? "written" : "not written", job->final ? "exit" : "idle",
            job->size, (double)(usec_now() - t0) / 1000.0);
    atomic_store_explicit(&cache_written, 1, memory_order_release);
    return NULL;
}

/* A zero deadline is a nonblocking poll on the executor. On shutdown the
 * worker may outlive this call. Its static job cannot be reused until joined. */
static int cache_reap(ULONGLONG deadline)
{
    if (!cache_writing) return 1;
    while (!atomic_load_explicit(&cache_written, memory_order_acquire)) {
        if (!deadline || GetTickCount64() >= deadline) return 0;
        Sleep(1);
    }
    if (pthread_join(cache_writer, NULL)) return 0;
    cache_writing = 0;
    if (cache_write.ok) {
        vk.pcache_hash = cache_write.hash;
        cache_failures = 0;
    } else if (!vk.pcache_new) {
        /* A newer pipeline already started a fresh retry budget. */
        ++cache_failures;
        vk.pcache_new = 1;
    }
    return 1;
}

static void cache_snapshot(int final)
{
    CacheWrite *job = &cache_write;
    if (cache_writing || !vk.pcache_new || atomic_load(&cache_device_failed))
        return;
    const uint64_t t0 = usec_now();
    atomic_fetch_add_explicit(&cache_snapshots, 1, memory_order_relaxed);
    job->size = 0;
    if (!vkc_pipeline_path(job->path, sizeof job->path) ||
        vkGetPipelineCacheData(vk.dev, vk.pcache, &job->size, NULL) != VK_SUCCESS || !job->size)
        goto failed;
    job->size += job->size / 4 + 65536;     /* helpers can add to it meanwhile */
    job->bytes = malloc(job->size);
    if (!job->bytes) goto failed;
    const VkResult copied = vkGetPipelineCacheData(vk.dev, vk.pcache, &job->size, job->bytes);
    if (copied != VK_SUCCESS) {
        free(job->bytes);
        if (copied != VK_INCOMPLETE) goto failed;
        /* It grew even more. Not a failure: another try after the next pause. */
        vk.pcache_last_new = GetTickCount64();
        return;
    }
    job->device = vk.pcache_dev;
    job->previous = vk.pcache_hash;
    job->final = final;
    job->match_bytes=vkc_match_path(job->match_path,sizeof job->match_path)
                     ? pc_snapshot(&job->match) : 0;
    atomic_store_explicit(&cache_written, 0, memory_order_relaxed);
    if (pthread_create(&cache_writer, NULL, cache_write_file, job)) {
        free(job->bytes);
        goto failed;
    }
    cache_writing = 1;
    vk.pcache_new = 0;
    atomic_fetch_add_explicit(&cache_snapshot_us, usec_now() - t0, memory_order_relaxed);
    return;
failed:
    /* Snapshot and launch failures also stop recurring work on the executor. */
    atomic_fetch_add_explicit(&cache_snapshot_us, usec_now() - t0, memory_order_relaxed);
    ++cache_failures;
}

static void cache_shutdown(void)
{
    /* Share one budget across the lock, any idle write and the final save.
     * A stalled disk must not hold the supervisor open at process exit. */
    const ULONGLONG deadline = GetTickCount64() + 2000;
    help_stop(deadline);
    if (!shutdown_lock_until(&cache_lock, deadline)) return;
    if (!cache_closed && cache_online && cache_reap(deadline) && GetTickCount64() < deadline) {
        cache_snapshot(1); /* one last attempt even after three idle failures */
        cache_reap(deadline);
        fprintf(stderr, "  [VKCACHE] shutdown: %u cache snapshots (%.1f ms)\n",
                atomic_load_explicit(&cache_snapshots, memory_order_relaxed),
                (double)atomic_load_explicit(&cache_snapshot_us, memory_order_relaxed) / 1000.0);
    }
    cache_closed = 1;
    pthread_mutex_unlock(&cache_lock);
}

static void cache_tick(ULONGLONG now)
{
    pthread_mutex_lock(&cache_lock);
    if (cache_online && !cache_closed && !pc_vk_stopping() && cache_reap(0) &&
        cache_failures < 3 && now - vk.pcache_last_new >= 3000)
        cache_snapshot(0);
    pthread_mutex_unlock(&cache_lock);
}

/* The cost of shaders and pipelines so far, when it changed. */
static void cache_perf_line(void)
{
    const unsigned snapshots = atomic_load_explicit(&cache_snapshots, memory_order_relaxed);
    uint32_t n = vk.spv_builtin + vk.spv_hits + vk.spv_misses + vk.spv_reused + vk.pipes_made
               + first_use.textures + snapshots;
    if (n == vk.perf_printed)
        return;
    vk.perf_printed = n;
    fprintf(stderr, "  [VKCACHE] shaders: %u from cache (%.1f ms), %u compiled (%.1f ms), %u reused; "
                    "pipelines: %u made (%.1f ms), %u built-in shaders, %u prepared vertex programs, "
                    "%u cache snapshots (%.1f ms); helpers: %u shaders, %u pipelines, %u textures (%.1f MiB), "
                    "%u commands held, waited %.1f ms\n",
            vk.spv_hits, (double)vk.spv_load_us / 1000.0, vk.spv_misses,
            (double)vk.spv_compile_us / 1000.0, vk.spv_reused, vk.pipes_made,
            (double)vk.pipes_us / 1000.0,vk.spv_builtin,vk.prepared_vertices,
            snapshots,
            (double)atomic_load_explicit(&cache_snapshot_us, memory_order_relaxed) / 1000.0,
            first_use.shaders, first_use.pipelines, first_use.textures,
            (double)first_use.texture_bytes / 1048576.0, first_use.held, (double)first_use.wait_us / 1000.0);
}

/* ── Texture formats ───────────────────────────────────────────────────── */

static uint32_t compressed_bytes(D3DFORMAT fmt, uint32_t w, uint32_t h)
{
    uint32_t bb = d3d8_format_dxt_block_bytes((uint32_t)fmt);
    return bb ? ((w + 3) / 4) * ((h + 3) / 4) * bb : 0;
}

/* The linear format that holds the same texels as a swizzled one. */
static uint32_t linear_twin(uint32_t fmt)
{
    switch (fmt) {
    case 0x00: return 0x13;     /* L8 */
    case 0x01: return 0x1B;     /* AL8 */
    case 0x02: return 0x10;     /* A1R5G5B5 */
    case 0x03: return 0x1C;     /* X1R5G5B5 */
    case 0x04: return 0x1D;     /* A4R4G4B4 */
    case 0x05: return 0x11;     /* R5G6B5 */
    case 0x06: return 0x12;     /* A8R8G8B8 */
    case 0x07: return 0x1E;     /* X8R8G8B8 */
    case 0x19: return 0x1F;     /* A8 */
    case 0x1A: return 0x20;     /* A8L8 */
    case 0x38: return 0x3D;     /* R5G5B5A1 */
    case 0x39: return 0x3E;     /* R4G4B4A4 */
    case 0x3A: return 0x3F;     /* A8B8G8R8 */
    case 0x3B: return 0x40;     /* B8G8R8A8 */
    case 0x3C: return 0x41;     /* R8G8B8A8 */
    default:   return fmt;
    }
}

static uint32_t expand(uint32_t v, uint32_t bits) { return d3d8_expand_channel(v, bits); }

/* One row of a linear format as A8R8G8B8 dwords. The values are what the
 * Direct3D 11 backend's sampler returns after its per-format fix-ups: alpha
 * only reads (1, 1, 1, a), luminance (l, l, l, 1), and so on -- so the pixel
 * shaders' alpha_only word is always 0 here. Returns 0 for an unknown format. */
static int row_to_argb(uint32_t fmt, const uint8_t *p, uint32_t w, uint32_t *out)
{
    uint32_t x, t;
    const uint16_t *p16 = (const uint16_t *)p;
    const uint32_t *p32 = (const uint32_t *)p;

    switch (fmt) {
    case 0x12: memcpy(out, p, (size_t)w * 4); return 1;
    case 0x1E: for (x = 0; x < w; x++) out[x] = p32[x] | 0xFF000000u; return 1;
    case 0x3F:
        for (x = 0; x < w; x++) {
            t = p32[x];
            out[x] = (t & 0xFF00FF00u) | ((t & 0xFF) << 16) | ((t >> 16) & 0xFF);
        }
        return 1;
    case 0x40:
        for (x = 0; x < w; x++) {
            t = p32[x];
            out[x] = ((t & 0xFFu) << 24) | (((t >> 8) & 0xFFu) << 16)
                   | (((t >> 16) & 0xFFu) << 8) | ((t >> 24) & 0xFFu);
        }
        return 1;
    case 0x41: for (x = 0; x < w; x++) { t = p32[x]; out[x] = ((t & 0xFFu) << 24) | (t >> 8); } return 1;
    case 0x10:
    case 0x1C:
        for (x = 0; x < w; x++) {
            t = p16[x];
            out[x] = ((fmt == 0x1C || (t & 0x8000u)) ? 0xFF000000u : 0u)
                   | (expand((t >> 10) & 0x1F, 5) << 16) | (expand((t >> 5) & 0x1F, 5) << 8)
                   | expand(t & 0x1F, 5);
        }
        return 1;
    case 0x11:
        for (x = 0; x < w; x++) {
            t = p16[x];
            out[x] = 0xFF000000u | (expand((t >> 11) & 0x1F, 5) << 16)
                   | (expand((t >> 5) & 0x3F, 6) << 8) | expand(t & 0x1F, 5);
        }
        return 1;
    case 0x1D:
        for (x = 0; x < w; x++) {
            t = p16[x];
            out[x] = (expand((t >> 12) & 0xF, 4) << 24) | (expand((t >> 8) & 0xF, 4) << 16)
                   | (expand((t >> 4) & 0xF, 4) << 8) | expand(t & 0xF, 4);
        }
        return 1;
    case 0x3D:                                      /* R5G5B5A1 */
        for (x = 0; x < w; x++) {
            t = p16[x];
            out[x] = ((t & 1u) ? 0xFF000000u : 0u) | (expand((t >> 11) & 0x1F, 5) << 16)
                   | (expand((t >> 6) & 0x1F, 5) << 8) | expand((t >> 1) & 0x1F, 5);
        }
        return 1;
    case 0x3E:                                      /* R4G4B4A4 */
        for (x = 0; x < w; x++) {
            t = p16[x];
            out[x] = (expand(t & 0xF, 4) << 24) | (expand((t >> 12) & 0xF, 4) << 16)
                   | (expand((t >> 8) & 0xF, 4) << 8) | expand((t >> 4) & 0xF, 4);
        }
        return 1;
    case 0x13: for (x = 0; x < w; x++) { t = p[x]; out[x] = 0xFF000000u | (t << 16) | (t << 8) | t; } return 1;
    case 0x1F: for (x = 0; x < w; x++) out[x] = ((uint32_t)p[x] << 24) | 0x00FFFFFFu; return 1;
    case 0x1B: for (x = 0; x < w; x++) { t = p[x]; out[x] = (t << 24) | (t << 16) | (t << 8) | t; } return 1;
    case 0x20:
        for (x = 0; x < w; x++) {
            t = p16[x] & 0xFF;
            out[x] = ((uint32_t)(p16[x] >> 8) << 24) | (t << 16) | (t << 8) | t;
        }
        return 1;
    case 0x24:
    case 0x25: {                                    /* YUY2, UYVY: BT.601 */
        uint32_t yoff = (fmt == 0x24) ? 0u : 1u;
        for (x = 0; x < w; x++) {
            const uint8_t *g = p + (size_t)(x & ~1u) * 2;
            int c  = (int)g[(x & 1u) ? 2 + yoff : yoff] - 16;
            int cu = (int)g[1 - yoff] - 128;
            int cv = (int)g[3 - yoff] - 128;
            int r = (298 * c + 409 * cv + 128) >> 8;
            int gg = (298 * c - 100 * cu - 208 * cv + 128) >> 8;
            int b = (298 * c + 516 * cu + 128) >> 8;
            r = r < 0 ? 0 : r > 255 ? 255 : r;
            gg = gg < 0 ? 0 : gg > 255 ? 255 : gg;
            b = b < 0 ? 0 : b > 255 ? 255 : b;
            out[x] = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)gg << 8) | (uint32_t)b;
        }
        return 1;
    }
    default:
        return 0;
    }
}

/* The title's bytes as R8G8B8A8, w*h*4 bytes at dst.
 *
 * dst is the mapped staging ring, and on many drivers (RADV on the Steam Deck
 * among them) host-visible coherent memory is write-combined: writes are fast
 * and every read is an uncached trip to memory. The conversion reads what it
 * has just written, so it is done in ordinary memory and dst only receives the
 * finished image. Converting in place there took long enough per 640x480 movie
 * frame that the push-buffer executor fell behind the title, which then waited
 * for its fences: the intro movies ran at about ten frames a second and
 * stopped presenting for seconds at a time. */
static int tex_to_rgba_in(const VkTex *t, uint8_t *dst);

static int tex_to_rgba(const VkTex *t, uint8_t *dst)
{
    size_t bytes = (size_t)t->width * t->height * 4;
    uint8_t *work;
    int ok;

    /* Linear A8R8G8B8 (the texture packs' format, and movie frames): swap red and blue
     * straight into the destination. The general path below builds the image in a side
     * buffer, reorders it byte by byte and copies it again, which took 15 to 25 ms for a
     * 2048 x 2048 replacement on a Steam Deck. */
    if ((uint32_t)t->format == 0x12 && t->sys && t->width && t->pitch >= t->width * 4) {
        uint32_t x, y;
        for (y = 0; y < t->height; y++) {
            const uint8_t *s = t->sys + (size_t)y * t->pitch;
            uint32_t *d = (uint32_t *)(dst + (size_t)y * t->width * 4);
            for (x = 0; x < t->width; x++) {
                uint32_t c;
                memcpy(&c, s + (size_t)x * 4, 4);
                d[x] = (c & 0xFF00FF00u) | ((c >> 16) & 0xFFu) | ((c & 0xFFu) << 16);
            }
        }
        return 1;
    }
    if (d3d8_format_dxt_block_bytes((uint32_t)t->format)) return tex_to_rgba_in(t, dst);
    work = malloc(bytes ? bytes : 1);

    if (!work)
        return tex_to_rgba_in(t, dst);
    ok = tex_to_rgba_in(t, work);
    if (ok)
        memcpy(dst, work, bytes);
    free(work);
    return ok;
}

static int tex_to_rgba_in(const VkTex *t, uint8_t *dst)
{
    uint32_t fmt = (uint32_t)t->format, w = t->width, h = t->height, y;
    uint32_t *argb = (uint32_t *)dst;       /* converted in place, then reordered */
    const uint8_t *src = t->sys;
    uint8_t *lin = NULL;

    if (pc_dxt_decode(src, fmt, w, h, dst)) return 1;
    {
        uint32_t bpp = t->pitch / (w ? w : 1);
        if (d3d8_format_is_swizzled(fmt)) {
            lin = malloc((size_t)t->pitch * h);
            if (!lin)
                return 0;
            xbox_unswizzle_rect(lin, src, w, h, bpp);
            src = lin;
            fmt = linear_twin(fmt);
        }
        for (y = 0; y < h; y++) {
            if (!row_to_argb(fmt, src + (size_t)y * t->pitch, w, argb + (size_t)y * w)) {
                static uint32_t told;
                if (told++ < 8)
                    LOG("texture format 0x%02X is not converted; drawn white", (unsigned)t->format);
                memset(dst, 0xFF, (size_t)w * h * 4);
                break;
            }
        }
        free(lin);
    }
    /* A8R8G8B8 dwords are B,G,R,A in memory; the image wants R,G,B,A. */
    for (y = 0; y < w * h; y++) {
        uint32_t c = argb[y];
        dst[y * 4 + 0] = (uint8_t)(c >> 16);
        dst[y * 4 + 1] = (uint8_t)(c >> 8);
        dst[y * 4 + 2] = (uint8_t)c;
        dst[y * 4 + 3] = (uint8_t)(c >> 24);
    }
    return 1;
}

/* A large block-compressed level is decoded by a helper, from its own copy of
 * the bytes: the title can bring new ones for this texture before the picture
 * is submitted. The GPU reads the result only after that. */
typedef struct TexJob {
    HelpJob job;
    struct TexJob *next;
    uint32_t format, width, height;
    uint8_t *dst;
    uint8_t src[];
} TexJob;
static TexJob *texture_jobs;

static void texture_job_run(HelpJob *job)
{
    TexJob *j = (TexJob *)job;
    pc_dxt_decode(j->src, j->format, j->width, j->height, j->dst);
}

static int texture_later(const VkTex *t, uint8_t *dst)
{
    const size_t bytes = compressed_bytes(t->format, t->width, t->height);
    if (!help.threads || bytes < 4096 || sn_enabled || vsj_backend_enabled()) return 0;
    TexJob *j = malloc(sizeof *j + bytes);
    if (!j) return 0;
    j->job.run = texture_job_run;
    j->format = (uint32_t)t->format;
    j->width = t->width;
    j->height = t->height;
    j->dst = dst;
    memcpy(j->src, t->sys, bytes);
    j->next = texture_jobs;
    texture_jobs = j;
    first_use.textures++;
    first_use.texture_bytes += bytes;
    help_add(&j->job);
    return 1;
}

/* Before the staging memory is submitted or used again. */
static void textures_finish(void)
{
    if (!texture_jobs) return;
    const uint64_t t0 = usec_now();
    while (texture_jobs) {
        TexJob *j = texture_jobs;
        if (!help_wait(&j->job)) {
            recording_abandon();
            return;
        }
        texture_jobs = j->next;
        free(j);
    }
    first_use.wait_us += usec_now() - t0;
}

/* One level of the title's bytes as R8G8B8A8: tex_to_rgba on a shallow copy that has that level's shape. */
static int convert_level(const VkTex *t, UINT level, uint8_t *dst)
{
    VkTex v = *t;
    v.width = t->width >> level ? t->width >> level : 1;
    v.height = t->height >> level ? t->height >> level : 1;
    v.sys = t->sys + t->lvl_offset[level];
    v.pitch = level ? t->lvl_pitch[level] : t->pitch;
    return texture_later(&v, dst) || tex_to_rgba(&v, dst);
}

/* ── IDirect3DTexture8 ─────────────────────────────────────────────────── */

static HRESULT __stdcall tex_QueryInterface(IDirect3DTexture8 *s, const IID *iid, void **pp)
{ (void)s; (void)iid; (void)pp; return D3DERR_INVALIDCALL; }
static ULONG __stdcall tex_AddRef(IDirect3DTexture8 *s)
{ return (ULONG)++((VkTex *)s)->ref; }
static ULONG texture_drop(VkTex *t)
{
    /* Render-target aliases have a permanent cache-owner reference. A
     * GetTexture/Release pair must not free the borrowed image or this
     * embedded VkTex, even when an unrelated ready texture is evicted. */
    if (t->borrowed) {
        if (t->ref > 1) --t->ref;
        return (ULONG)t->ref;
    }
    LONG r = --t->ref;
    if (r <= 0) {
        int i;
        for (i = 0; i < STAGES; i++)
            if (vk.tex[i] == t)
                vk.tex[i] = NULL;
        retire(t->img, t->mem, t->view);
        free(t->sys);
        for (unsigned f = 0; f < 5; f++) free(t->faces[f]);
        free(t);
    }
    return (ULONG)(r < 0 ? 0 : r);
}
static ULONG __stdcall tex_Release(IDirect3DTexture8 *s)
{ return texture_drop((VkTex *)s); }
void pc_vk_texture_release(PcVkTexture *t)
{ if(t) texture_drop(t); }
static HRESULT __stdcall tex_GetDevice(IDirect3DTexture8 *s, IDirect3DDevice8 **pp)
{ (void)s; *pp = &g_device; return D3D_OK; }
static DWORD __stdcall tex_SetPriority(IDirect3DTexture8 *s, DWORD p) { (void)s; (void)p; return 0; }
static DWORD __stdcall tex_GetPriority(IDirect3DTexture8 *s) { (void)s; return 0; }
static void  __stdcall tex_PreLoad(IDirect3DTexture8 *s) { (void)s; }
static DWORD __stdcall tex_GetType(IDirect3DTexture8 *s) { (void)s; return 0; }
static DWORD __stdcall tex_GetLevelCount(IDirect3DTexture8 *s) { return ((VkTex *)s)->levels; }
static HRESULT __stdcall tex_GetLevelDesc(IDirect3DTexture8 *s, UINT lvl, D3DSURFACE_DESC *d)
{
    VkTex *t = (VkTex *)s;
    if (!d || lvl >= t->levels) return D3DERR_INVALIDCALL;
    memset(d, 0, sizeof *d);
    d->Format = t->format;
    d->Width = t->width >> lvl ? t->width >> lvl : 1;
    d->Height = t->height >> lvl ? t->height >> lvl : 1;
    return D3D_OK;
}
static HRESULT __stdcall tex_GetSurfaceLevel(IDirect3DTexture8 *s, UINT lvl, IDirect3DSurface8 **pp)
{ (void)s; (void)lvl; if (pp) *pp = NULL; return D3DERR_INVALIDCALL; }
static HRESULT __stdcall tex_LockRect(IDirect3DTexture8 *s, UINT lvl, D3DLOCKED_RECT *lr,
                                      const RECT *r, DWORD flags)
{
    VkTex *t = (VkTex *)s;
    (void)r; (void)flags;
    if (!lr || lvl >= t->levels || !t->sys) return D3DERR_INVALIDCALL;
    lr->Pitch = (INT)(lvl ? t->lvl_pitch[lvl] : t->pitch);
    lr->pBits = t->sys + t->lvl_offset[lvl];
    return D3D_OK;
}

/* Copy one level of what the title wrote into the image. Every level of an image stays in
 * SHADER_READ_ONLY between uploads, so a level is rewritten from that state. */
static int upload_level(VkTex *t, UINT level, VkDeviceSize at)
{
    VkBufferImageCopy region;
    uint32_t lw = t->width >> level ? t->width >> level : 1, lh = t->height >> level ? t->height >> level : 1;

    image_layout_levels(vk.cmd_up, t->img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, level, 1);
    memset(&region, 0, sizeof region);
    region.bufferOffset = at;
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.mipLevel = level;
    region.imageSubresource.layerCount = 1;
    region.imageExtent.width = lw;
    region.imageExtent.height = lh;
    region.imageExtent.depth = 1;
    if(vsj_backend_enabled()){
        VsjUploadArguments a={(uint64_t)t->img,lw,lh,level,0,vk.work->stage.map+at,(size_t)lw*lh*4};
        vsj_backend_event(VSJ_UPLOAD,VSJ_UPLOAD_BYTES,&a,sizeof a,0,__func__);
    }
    vkCmdCopyBufferToImage(vk.cmd_up, vk.work->stage.buf, t->img,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    sn_touch(t->img);
    if(vsj_backend_enabled()){
        VsjUploadArguments a={(uint64_t)t->img,lw,lh,level,0,NULL,0};
        vsj_backend_event(VSJ_UPLOAD,VSJ_POST,&a,sizeof a,1,__func__);
    }
    image_layout_levels(vk.cmd_up, t->img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, level, 1);
    return 1;
}

/* Convert what the title wrote and copy it into the image. An image a draw
 * already sampled this frame is replaced, not rewritten: the uploads of a
 * frame all run before its draws, so rewriting it would change those draws
 * too. That is a movie drawn twice in a frame, or a cache slot reused. A
 * replaced image gets every level the title had written back, from its copies. */
static HRESULT texture_upload_level(VkTex *t, UINT lvl)
{
    uint32_t lw, lh, other;
    VkDeviceSize bytes, at;

    if (lvl >= t->levels)
        return D3DERR_INVALIDCALL;
    lw = t->width >> lvl ? t->width >> lvl : 1;
    lh = t->height >> lvl ? t->height >> lvl : 1;
    bytes = (VkDeviceSize)lw * lh * 4;
    if (!vk.ready)
        return D3DERR_INVALIDCALL;
    frame_begin();
    if (!vk.frame_open || bytes > vk.work->stage.size)
        return D3DERR_INVALIDCALL;
    at = ring_take(&vk.work->stage, bytes, 4);
    if (!vk.frame_open || !convert_level(t, lvl, vk.work->stage.map + at))
        return D3DERR_INVALIDCALL;
    if (!t->img || t->used_frame == vk.frame) {
        retire(t->img, t->mem, t->view);
        t->img = VK_NULL_HANDLE;
        if (!image_make_levels(t->width, t->height, t->levels, VK_FORMAT_R8G8B8A8_UNORM,
                               VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                               VK_IMAGE_ASPECT_COLOR_BIT, &t->img, &t->mem, &t->view))
            return D3DERR_INVALIDCALL;
        image_layout_levels(vk.cmd_up, t->img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, t->levels);
        t->used_frame = 0;
        /* A stage that holds this texture must pick up the new view. */
        vk.bound_set = VK_NULL_HANDLE;
        upload_level(t, lvl, at);
        for (other = 0; other < t->levels; other++) {
            uint32_t ow = t->width >> other ? t->width >> other : 1, oh = t->height >> other ? t->height >> other : 1;
            VkDeviceSize ob = (VkDeviceSize)ow * oh * 4, oat;
            if (other == lvl || !(t->have & (1u << other)) || ob > vk.work->stage.size)
                continue;
            oat = ring_take(&vk.work->stage, ob, 4);
            if (!vk.frame_open || !convert_level(t, other, vk.work->stage.map + oat))
                return D3DERR_INVALIDCALL;
            upload_level(t, other, oat);
        }
    } else {
        upload_level(t, lvl, at);
    }
    t->have |= 1u << lvl;
    return D3D_OK;
}
static HRESULT texture_upload(VkTex *t,UINT level){
 if(vsj_backend_enabled()){
  VsjUploadArguments a={(uint64_t)t->img,t->width,t->height,level,0,NULL,0};
  vsj_backend_event(VSJ_UPLOAD,VSJ_PRE,&a,sizeof a,0,__func__);
 }
 HRESULT result=texture_upload_level(t,level);
 if(vsj_backend_enabled()){
  VsjUploadArguments a={(uint64_t)t->img,t->width,t->height,level,0,NULL,0};
  vsj_backend_event(VSJ_UPLOAD,VSJ_POST,&a,sizeof a,result,__func__);
 }
 return result;
}


static HRESULT __stdcall tex_UnlockRect(IDirect3DTexture8 *s,UINT level)
{ return texture_upload((VkTex *)s,level); }

static const IDirect3DTexture8Vtbl g_tex_vtbl = {
    tex_QueryInterface, tex_AddRef, tex_Release,
    tex_GetDevice, tex_SetPriority, tex_GetPriority, tex_PreLoad, tex_GetType,
    tex_GetLevelCount,
    tex_GetLevelDesc, tex_GetSurfaceLevel, tex_LockRect, tex_UnlockRect,
};

/* Six face layers with a real CubeTexture COM ABI. Own work: djultra64. */
static BYTE *cube_pixels(VkTex *t, UINT face, UINT level)
{
    BYTE *base = face ? t->faces[face - 1] : t->sys;
    return base + t->lvl_offset[level];
}
static int cube_upload(VkTex*t,UINT face,UINT level)
{
 uint32_t edge=t->width>>level;if(!edge)edge=1;
 VkDeviceSize bytes=(VkDeviceSize)edge*edge*4;if(bytes>vk.work->stage.size)return 0;
 VkDeviceSize at=ring_take(&vk.work->stage,bytes,4);
 if(!vk.frame_open || vk.device_failed)return 0;
 VkTex v=*t;v.width=v.height=edge;v.sys=cube_pixels(t,face,level);v.pitch=t->lvl_pitch[level];
 if(!texture_later(&v,vk.work->stage.map+at)&&!tex_to_rgba(&v,vk.work->stage.map+at))return 0;
 image_layout_layers(vk.cmd_up,t->img,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,level,1,face,1);
 VkBufferImageCopy r={0};r.bufferOffset=at;r.imageSubresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
 r.imageSubresource.mipLevel=level;r.imageSubresource.baseArrayLayer=face;r.imageSubresource.layerCount=1;
 r.imageExtent.width=r.imageExtent.height=edge;r.imageExtent.depth=1;
 if(vsj_backend_enabled()){
  VsjUploadArguments a={(uint64_t)t->img,edge,edge,level,face,vk.work->stage.map+at,(size_t)bytes};
  vsj_backend_event(VSJ_UPLOAD,VSJ_UPLOAD_BYTES,&a,sizeof a,0,__func__);
 }
 vkCmdCopyBufferToImage(vk.cmd_up,vk.work->stage.buf,t->img,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&r);
 sn_touch(t->img);
 if(vsj_backend_enabled()){
  VsjUploadArguments a={(uint64_t)t->img,edge,edge,level,face,NULL,0};
  vsj_backend_event(VSJ_UPLOAD,VSJ_POST,&a,sizeof a,1,__func__);
 }
 image_layout_layers(vk.cmd_up,t->img,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,level,1,face,1);
 return 1;
}
static HRESULT __stdcall cube_QueryInterface(IDirect3DCubeTexture8*s,const IID*i,void**p){return tex_QueryInterface((IDirect3DTexture8*)s,i,p);}
static ULONG __stdcall cube_AddRef(IDirect3DCubeTexture8*s){return tex_AddRef((IDirect3DTexture8*)s);}
static ULONG __stdcall cube_Release(IDirect3DCubeTexture8*s){return tex_Release((IDirect3DTexture8*)s);}
static HRESULT __stdcall cube_GetDevice(IDirect3DCubeTexture8*s,IDirect3DDevice8**p){return tex_GetDevice((IDirect3DTexture8*)s,p);}
static DWORD __stdcall cube_SetPriority(IDirect3DCubeTexture8*s,DWORD p){return tex_SetPriority((IDirect3DTexture8*)s,p);}
static DWORD __stdcall cube_GetPriority(IDirect3DCubeTexture8*s){return tex_GetPriority((IDirect3DTexture8*)s);}
static void __stdcall cube_PreLoad(IDirect3DCubeTexture8*s){tex_PreLoad((IDirect3DTexture8*)s);}
static DWORD __stdcall cube_GetType(IDirect3DCubeTexture8*s){(void)s;return D3DRTYPE_CUBETEXTURE;}
static DWORD __stdcall cube_GetLevelCount(IDirect3DCubeTexture8*s){return tex_GetLevelCount((IDirect3DTexture8*)s);}
static HRESULT __stdcall cube_GetLevelDesc(IDirect3DCubeTexture8*s,UINT l,D3DSURFACE_DESC*d){return tex_GetLevelDesc((IDirect3DTexture8*)s,l,d);}
static HRESULT __stdcall cube_GetSurface(IDirect3DCubeTexture8*s,D3DCUBEMAP_FACES f,UINT l,IDirect3DSurface8**p)
{(void)s;(void)f;(void)l;if(p)*p=NULL;return D3DERR_INVALIDCALL;}
static HRESULT __stdcall cube_LockRect(IDirect3DCubeTexture8*s,D3DCUBEMAP_FACES face,UINT level,D3DLOCKED_RECT*r,const RECT*rect,DWORD flags)
{
 VkTex*t=(VkTex*)s;(void)flags;
 if(!r||rect||(unsigned)face>=6||level>=t->levels||!t->cube||(t->face_locked[face]&(1u<<level)))return D3DERR_INVALIDCALL;
 r->Pitch=t->lvl_pitch[level];r->pBits=cube_pixels(t,face,level);t->face_locked[face]|=1u<<level;return D3D_OK;
}
static HRESULT cube_upload_level(VkTex *t,UINT face,UINT level)
{
 if(face>=6||level>=t->levels||!t->cube||!pc_vk_ready())return D3DERR_INVALIDCALL;
 frame_begin();
 if(!vk.frame_open)return D3DERR_INVALIDCALL;
 /* Uploads precede this frame's draws. Preserve the image referenced by
  * queued draws, and restore all previously written faces/levels. */
 if(!t->img||t->used_frame==vk.frame){
  retire(t->img,t->mem,t->view);t->img=VK_NULL_HANDLE;t->mem=VK_NULL_HANDLE;t->view=VK_NULL_HANDLE;
  if(!image_make_layers(t->width,t->height,t->levels,6,1,VK_FORMAT_R8G8B8A8_UNORM,VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,VK_IMAGE_ASPECT_COLOR_BIT,&t->img,&t->mem,&t->view))return D3DERR_INVALIDCALL;
  image_layout_layers(vk.cmd_up,t->img,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,0,t->levels,0,6);
  t->used_frame=0;vk.bound_set=VK_NULL_HANDLE;
  for(unsigned f=0;f<6;f++)for(unsigned l=0;l<t->levels;l++)
   if((f==face&&l==level)||(t->face_have[f]&(1u<<l)))if(!cube_upload(t,f,l))return D3DERR_INVALIDCALL;
 }else if(!cube_upload(t,face,level))return D3DERR_INVALIDCALL;
 t->face_have[face]|=1u<<level;return D3D_OK;
}
static HRESULT cube_upload_face(VkTex*t,UINT face,UINT level){
 if(vsj_backend_enabled()){
  VsjUploadArguments a={(uint64_t)t->img,t->width,t->height,level,face,NULL,0};
  vsj_backend_event(VSJ_UPLOAD,VSJ_PRE,&a,sizeof a,0,__func__);
 }
 HRESULT result=cube_upload_level(t,face,level);
 if(vsj_backend_enabled()){
  VsjUploadArguments a={(uint64_t)t->img,t->width,t->height,level,face,NULL,0};
  vsj_backend_event(VSJ_UPLOAD,VSJ_POST,&a,sizeof a,result,__func__);
 }
 return result;
}
static HRESULT __stdcall cube_UnlockRect(IDirect3DCubeTexture8*s,D3DCUBEMAP_FACES face,UINT level){
 VkTex*t=(VkTex*)s;
 if((unsigned)face>=6||level>=t->levels||!(t->face_locked[face]&(1u<<level)))return D3DERR_INVALIDCALL;
 t->face_locked[face]&=~(1u<<level);
 return cube_upload_face(t,(UINT)face,level);
}

static const IDirect3DCubeTexture8Vtbl g_cube_vtbl={cube_QueryInterface,cube_AddRef,cube_Release,cube_GetDevice,cube_SetPriority,cube_GetPriority,cube_PreLoad,cube_GetType,cube_GetLevelCount,cube_GetLevelDesc,cube_GetSurface,cube_LockRect,cube_UnlockRect};

#include "d3d8_vk_video.inc"

/* ── The back buffer, for captures ─────────────────────────────────────── */

static HRESULT __stdcall sf_QueryInterface(IDirect3DSurface8 *s, const IID *iid, void **pp)
{ (void)s; (void)iid; (void)pp; return D3DERR_INVALIDCALL; }
static ULONG __stdcall sf_AddRef(IDirect3DSurface8 *s) { return (ULONG)++((VkBackSurface *)s)->ref; }
static ULONG __stdcall sf_Release(IDirect3DSurface8 *s)
{
    VkBackSurface *b = (VkBackSurface *)s;
    LONG r = --b->ref;
    if (r <= 0) { free(b->pixels); free(b); }
    return (ULONG)(r < 0 ? 0 : r);
}
static HRESULT __stdcall sf_GetDevice(IDirect3DSurface8 *s, IDirect3DDevice8 **pp)
{ (void)s; *pp = &g_device; return D3D_OK; }
static HRESULT __stdcall sf_GetDesc(IDirect3DSurface8 *s, D3DSURFACE_DESC *d)
{
    (void)s;
    if (!d) return D3DERR_INVALIDCALL;
    memset(d, 0, sizeof *d);
    d->Format = D3DFMT_A8R8G8B8; d->Width = vk.tw; d->Height = vk.th;
    return D3D_OK;
}

/* The target as it stands, R,G,B,A a pixel, at the render scale: what has
 * been drawn so far this frame is submitted and copied back. */
static int canvas_readback(void)
{
    VkBufferImageCopy region;
    if (!vk.ready || !vk.readback.map || (uint64_t)vk.tw * vk.th * 4 > vk.readback.size)
        return 0;
    /* Multiple diagnostics can read the same completed image. Do not
     * submit a second full-resolution transfer for an unchanged canvas. */
    if (!vk.frame_open && vk.canvas_read_submission && vk.canvas_read_submission == vk.frame)
        return 1;
    int completed = !vk.frame_open && vk.canvas_present_submission == vk.frame;
    frame_begin();
    if (!vk.frame_open) return 0;
    pass_end();
    image_layout(draw_cmd(), vk.color, VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    memset(&region, 0, sizeof region);
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount = 1;
    region.imageExtent.width = vk.tw;
    region.imageExtent.height = vk.th;
    region.imageExtent.depth = 1;
    vkCmdCopyImageToBuffer(draw_cmd(), vk.color, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           vk.readback.buf, 1, &region);
    image_layout(draw_cmd(), vk.color, VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    gpu_work.copies[COPY_READ]++;
    if (!frame_flush(FLUSH_READ) || !device_ok(ring_invalidate(&vk.readback), "invalidate canvas readback"))
        return 0;
    vk.display_read_submission = 0;
    vk.canvas_read_submission = vk.frame;
    if (completed) vk.canvas_present_submission = vk.frame;
    return 1;
}

int pc_vk_read_rgba(const PcVkFrame *frame, PcVkPixels *pixels)
{
    if (!pixels) return 0;
    *pixels = (PcVkPixels){0};
    if (!frame || !frame->serial || frame->serial != read_receipt || vk.device_failed ||
        frame->width != vk.tw || frame->height != vk.th || vk.frame_open ||
        vk.canvas_present_submission != vk.frame ||
        !(display_effect ? display_readback() : canvas_readback()))
        return 0;
    pixels->rgba = vk.readback.map;
    pixels->pitch = vk.tw * 4;
    return 1;
}

/* Compatibility callers may retain their lock across later draws. */
static HRESULT __stdcall sf_LockRect(IDirect3DSurface8 *s, D3DLOCKED_RECT *lr, const RECT *r, DWORD f)
{
    VkBackSurface *b = (VkBackSurface *)s;
    size_t bytes = (size_t)vk.tw * vk.th * 4;
    (void)r; (void)f;
    if (!lr || !canvas_readback()) return D3DERR_INVALIDCALL;
    if (!b->pixels)
        b->pixels = malloc(bytes);
    if (!b->pixels)
        return D3DERR_INVALIDCALL;
    memcpy(b->pixels, vk.readback.map, bytes);
    lr->Pitch = (INT)(vk.tw * 4);
    lr->pBits = b->pixels;
    return D3D_OK;
}
static HRESULT __stdcall sf_UnlockRect(IDirect3DSurface8 *s) { (void)s; return D3D_OK; }

/* ── Asynchronous read-back (d3d8_readback.h) ──────────────────────────── */

/* The same copy as sf_LockRect, into a buffer of the slot's own, recorded in
 * the frame's command buffer and left to complete with the frame's own
 * submission. A slot is free, in flight (`after` is the count of accepted
 * submits when it was recorded) or held: handed out by poll until the next
 * poll or begin. */
enum { RB_FREE, RB_FLIGHT, RB_HELD };
static struct {
    Ring     buf;
    int      state;
    uint64_t after, seq, tag;
} s_rb[D3D8_READBACK_SLOTS];
static uint64_t s_rb_seq;
static int      s_rb_broken;        /* a slot's buffer could not be made: unsupported from then on */

static void rb_release_held(void)
{
    int i;
    for (i = 0; i < D3D8_READBACK_SLOTS; i++)
        if (s_rb[i].state == RB_HELD)
            s_rb[i].state = RB_FREE;
}

int d3d8_readback_begin(uint64_t tag)
{
    VkBufferImageCopy region;
    VkDeviceSize bytes = (VkDeviceSize)vk.tw * vk.th * 4;
    int i, slot = -1;

    if (!vk.ready || s_rb_broken)
        return -1;
    rb_release_held();
    for (i = 0; i < D3D8_READBACK_SLOTS && slot < 0; i++)
        if (s_rb[i].state == RB_FREE)
            slot = i;
    if (slot < 0)
        return 0;
    if (!s_rb[slot].buf.map && !ring_make_ex(&s_rb[slot].buf, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, 1)) {
        s_rb_broken = 1;
        return -1;
    }
    frame_begin();
    if (!vk.frame_open) return -1;
    pass_end();
    image_layout(draw_cmd(), vk.color, VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    memset(&region, 0, sizeof region);
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount = 1;
    region.imageExtent.width = vk.tw;
    region.imageExtent.height = vk.th;
    region.imageExtent.depth = 1;
    vkCmdCopyImageToBuffer(draw_cmd(), vk.color, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           s_rb[slot].buf.buf, 1, &region);
    image_layout(draw_cmd(), vk.color, VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    gpu_work.copies[COPY_READ]++;
    s_rb[slot].state = RB_FLIGHT;
    s_rb[slot].after = g_submits_issued;
    vk.work->capture = 1;
    s_rb[slot].seq = ++s_rb_seq;
    s_rb[slot].tag = tag;
    return 1;
}

int d3d8_readback_poll(D3D8Readback *out)
{
    int i, best = -1;

    rb_release_held();
    for (i = 0; i < D3D8_READBACK_SLOTS; i++)
        if (s_rb[i].state == RB_FLIGHT && (best < 0 || s_rb[i].seq < s_rb[best].seq))
            best = i;
    /* Copies finish in the order they were recorded: when the oldest has
     * not, none has. */
    if (best < 0 || g_submits_done <= s_rb[best].after || !out)
        return 0;
    if (vk.device_failed || !device_ok(ring_invalidate(&s_rb[best].buf), "invalidate capture readback")) {
        s_rb_broken = 1;
        *out = (D3D8Readback){0};
        return 0;
    }
    s_rb[best].state = RB_HELD;
    out->pixels = s_rb[best].buf.map;
    out->pitch = (int)(vk.tw * 4);
    out->width = vk.tw;
    out->height = vk.th;
    out->bgra = 0;
    out->tag = s_rb[best].tag;
    return 1;
}

void d3d8_readback_reset(void)
{
    int i, flight = 0;

    for (i = 0; i < D3D8_READBACK_SLOTS; i++)
        if (s_rb[i].state == RB_FLIGHT && g_submits_done <= s_rb[i].after)
            flight = 1;
    /* A copy still in the open command buffer names its buffer: finish it
     * before the buffer goes. */
    if (flight && !frame_flush(FLUSH_READ)) return;
    frame_drain();
    if (vk.device_failed) return;
    for (i = 0; i < D3D8_READBACK_SLOTS; i++) {
        if (s_rb[i].buf.buf)
            vkDestroyBuffer(vk.dev, s_rb[i].buf.buf, NULL);
        if (s_rb[i].buf.mem)
            vkFreeMemory(vk.dev, s_rb[i].buf.mem, NULL);
        memset(&s_rb[i], 0, sizeof s_rb[i]);
    }
    s_rb_broken = 0;
}

static const IDirect3DSurface8Vtbl g_sf_vtbl = {
    sf_QueryInterface, sf_AddRef, sf_Release,
    sf_GetDevice, sf_GetDesc, sf_LockRect, sf_UnlockRect,
};

/* ── Drawing ───────────────────────────────────────────────────────────── */

#define TOPSPIN_MAX_ANISOTROPY_POLICY 1
static VkSampler sampler_get(DWORD au, DWORD av, DWORD mag, DWORD min, DWORD mip, unsigned anisotropy)
{
    static const VkSamplerAddressMode modes[4] = {
        VK_SAMPLER_ADDRESS_MODE_REPEAT, VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT,
        VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
    };
    /* D3DTADDRESS: 1 wrap, 2 mirror, 3 clamp, 4 border; unset reads as wrap. */
    uint32_t u = (au >= 1 && au <= 4) ? au - 1 : 0, v = (av >= 1 && av <= 4) ? av - 1 : 0;
    uint32_t g = (mag == 1) ? 0 : 1, n = (min == 1) ? 0 : 1;
    /* D3DTEXF: 0 none, 1 point, 2 linear. Only a texture with a mip chain has more than level 0. */
    uint32_t m = (mip == 1 || mip == 2) ? mip : 0;
    VkSampler *s = &vk.samplers[u][v][g][n][m][anisotropy?1:0];

    if (!*s) {
        VkSamplerCreateInfo ci = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
        ci.anisotropyEnable = anisotropy ? VK_TRUE : VK_FALSE;
        ci.maxAnisotropy = anisotropy ? vk.max_anisotropy : 1.0f;
        ci.magFilter = g ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
        ci.minFilter = n ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
        ci.mipmapMode = m == 2 ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
        ci.maxLod = m ? VK_LOD_CLAMP_NONE : 0.0f;
        ci.addressModeU = modes[u];
        ci.addressModeV = modes[v];
        ci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        ci.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
        VKC(vkCreateSampler(vk.dev, &ci, NULL, s));
    }
    return *s;
}

/* Optional quality enhancement, not a replacement for guest LOD/filter state.
 * Only RGB formats converted/supported by this backend are eligible. Unknown
 * formats, depth/YUV, cube faces and borrowed live targets retain baseline.
 * Own compatibility work: djultra64. */
static VkSampler sampler_for_texture(const VkTex *t,DWORD au,DWORD av,DWORD mag,DWORD min,DWORD mip)
{
    unsigned eligible=0;
    if(vk.max_anisotropy>1.0f && t && !t->cube && !t->borrowed && t->levels>1
       &&min==2 && mag==2 && (mip==1 || mip==2)) {
        switch(linear_twin(t->format)) {
        case 0x0C: case 0x0E: case 0x0F: /* DXT1/3/5 */
        case 0x10: case 0x11: case 0x12: case 0x1C: case 0x1D: case 0x1E:
        case 0x3D: case 0x3E: case 0x3F: case 0x40: case 0x41:
            eligible=1;break;
        default:break;
        }
    }
    return sampler_get(au,av,mag,min,mip,eligible);
}

static void color_to_float(DWORD argb, float out[4])
{
    out[0] = ((argb >> 16) & 0xFF) / 255.0f;
    out[1] = ((argb >> 8) & 0xFF) / 255.0f;
    out[2] = (argb & 0xFF) / 255.0f;
    out[3] = ((argb >> 24) & 0xFF) / 255.0f;
}

/* Uniforms equal to the last ones of the same kind in this recording keep
 * their place in the ring. The comparison uses a CPU copy: mapped memory can
 * be uncached. Nothing rewrites a place before the recording retires. */
typedef struct {
    uint64_t recording;
    uint32_t at;
    uint8_t bytes[sizeof(NV2APSConstants)];
} UniformCopy;

static uint32_t uniform_place(UniformCopy *last, const void *data, size_t size)
{
    if (vk.frame_open && last->recording == vk.frame && !memcmp(last->bytes, data, size)) {
        gpu_work.constant_hits++;
        return last->at;
    }
    const VkDeviceSize at = ring_take(&vk.work->ubo, size, vk.ubo_align);
    memcpy(vk.work->ubo.map + at, data, size);
    /* ring_take may have started another recording. */
    last->recording = vk.frame_open ? vk.frame : 0;
    last->at = (uint32_t)at;
    memcpy(last->bytes, data, size);
    return last->at;
}

/* The pixel shaders' constants for this draw, into the ring. */
static uint32_t ps_constants(void)
{
    NV2APSConstants c;
    const NV2ACombinerState *st = d3d8_combiners_binding(NULL);
    static UniformCopy last;
    int i;

    memset(&c, 0, sizeof c);
    if (st) {
        for (i = 0; i < NV2A_MAX_COMBINER_STAGES; i++) {
            color_to_float(st->c0[i], c.c0[i]);
            color_to_float(st->c1[i], c.c1[i]);
        }
        color_to_float(st->final_c0, c.final_c0);
        color_to_float(st->final_c1, c.final_c1);
    }
    DWORD fog_argb=vk.rs[D3DRS_FOGCOLOR];float fog_data[4];
    d3d8_combiners_resolve_fog(vk.rs,fog_data,&fog_argb);
    color_to_float(fog_argb,c.fog_color);
    c.fog_enable=fog_data[3]!=0;
    c.alpha_ref = (float)(vk.rs[D3DRS_ALPHAREF] & 0xFF) / 255.0f;
    c.alpha_func = vk.rs[D3DRS_ALPHAFUNC];
    c.alpha_test_enable = vk.rs[D3DRS_ALPHATESTENABLE] ? 1 : 0;
    return uniform_place(&last, &c, sizeof c);
}

static uint32_t frame_constants(float zscale, const float texscale[2])
{
    float f[12];
    static UniformCopy last;

    /* Widescreen placement (d3d8_SetDrawPlacement): clip x becomes x * kx + bx, as the
     * epilogue computes x * Screen.x - TexScale.w; TexScale.z keeps point sprites square
     * on a widened target. All 1 (and bx 0) otherwise. */
    d3d8_combiners_resolve_fog(vk.rs,f+8,NULL);
    f[0] = 2.0f * (rt_active ? 1.0f : s_place_kx) / (float)(rt_active ? rt_active->desc.width : vk.lw);
    f[1] = 2.0f / (float)(rt_active ? rt_active->desc.height : vk.lh);
    f[2] = zscale;
    f[3] = vk.points ? vk.point_size : 0.0f;
    f[4] = texscale ? texscale[0] : 1.0f;
    f[5] = texscale ? texscale[1] : 1.0f;
    f[6] = rt_active ? 1.0f : d3d8_GetCanvasScaleY() / d3d8_GetCanvasScaleX();
    f[7] = rt_active ? 1.0f : s_place_kx - s_place_bx;
    _Static_assert(sizeof f <= sizeof last.bytes, "frame constants fit the copy");
    return uniform_place(&last, f, sizeof f);
}

/* Memory layout is not texture-coordinate layout: block-compressed and
 * non-LIN depth formats are not Morton-swizzled either, but use normalized
 * coordinates. Only explicitly linear/pixel-addressed formats use texels. */
static BOOL texture_uses_texel_coordinates(D3DFORMAT fmt)
{
    switch ((uint32_t)fmt) {
    case 0x10: case 0x11: case 0x12: case 0x13:
    case 0x14: case 0x15: case 0x16: case 0x17: case 0x18:
    case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F: case 0x20:
    case 0x24: case 0x25: /* packed YUV has pixel coordinates */
    case 0x2E: case 0x2F: case 0x30: case 0x31:
    case 0x35: case 0x36: case 0x37:
    case 0x3D: case 0x3E: case 0x3F: case 0x40: case 0x41:
    case 0x5B: case 0x5C: case 0x5D: case 0x5E: case 0x5F: case 0x60:
    case 0x61: case 0x62: case 0x63:
    case 0x67: case 0x68: case 0x69: case 0x6A: case 0x6B:
    case 0x6C: case 0x6D: case 0x6E: case 0x6F: case 0x70: case 0x71:
    case 0x72: case 0x73: case 0x74: case 0x79: case 0x7A:
        return TRUE;
    default:
        return FALSE;
    }
}

/* Convert a guest rectangle edge to attachment pixels. Use the exact same
 * half-up rounding for clear and draw, including odd attachment extents.
 * The 64-bit endpoint also permits scissor x + width beyond UINT32_MAX.
 * Own work: djultra64. */
static uint32_t raster_edge(int64_t edge, uint32_t logical, uint32_t raster)
{
    if (edge <= 0) return 0;
    if ((uint64_t)edge >= logical) return raster;
    return (uint32_t)(((uint64_t)edge * raster + logical / 2u) / logical);
}

static VkRect2D draw_scissor(void)
{
    uint32_t lw = rt_active ? rt_active->desc.width : vk.lw;
    uint32_t lh = rt_active ? rt_active->desc.height : vk.lh;
    uint32_t rw = rt_active ? rt_active->raster_width : vk.tw;
    uint32_t rh = rt_active ? rt_active->raster_height : vk.th;
    if (!vk.scissor[2] || !vk.scissor[3])
        return (VkRect2D){ .extent = {rw, rh} };

    uint32_t left = raster_edge(vk.scissor[0], lw, rw);
    uint32_t top = raster_edge(vk.scissor[1], lh, rh);
    uint32_t right = raster_edge((int64_t)vk.scissor[0] + vk.scissor[2], lw, rw);
    uint32_t bottom = raster_edge((int64_t)vk.scissor[1] + vk.scissor[3], lh, rh);
    return (VkRect2D){ {(int32_t)left, (int32_t)top}, {right - left, bottom - top} };
}

/* Descriptor sets already written in this recording, by the exact handles in
 * them. A set lives until its slot's pool is reset, and every image it names
 * outlives the recording, so the serial of the recording is the whole
 * lifetime check. A full neighbourhood only costs a new set, as before.
 * Own work: djultra64. */
enum { SET_CACHE = 4096, SET_PROBES = 8 };
typedef struct {
    uint64_t recording;
    VkDescriptorSet set;
    VkImageView views[STAGES];
    VkSampler samplers[STAGES];
} SetEntry;
static SetEntry set_cache[SET_CACHE];

/* The entry of these handles, or a free one with no set, or NULL. */
static SetEntry *set_find(const VkImageView views[STAGES], const VkSampler samplers[STAGES])
{
    uint64_t hash = UINT64_C(0x9E3779B97F4A7C15);
    for (unsigned i = 0; i < STAGES; ++i) {
        hash = (hash ^ (uint64_t)(uintptr_t)views[i]) * UINT64_C(0xD6E8FEB86659FD93);
        hash = (hash ^ hash >> 32 ^ (uint64_t)(uintptr_t)samplers[i]) * UINT64_C(0xD6E8FEB86659FD93);
    }
    hash ^= hash >> 32;
    for (unsigned i = 0; i < SET_PROBES; ++i) {
        SetEntry *entry = &set_cache[(hash + i) % SET_CACHE];
        if (entry->recording != vk.frame) {
            entry->set = VK_NULL_HANDLE;
            return entry;
        }
        if (!memcmp(entry->views, views, sizeof entry->views)
            && !memcmp(entry->samplers, samplers, sizeof entry->samplers))
            return entry;
    }
    return NULL;
}

/* A new set of these images, with the constants of the current slot. */
static VkDescriptorSet set_make(VkDescriptorPool pool, const VkImageView views[STAGES],
                                const VkSampler samplers[STAGES])
{
    static const VkDeviceSize range[3] = { sizeof(NV2APSConstants), 192 * 16, 48 };
    VkDescriptorSetAllocateInfo ai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkWriteDescriptorSet w[3 + 2 * STAGES];
    VkDescriptorBufferInfo bi[3];
    VkDescriptorImageInfo ii[2 * STAGES];
    VkDescriptorSet set;

    ai.descriptorPool = pool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &vk.dsl;
    if (vkAllocateDescriptorSets(vk.dev, &ai, &set) != VK_SUCCESS) return VK_NULL_HANDLE;
    memset(w, 0, sizeof w);
    memset(ii, 0, sizeof ii);
    for (uint32_t i = 0; i < 3; i++) {
        bi[i].buffer = vk.work->ubo.buf;
        bi[i].offset = 0;
        bi[i].range = range[i];
        w[i].dstBinding = i;
        w[i].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        w[i].pBufferInfo = &bi[i];
    }
    for (uint32_t i = 0; i < STAGES; i++) {
        VkWriteDescriptorSet *wi = &w[3 + i], *ws = &w[3 + STAGES + i];
        ii[i].imageView = views[i];
        ii[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        wi->dstBinding = 8 + i;
        wi->descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        wi->pImageInfo = &ii[i];
        ii[STAGES + i].sampler = samplers[i];
        ws->dstBinding = 16 + i;
        ws->descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        ws->pImageInfo = &ii[STAGES + i];
    }
    for (uint32_t i = 0; i < 3 + 2 * STAGES; i++) {
        w[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w[i].dstSet = set;
        w[i].descriptorCount = 1;
    }
    vkUpdateDescriptorSets(vk.dev, 3 + 2 * STAGES, w, 0, NULL);
    return set;
}

static int kept_log;

/* Whether these two triangles are a rectangle over every pixel centre of the
 * target. In the title's pixels, with one w for all. */
static int kept_covers(const float p[6][4])
{
    const RtColor *c = rt_active;
    float x0 = p[0][0], x1 = x0, y0 = p[0][1], y1 = y0;
    unsigned missing[2];
    if (!c || !c->desc.width || !c->desc.height) return 0;
    for (unsigned i = 0; i < 6; ++i) {
        if (!(p[i][3] > 0) || p[i][3] != p[0][3] || !(p[i][2] >= 0 && p[i][2] <= 1)) return 0;
        x0 = fminf(x0, p[i][0]); x1 = fmaxf(x1, p[i][0]);
        y0 = fminf(y0, p[i][1]); y1 = fmaxf(y1, p[i][1]);
    }
    /* Each triangle has three of the corners, and the ones they lack are opposite. */
    for (unsigned t = 0; t < 2; ++t) {
        unsigned have = 0;
        for (unsigned i = t * 3; i < t * 3 + 3; ++i) {
            if ((p[i][0] != x0 && p[i][0] != x1) || (p[i][1] != y0 && p[i][1] != y1)) return 0;
            have |= 1u << ((p[i][0] == x1) + 2 * (p[i][1] == y1));
        }
        missing[t] = have == 14 ? 0 : have == 13 ? 1 : have == 11 ? 2 : have == 7 ? 3 : 4;
    }
    if (missing[0] > 3 || missing[1] > 3 || (missing[0] ^ missing[1]) != 3) return 0;
    const float sx = (float)c->raster_width / (float)c->desc.width, sy = (float)c->raster_height / (float)c->desc.height;
    const int all = x0 * sx <= 0.5f && y0 * sy <= 0.5f && x1 * sx > (float)c->raster_width - 0.5f &&
                    y1 * sy > (float)c->raster_height - 0.5f;
    static unsigned said;
    if (kept_log && !all && x1 - x0 > 0.9f * (float)c->desc.width && said < 24)
        LOG("[BETWEEN] rectangle %u: %g..%g x %g..%g of %ux%u, raster %ux%u", ++said, x0, x1, y0, y1, c->desc.width,
            c->desc.height, c->raster_width, c->raster_height);
    return all;
}

/* What a kept draw does with its target. */
static uint32_t kept_state(const PipeKey *k)
{
    uint32_t state = 0;
    const int always = !k->ztest || k->zfunc == D3DCMP_ALWAYS;
    if (k->cw && k->color_format != VK_FORMAT_UNDEFINED) state |= KEPT_COLOR;
    if (!always) state |= KEPT_ZTEST;
    if (k->zwrite) state |= KEPT_ZWRITE;
    if (k->stencil) state |= KEPT_STENCIL;
    if (!kept.whole || !always || k->stencil || k->blend || k->cw != 0xF || k->cull != D3DCULL_NONE ||
        !(state & KEPT_COLOR) || (vk.rs[D3DRS_ALPHATESTENABLE] && vk.rs[D3DRS_ALPHAFUNC] != D3DCMP_ALWAYS))
        return state;
    /* A shader can leave pixels out by their texture's color or a clip plane. */
    const NV2ACombinerState *cs = d3d8_combiners_binding(NULL);
    for (unsigned st = 0; st < STAGES && cs; ++st)
        if ((cs->texture_control[st] & 3u) == 3u || ((cs->texture_program >> (st * 5)) & 31u) == 5u) return state;
    const VkRect2D area = draw_scissor();
    if (area.offset.x || area.offset.y || area.extent.width < rt_active->raster_width ||
        area.extent.height < rt_active->raster_height) return state;
    return state | KEPT_WHOLE;
}

/* Everything but the vertex data: pipeline, descriptor set, dynamic state.
 * The caller has taken its ring space already and is inside the pass. */
static int bind_draw(uint32_t vs, uint8_t layout, uint8_t instanced, VkPrimitiveTopology topo)
{
    PipeKey k;
    VkPipeline pipe;
    VkImageView views[STAGES];
    VkSampler samplers[STAGES];
    /* Room for every pipeline of this draw: one that has to be made here must
     * not depend on a shader that a helper is still compiling. */
    if (held.active && (pipe_jobs_n > PIPE_JOBS - 4 || !help_available())) draws_release();
    for(unsigned st=0;st<STAGES;st++) {
        VkTex *t=vk.tex[st];
        d3d8_combiners_set_texture_info(st,t?t->format:0,t?t->width:0,t?t->height:0,
                                      2,t?t->cube:FALSE,t?texture_uses_texel_coordinates(t->format):FALSE);
    }
    int has_cube=0;
    const NV2ACombinerState*cube_state=d3d8_combiners_binding(NULL);
    for(unsigned st=0;st<STAGES;st++)if(vk.tex[st]&&vk.tex[st]->cube){
        unsigned mode=cube_state?(cube_state->texture_program>>(st*5))&31u:0;
        has_cube=1;
        if(!cube_state||(mode!=0&&mode!=3&&mode!=4&&mode!=17)){
            static unsigned reported;if(reported++<8)LOG("cube stage%u needs supported directional texture mode (got%u)",st,mode);
            return 0;
        }
    }
    uint32_t ps = combiner_shader();
    const int programmed = ps != 0;
    /* A missing shader may use the fixed material. A device which has
     * signalled loss must not record a fallback draw into this pass. */
    if (vk.device_failed) return 0;
    int i, same = vk.bound_set != VK_NULL_HANDLE, replaced = 0;

    if(!ps&&has_cube){
        static unsigned reported;if(reported++<8)LOG("cube shader unavailable; refusing incompatible2D fallback");
        return 0;
    }
    if (!ps)
        ps = (vk.tex[0] && vk.tex[0]->img) ? vk.ps_tex : vk.ps_notex;
    if (!vs || !ps)
        return 0;
    unsigned cut, cut_mode;
    CutVariant *variant = cut_choose(ps, topo, programmed && vs != vk.vs_fixed && !instanced && !vk.points,
                                     &cut, &cut_mode);
    cut_rest = VK_NULL_HANDLE;
    if (vk.device_failed) return 0;

    memset(&k, 0, sizeof k);
    k.color_format = rt_active ? (rt_active->depth_only ? VK_FORMAT_UNDEFINED : rt_active->color_format) : VK_FORMAT_R8G8B8A8_UNORM;
    k.vs = vs; k.ps = ps; k.layout = layout; k.instanced = instanced; k.topology = (uint8_t)topo;
    k.blend = vk.rs[D3DRS_ALPHABLENDENABLE] ? 1 : 0;
    if (k.blend) {
        k.src = (uint8_t)vk.rs[D3DRS_SRCBLEND];
        k.dst = (uint8_t)vk.rs[D3DRS_DESTBLEND];
        k.op = (uint8_t)vk.rs[D3DRS_BLENDOP];
    }
    k.cw = (uint8_t)(vk.rs[D3DRS_COLORWRITEENABLE] & 0xF);
    /* Host triangles used to expand guest points are not guest faces. */
    k.cull = vk.points ? D3DCULL_NONE : (uint8_t)vk.rs[D3DRS_CULLMODE];
    k.polygon_offset = vk.polygon_offset ? 1 : 0;
    k.has_depth = !rt_active || rt_active->depth!=NULL;
    k.ztest = k.has_depth && vk.rs[D3DRS_ZENABLE] ? 1 : 0;
    if (k.ztest) {
        k.zfunc = (uint8_t)vk.rs[D3DRS_ZFUNC];
        k.zwrite = vk.rs[D3DRS_ZWRITEENABLE] ? 1 : 0;
    }
    k.stencil = k.has_depth && vk.rs[D3DRS_STENCILENABLE] ? 1 : 0;
    if (k.stencil) {
        k.sfunc = (uint8_t)vk.rs[D3DRS_STENCILFUNC];
        k.sfail = (uint8_t)vk.rs[D3DRS_STENCILFAIL];
        k.szfail = (uint8_t)vk.rs[D3DRS_STENCILZFAIL];
        k.spass = (uint8_t)vk.rs[D3DRS_STENCILPASS];
    }
    /* Every subsequent lookup, deferred compile, cutout and recorded
     * command in match mode uses Vulkan state, including on a cache hit. */
    if (match_vk.enabled) {
        k.cull = k.cull==D3DCULL_CW ? VK_CULL_MODE_FRONT_BIT :
                 k.cull==D3DCULL_CCW ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
        if (k.blend) {
            k.src=blend_factor(k.src);
            k.dst=blend_factor(k.dst);
            k.op=blend_op(k.op);
        }
        if (k.ztest) k.zfunc=compare_op(k.zfunc);
        if (k.stencil) {
            k.sfunc=compare_op(k.sfunc);
            k.sfail=stencil_op(k.sfail);
            k.spass=stencil_op(k.spass);
            k.szfail=stencil_op(k.szfail);
        }
    }
    pipe = VK_NULL_HANDLE;
    if (variant) {
        const uint8_t zwrite = k.zwrite;
        k.ps = variant->shader[cut_mode == CUT_COVER ? CUT_PS_COVER : CUT_PS_SOLID];
        cut_optional = 1;
        pipe = pipeline_get(&k);
        if (pipe && cut_mode == CUT_FRINGE) {
            k.ps = variant->shader[CUT_PS_REST];
            k.zwrite = 0;
            cut_rest = pipeline_get(&k);
            if (!cut_rest) pipe = VK_NULL_HANDLE;
        }
        cut_optional = 0;
        if (vk.device_failed) return 0;
        if (pipe) {
            cut_count.modes[cut_mode]++;
            cut_count.contours += variant == &cut_variants[ps][CUT_CONTOUR];
        } else {
            cut = CUT_SHADER;
            variant->refused[cut_mode] = 1;
        }
        k.ps = ps;
        k.zwrite = zwrite;
    }
    if (!pipe) pipe = pipeline_get(&k);
    if (!pipe)
        return 0;
    cut_first = pipe;
    gpu_work.draws++;
    gpu_work.verified += (unsigned)draws_verified();
    /* In the held list, each draw has its own substitute. */
    if (match_vk.enabled || held.active || pipe != vk.bound_pipe) {
        const uint32_t plain = programmed && !has_cube
            ? (vk.tex[0] && vk.tex[0]->img ? vk.ps_tex : vk.ps_notex) : 0;
        const HeldPipeline command = { pipe, cut_rest, rt_active ? rt_active->pass : vk.pass, k, plain, 0 };
        gpu_work.pipeline_binds += pipe != vk.bound_pipe;
        put_draw_pipeline(&command);
        vk.bound_pipe = pipe;
    }

    for (i = 0; i < STAGES; i++) {
        VkTex *t = vk.tex[i];
        if (t && t->img) {
            views[i] = sx_view(t,i);
            if(views[i]!=t->view){vsj_backend_untracked();replaced=1;}
            t->used_frame = vk.frame;
        } else {
            const NV2ACombinerState*cs=d3d8_combiners_binding(NULL);
            unsigned mode=cs?(cs->texture_program>>(i*5))&31u:0;
            views[i]=(mode==3&&(!t||t->cube))?vk.dummy_cube_view:vk.dummy_view;
        }
        /* Depth formats need not support linear filtering. Sample stored
         * depth with point filtering; the shader applies the Xbox compare. */
        int depth_sample=t && (t->format==D3DFMT_LIN_D16 || t->format==D3DFMT_D16);
        samplers[i] = sampler_for_texture(t,vk.tss[i][13], vk.tss[i][14],
                                 depth_sample?1:vk.tss[i][16],depth_sample?1:vk.tss[i][17],
                                 depth_sample?0:vk.tss[i][18]);
        if (views[i] != vk.set_views[i] || samplers[i] != vk.set_samplers[i])
            same = 0;
    }
    /* A replacement view has its own lifetime and is never looked up. */
    SetEntry *known = same || replaced ? NULL : set_find(views, samplers);
    if (known && known->set) {
        memcpy(vk.set_views, views, sizeof views);
        memcpy(vk.set_samplers, samplers, sizeof samplers);
        vk.bound_set = known->set;
        gpu_work.set_hits++;
        same = 1;
    }
    if (!same) {
        VkDescriptorSet set = set_make(vk.work->dpool, views, samplers);
        if (!set) return 0;                 /* draw_reserve keeps the pool from filling */
        vk.sets_used++;
        gpu_work.set_writes++;
        memcpy(vk.set_views, views, sizeof views);
        memcpy(vk.set_samplers, samplers, sizeof samplers);
        vk.bound_set = set;
        if (known) {
            known->recording = vk.frame;
            known->set = set;
            memcpy(known->views, views, sizeof views);
            memcpy(known->samplers, samplers, sizeof samplers);
        }
    }
    if (kept.on) {
        kept.state = kept_state(&k);
        kept_sampled(views, samplers);
    }
    /* Every draw binds its own offsets, also when they did not change. */
    gpu_work.set_binds++;
    put_set(vk.pl, vk.bound_set, 3, vk.dyn_off);

    if (vk.scissor_dirty) {
        VkRect2D sc = draw_scissor();
        put_scissor(&sc);
        vk.scissor_dirty = 0;
    }
    /* NV097 polygon units are expressed in the guest zeta precision. The
     * active Z16 image is represented by D24S8 here, so preserve normalized
     * depth displacement rather than treating a Z16 unit as a D24 unit. */
    float bias_units = vk.polygon_units;
    if (rt_active && rt_active->desc.depth_bits==16)
        bias_units *= 16777215.0f / 65535.0f;
    const float bias[2] = { bias_units, vk.polygon_slope };
    if (!pass_state.bias_known || memcmp(pass_state.bias, bias, sizeof bias)) {
        put_bias(bias_units, vk.polygon_slope);
        memcpy(pass_state.bias, bias, sizeof bias);
        pass_state.bias_known = 1;
    } else {
        gpu_work.state_skips++;
    }
    if (!pass_state.blend_known || memcmp(pass_state.blend, vk.blend_color, sizeof pass_state.blend)) {
        put_blend(vk.blend_color);
        memcpy(pass_state.blend, vk.blend_color, sizeof pass_state.blend);
        pass_state.blend_known = 1;
    } else {
        gpu_work.state_skips++;
    }
    if (k.stencil) {
        const uint32_t stencil[3] = { vk.rs[D3DRS_STENCILREF] & 0xFF, vk.rs[D3DRS_STENCILMASK] & 0xFF,
                                      vk.rs[D3DRS_STENCILWRITEMASK] & 0xFF };
        if (!pass_state.stencil_known || memcmp(pass_state.stencil, stencil, sizeof stencil)) {
            put_stencil(stencil);
            memcpy(pass_state.stencil, stencil, sizeof stencil);
            pass_state.stencil_known = 1;
        } else {
            gpu_work.state_skips++;
        }
    }
    cut_count.results[cut]++;
    cut_count.players_live += cut == CUT_PLAYER && !(draw_tag.valid & PC_TAG_HAS_SEQUENCE);
    return 1;
}

void d3d8_SetScissorRect_vsj_body(UINT x, UINT y, UINT w, UINT h)
{
    if (vk.scissor[0] == x && vk.scissor[1] == y && vk.scissor[2] == w && vk.scissor[3] == h)
        return;
    vk.scissor[0] = x; vk.scissor[1] = y; vk.scissor[2] = w; vk.scissor[3] = h;
    vk.scissor_dirty = 1;
}
void d3d8_SetScissorRect(UINT x,UINT y,UINT w,UINT h){
 if(!vsj_backend_enabled()){d3d8_SetScissorRect_vsj_body(x,y,w,h);return;}
 uint32_t before[4];memcpy(before,vk.scissor,sizeof before);d3d8_SetScissorRect_vsj_body(x,y,w,h);
 if(memcmp(before,vk.scissor,sizeof before))vsj_backend_event(VSJ_VIEW,VSJ_POST,vk.scissor,sizeof vk.scissor,1,__func__);
}


void d3d8_vk_set_polygon_offset_vsj_body(int enabled, float factor, float units)
{
    vk.polygon_offset = enabled != 0;
    vk.polygon_slope = factor;
    vk.polygon_units = units;
}
void d3d8_vk_set_polygon_offset(int enabled,float factor,float units){
 d3d8_vk_set_polygon_offset_vsj_body(enabled,factor,units);
 if(vsj_backend_enabled()){struct{int enabled;float factor,units;}a={vk.polygon_offset,vk.polygon_slope,vk.polygon_units};vsj_backend_event(VSJ_VIEW,VSJ_POST,&a,sizeof a,1,__func__);}
}


void d3d8_SetBlendColor_vsj_body(DWORD argb)
{
    color_to_float(argb, vk.blend_color);
}
void d3d8_SetBlendColor(DWORD argb){
 d3d8_SetBlendColor_vsj_body(argb);
 if(vsj_backend_enabled())vsj_backend_event(VSJ_VIEW,VSJ_POST,vk.blend_color,sizeof vk.blend_color,1,__func__);
}


void d3d8_SetDrawPlacement(float kx,float bx){s_place_kx=kx;s_place_bx=bx;
 if(vsj_backend_enabled()){float a[2]={kx,bx};vsj_backend_event(VSJ_VIEW,VSJ_POST,a,sizeof a,1,__func__);}}

void d3d8_GetDrawPlacement(float *kx, float *bx) { *kx = s_place_kx; *bx = s_place_bx; }
/* The blurred side fill is Direct3D 11 only so far: Vulkan presents with a blit.
 * Beside a centred picture the canvas stays black here. */
void d3d8_RequestSideFill(void) { }

void pc_vk_set_point_mode(int on, float fixed_size)
{
    vk.points = on;
    vk.point_size = fixed_size;
    if(vsj_backend_enabled()) {
        struct {int points;float size;} a={vk.points,vk.point_size};
        vsj_backend_event(VSJ_VIEW,VSJ_POST,&a,sizeof a,1,__func__);
    }
}
void d3d8_Nv2aPointMode(int on,float size){
 pc_vk_set_point_mode(on,size);
}


/* A point sprite without a geometry stage: each point is an instance, drawn
 * as a four-vertex strip whose corner comes from the vertex number. The
 * square is the size the program wrote (or SET_POINT_SIZE) in the title's
 * pixels, with the sprite's 0..1 coordinates on stage 3, as the Direct3D 11
 * backend's geometry shader makes it. */
static char *points_variant(const char *hlsl)
{
    static const char sig[] = "VS_OUT main(VS_IN i) {";
    static const char ret[] = "    return o;\n}";
    static const char tail[] =
        "    {\n"
        "        float sz = o.psize > 0.0 ? o.psize : Screen.w;\n"
        "        float2 c = float2((float)(vid & 1u), (float)((vid >> 1) & 1u));\n"
        "        if (sz <= 0.0 || o.pos.w <= 0.0) {\n"
        "            o.pos = float4(0.0, 0.0, -1.0, 1.0);\n"
        "        } else {\n"
        "            float2 h = 0.5 * sz * Screen.xy * o.pos.w * float2(TexScale.z, 1.0);\n"
        "            o.pos.x += (c.x * 2.0 - 1.0) * h.x;\n"
        "            o.pos.y -= (c.y * 2.0 - 1.0) * h.y;\n"
        "            o.tex3 = float4(c, 0, 1);\n"
        "        }\n"
        "    }\n";
    const char *a = strstr(hlsl, sig), *b = a ? strstr(a, ret) : NULL;
    size_t n;
    char *out;

    if (!a || !b)
        return NULL;
    n = strlen(hlsl) + sizeof tail + 64;
    out = malloc(n);
    if (!out)
        return NULL;
    snprintf(out, n, "%.*sVS_OUT main(VS_IN i, uint vid : SV_VertexID) {%.*s%s%s",
             (int)(a - hlsl), hlsl, (int)(b - (a + sizeof sig - 1)), a + sizeof sig - 1, tail, b);
    return out;
}

static int popcount16(uint32_t m)
{
    int n = 0;
    for (; m; m &= m - 1)
        n++;
    return n;
}

static ProgEntry *prog_find(uint32_t hash,uint32_t used,int points)
{
    ProgEntry *last=vk.last_prog;
    if(last && last->hash==hash && last->used==used && last->points==points) return last;
    for(int i=0;i<vk.prog_n;++i){
        ProgEntry *e=&vk.progs[i];
        if(e->hash==hash && e->used==used && e->points==points)
            return vk.last_prog=e;
    }
    return NULL;
}

static PcVkMeshResult register_program(uint32_t hash,uint32_t used,int points,uint32_t shader)
{
    /* Commit only after successful creation. A rejected batch can use
     * CPU vertices immediately, without poisoning subsequent GPU batches. */
    int slot=0;
    if(vk.prog_n<PROG_SLOTS) slot=vk.prog_n++;
    else for(int i=1;i<PROG_SLOTS;++i)
        if(vk.progs[i].last<vk.progs[slot].last) slot=i;
    vk.last_prog=&vk.progs[slot];
    *vk.last_prog=(ProgEntry){hash,used,points,shader,++vk.prog_tick};
    static unsigned compiled;
    if(compiled++<8 || (compiled & (compiled-1))==0)
        LOG("compiled vertex program %08X (%d inputs%s) (#%u)",hash,
            popcount16(used?used:1),points?", points":"",compiled);
    return PC_VK_MESH_READY;
}

PcVkMeshResult pc_vk_prepared_vertex(uint32_t hash,uint32_t used,
                                     const uint32_t (*program)[4],uint32_t capacity)
{
    if(!pc_vk_ready()) return PC_VK_MESH_FAILED;
    if(!vkc_enabled()) return PC_VK_MESH_NEEDS_SOURCE;
    PcVertexKey key;
    size_t length=pc_vk_match_stats(NULL) ? pc_match_vertex_key(&key,used,program,capacity)
                                          : pc_vertex_key(&key,used,program,capacity);
    if(!length) return PC_VK_MESH_NEEDS_SOURCE;
    int missing=0;
    uint32_t shader=shader_module((const char *)&key,length,1,"prepared vertex",NULL,&missing);
    if(!shader) return missing?PC_VK_MESH_NEEDS_SOURCE:PC_VK_MESH_FAILED;
    ++vk.prepared_vertices;
    return register_program(hash,used,0,shader);
}

PcVkMeshResult pc_vk_prepare_program(uint32_t hash,uint32_t used,int points,const char *hlsl)
{
    if(!pc_vk_ready() || (used&0xffff0000u)) return PC_VK_MESH_FAILED;
    points=!!points;
    if(prog_find(hash,used,points)) return PC_VK_MESH_READY;
    if(!hlsl) return PC_VK_MESH_NEEDS_SOURCE;

    char *alternate=points?points_variant(hlsl):NULL;
    if(points && !alternate) return PC_VK_MESH_FAILED;
    int unsupported=0;
    uint32_t shader=compile_module(alternate?alternate:hlsl,1,"nv2a_vsh",&unsupported);
    free(alternate);
    if(!shader) return unsupported?PC_VK_MESH_UNSUPPORTED:PC_VK_MESH_FAILED;
    return register_program(hash,used,points,shader);
}

static PcVkMeshResult record_mesh(const PcVkMesh *m)
{
    uint32_t hash=m->program,used=m->attributes,consts_version=m->constant_revision;
    const char *hlsl=m->source;
    const float *consts=m->constants,*verts=m->vertices,*texscale=m->texture_scale;
    const uint16_t *idx=m->indices;
    uint32_t nverts=m->vertex_count,nidx=m->index_count;
    ProgEntry *e;
    int points = m->topology==PC_VK_POINTS, nattr = popcount16(used ? used : 1);
    VkDeviceSize stride = (VkDeviceSize)nattr * 16, vat, iat = 0;
    VkPrimitiveTopology topo;

    if(!pc_vk_ready() || !verts || !idx || !consts || !nverts || (used&0xffff0000u)
       || !isfinite(m->depth_scale) || !isfinite(texscale[0]) || !isfinite(texscale[1])
       || points!=!!vk.points) return PC_VK_MESH_FAILED;
    switch(m->topology) {
    case PC_VK_POINTS: topo=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;break;
    case PC_VK_LINES: topo=VK_PRIMITIVE_TOPOLOGY_LINE_LIST;break;
    case PC_VK_LINE_LOOP:
    case PC_VK_LINE_STRIP: topo=VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;break;
    case PC_VK_TRIANGLES: topo=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;break;
    case PC_VK_STRIP: topo=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;break;
    case PC_VK_FAN: topo=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN;break;
    default: return PC_VK_MESH_UNSUPPORTED;
    }
    int lines=topo==VK_PRIMITIVE_TOPOLOGY_LINE_LIST || topo==VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
    if(nidx<(points?1u:lines?2u:3u) || nidx==UINT32_MAX ||
       (m->topology==PC_VK_TRIANGLES && nidx%3u) || (m->topology==PC_VK_LINES && nidx%2u))
        return PC_VK_MESH_FAILED;
    uint32_t submitted=nidx+(m->topology==PC_VK_LINE_LOOP);
    const int gather=points || vk.expand_indices;
    PcVkMeshResult ready=pc_vk_prepare_program(hash,used,points,hlsl);
    if(ready!=PC_VK_MESH_READY) return ready;
    e=vk.last_prog;
    e->last=++vk.prog_tick;

    /* All ring space first: a full ring flushes the frame, which would end
     * the pass under a bound pipeline. */
    if (!draw_reserve(stride * (gather ? submitted : nverts) + 16,
                      gather ? 0 : (VkDeviceSize)submitted * 2 + 2,
                      192 * 16 + sizeof(NV2APSConstants) + 48 + 3 * vk.ubo_align)) {
        static unsigned oversized;
        if (oversized++ < 4)
            LOG("vertex program draw too large for the frame buffers (%u vertices, %u indices): skipped",
                nverts, nidx);
        return PC_VK_MESH_FAILED;
    }
    /* Reject the whole primitive on a malformed index. A bad point must
     * not turn into an unrelated sprite at the first vertex. */
    for(uint32_t i=0;i<nidx;++i)
        if(idx[i]>=nverts) return PC_VK_MESH_FAILED;
    if (gather) {
        vat = ring_take(&vk.work->vtx, stride * submitted, 16);
        pc_gather_vertices(vk.work->vtx.map+vat,verts,(size_t)stride,idx,nidx,submitted>nidx);
    } else {
        vat = ring_take(&vk.work->vtx, stride * nverts, 16);
        memcpy(vk.work->vtx.map + vat, verts, stride * nverts);
        iat = ring_take(&vk.work->idx, (VkDeviceSize)submitted * 2, 2);
        memcpy(vk.work->idx.map + iat, idx, (size_t)nidx * 2);
        if(submitted>nidx) memcpy(vk.work->idx.map+iat+(size_t)nidx*2,idx,sizeof *idx);
    }
    if (!vk.consts_frame_valid || consts_version != vk.consts_version) {
        VkDeviceSize at = ring_take(&vk.work->ubo, 192 * 16, vk.ubo_align);
        memcpy(vk.work->ubo.map + at, consts, 192 * 16);
        vk.consts_off = (uint32_t)at;
        vk.consts_version = consts_version;
        vk.consts_frame_valid = 1;
    }
    vk.dyn_off[0] = ps_constants();
    vk.dyn_off[2] = frame_constants(m->depth_scale, texscale);
    /* Any of those can have flushed, which forgets the constants' place. */
    if (!vk.consts_frame_valid) {
        VkDeviceSize at = ring_take(&vk.work->ubo, 192 * 16, vk.ubo_align);
        memcpy(vk.work->ubo.map + at, consts, 192 * 16);
        vk.consts_off = (uint32_t)at;
        vk.consts_frame_valid = 1;
    }
    vk.dyn_off[1] = vk.consts_off;

    rt_feedback_resolve();
    if(!vk.frame_open) return PC_VK_MESH_FAILED;
    pass_begin();
    kept.id = m->replay_id;
    if (kept.on) kept.whole = m->screen && kept_covers(m->screen);
    const int bound = bind_draw(e->shader, (uint8_t)nattr, (uint8_t)points, topo);
    kept.id = 0;
    kept.whole = 0;
    if (!bound) return PC_VK_MESH_FAILED;
    put_vertices(vk.work->vtx.buf, vat);
    if (points) {
        put_draw(4, nidx);
    } else {
        if (!gather) put_indices(vk.work->idx.buf, iat);
        if (gather) put_draw(submitted,1);
        else put_draw_indexed(submitted);
        if (cut_rest) {
            /* The canvas pixels of a blended cutout that write no depth. */
            gpu_work.draws++;
            gpu_work.pipeline_binds++;
            put_draw_pipeline(&(HeldPipeline){ .pipe = cut_rest, .other = cut_first, .second = 1 });
            vk.bound_pipe = cut_rest;
            if (gather) put_draw(submitted,1);
            else put_draw_indexed(submitted);
        }
    }
    sn_targets(3);
    if(sn_accessible()){if(sn_draw_serial==UINT64_MAX)sn_versions.broken=1;else sn_draw_serial++;}
    return 1;
}
PcVkMeshResult pc_vk_draw_mesh(const PcVkMesh *m)
{
    if(!m) return PC_VK_MESH_FAILED;
    if(!vsj_backend_enabled()) return record_mesh(m);
    VsjProgramArguments a={m->program,m->attributes,m->constant_revision,m->source,
        m->constants,m->depth_scale,{m->texture_scale[0],m->texture_scale[1]},
        m->vertices,m->vertex_count,m->indices,m->index_count};
    vsj_backend_event(VSJ_PROGRAM_DRAW,VSJ_PRE,&a,sizeof a,0,__func__);
    PcVkMeshResult result=record_mesh(m);
    vsj_backend_event(VSJ_PROGRAM_DRAW,VSJ_POST,&a,sizeof a,result,__func__);
    return result;
}

int d3d8_Nv2aProgramDraw(uint32_t hash,const char *hlsl,uint32_t used,const float *constants,
                        uint32_t revision,float zscale,const float texscale[2],
                        const float *verts,uint32_t nv,const uint16_t *indices,uint32_t ni)
{
    PcVkMesh m={vk.points?PC_VK_POINTS:PC_VK_TRIANGLES,hash,used,hlsl,constants,revision,
        zscale,{texscale?texscale[0]:1.0f,texscale?texscale[1]:1.0f},verts,nv,indices,ni,0,NULL};
    return pc_vk_draw_mesh(&m);
}


/* ── IDirect3DDevice8 ──────────────────────────────────────────────────── */

static HRESULT __stdcall dev_QueryInterface(IDirect3DDevice8 *s, const IID *iid, void **pp)
{ (void)s; (void)iid; (void)pp; return D3DERR_INVALIDCALL; }
static ULONG __stdcall dev_AddRef(IDirect3DDevice8 *s) { (void)s; return 1; }
static ULONG __stdcall dev_Release(IDirect3DDevice8 *s) { (void)s; return 0; }
static HRESULT __stdcall dev_GetDirect3D(IDirect3DDevice8 *s, IDirect3D8 **pp)
{ (void)s; (void)pp; return D3DERR_INVALIDCALL; }
static HRESULT __stdcall dev_GetDeviceCaps(IDirect3DDevice8 *s, void *c) { (void)s; (void)c; return D3D_OK; }
static HRESULT __stdcall dev_GetDisplayMode(IDirect3DDevice8 *s, void *m) { (void)s; (void)m; return D3D_OK; }
static HRESULT __stdcall dev_GetCreationParameters(IDirect3DDevice8 *s, void *p) { (void)s; (void)p; return D3D_OK; }
static HRESULT __stdcall dev_Reset(IDirect3DDevice8 *s, D3DPRESENT_PARAMETERS *pp)
{ (void)s; (void)pp; return D3D_OK; }

static void swapchain_make(void);

/* Some compositors continue accepting the old chain and scale its contents.
 * Track the native pixel dimensions even when acquire and present succeed.
 * Host callbacks here read cached dimensions or the native client rectangle. */
static VkExtent2D wsi_drawable(void)
{
    int w = (int)vk.tw, h = (int)vk.th;
    if (s_have_host && s_host.drawable_size)
        s_host.drawable_size(&w, &h, s_host.user);
    return (VkExtent2D){ w > 0 ? (uint32_t)w : 0, h > 0 ? (uint32_t)h : 0 };
}

/* Keep the native window through a resize, compositor restart or mode change.
 * A lost surface needs a new host surface, not another acquire on the old one. */
static void wsi_error(const char *stage, VkResult result)
{
    if (result == VK_ERROR_DEVICE_LOST) {
        device_ok(result, stage);
        return;
    }
    if (result == VK_ERROR_SURFACE_LOST_KHR)
        vk.surface_lost = 1;
    ++vk.wsi_errors;
    if (vk.wsi_errors <= 4 || vk.wsi_errors % 300 == 0)
        LOG("[WSI] %s failed (%d), attempt %u, surface=%s",
            stage, (int)result, vk.wsi_errors, vk.surface_lost ? "lost" : "retry");
}

/* Where the picture goes in a window of this size: all of it, or the largest
 * rectangle of the title's shape, centred. */
static void present_rect(uint32_t ww, uint32_t wh, VkOffset3D dst[2])
{
    D3D8PresentRect rect = d3d8_present_fit(s_aspect_num, s_aspect_den, ww, wh, s_keep_aspect);
    dst[0] = (VkOffset3D){(int32_t)rect.x, (int32_t)rect.y, 0};
    dst[1] = (VkOffset3D){(int32_t)(rect.x + rect.width), (int32_t)(rect.y + rect.height), 1};
}

#include "d3d8_vk_packed_depth.inc"

/* Everything the gamma pass needs, made the first time a ramp is in force.
 * Returns 0 if it cannot be made; the window then shows the picture as drawn. */
static int gamma_make(void)
{
    static int tried;
    VkAttachmentDescription att;
    VkAttachmentReference ref = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sub;
    VkRenderPassCreateInfo rpci = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    VkFramebufferCreateInfo fbci = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
    VkDescriptorSetLayoutBinding b[2];
    VkDescriptorSetLayoutCreateInfo dlci = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkPipelineLayoutCreateInfo plci = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkDescriptorPoolSize ps[2];
    VkDescriptorPoolCreateInfo dpci = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    VkDescriptorSetAllocateInfo ai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkWriteDescriptorSet w[2];
    VkDescriptorBufferInfo bi;
    VkDescriptorImageInfo ii;
    VkGraphicsPipelineCreateInfo ci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    VkPipelineShaderStageCreateInfo st[2];
    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkPipelineViewportStateCreateInfo vps = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkPipelineDynamicStateCreateInfo dy = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkPipelineColorBlendAttachmentState catt;
    static const VkDynamicState dyn[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    uint32_t vs, fs;

    if (vk.gamma_pipe)
        return 1;
    if (tried)
        return 0;
    tried = 1;

    /* Above 1080 lines the area reduction may sample this image. */
    if (!image_make(vk.tw, vk.th, VK_FORMAT_R8G8B8A8_UNORM,
                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT
                    | (vk.th > 1080u ? VK_IMAGE_USAGE_SAMPLED_BIT : 0),
                    VK_IMAGE_ASPECT_COLOR_BIT, &vk.final, &vk.final_mem, &vk.final_view))
        return 0;
    memset(&att, 0, sizeof att);
    att.format = VK_FORMAT_R8G8B8A8_UNORM;
    att.samples = VK_SAMPLE_COUNT_1_BIT;
    att.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    att.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    att.finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    memset(&sub, 0, sizeof sub);
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments = &ref;
    rpci.attachmentCount = 1;
    rpci.pAttachments = &att;
    rpci.subpassCount = 1;
    rpci.pSubpasses = &sub;
    /* Order the first transition after the previous transfer read, then
     * publish this pass to the swap blit, movie composition or readback. */
    static const VkSubpassDependency display_transfers[] = {
        { VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_TRANSFER_BIT,
          VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_TRANSFER_READ_BIT,
          VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0 },
        { 0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
          VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
          VK_ACCESS_TRANSFER_READ_BIT, 0 }
    };
    rpci.dependencyCount = 2;
    rpci.pDependencies = display_transfers;
    if (!match_vk.enabled && vkCreateRenderPass(vk.dev, &rpci, NULL, &vk.gamma_pass) != VK_SUCCESS)
        return 0;
    fbci.renderPass = vk.gamma_pass;
    fbci.attachmentCount = 1;
    fbci.pAttachments = &vk.final_view;
    fbci.width = vk.tw;
    fbci.height = vk.th;
    fbci.layers = 1;
    if (!match_vk.enabled && vkCreateFramebuffer(vk.dev, &fbci, NULL, &vk.gamma_fb) != VK_SUCCESS)
        return 0;

    /* b0 at binding 0, t0 at binding 8, as shaderc is told to place them. */
    memset(b, 0, sizeof b);
    b[0].binding = 0;
    b[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    b[0].descriptorCount = 1;
    b[0].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    b[1].binding = 8;
    b[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    b[1].descriptorCount = 1;
    b[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    dlci.bindingCount = 2;
    dlci.pBindings = b;
    if (vkCreateDescriptorSetLayout(vk.dev, &dlci, NULL, &vk.gamma_dsl) != VK_SUCCESS)
        return 0;
    plci.setLayoutCount = 1;
    plci.pSetLayouts = &vk.gamma_dsl;
    if (vkCreatePipelineLayout(vk.dev, &plci, NULL, &vk.gamma_pl) != VK_SUCCESS)
        return 0;
    ps[0].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER; ps[0].descriptorCount = vk.slot_count;
    ps[1].type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;  ps[1].descriptorCount = vk.slot_count;
    dpci.maxSets = vk.slot_count;
    dpci.poolSizeCount = 2;
    dpci.pPoolSizes = ps;
    if (vkCreateDescriptorPool(vk.dev, &dpci, NULL, &vk.gamma_pool) != VK_SUCCESS)
        return 0;
    ai.descriptorPool = vk.gamma_pool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &vk.gamma_dsl;
    for (unsigned i = 0; i < vk.slot_count; ++i) {
        FrameSlot *slot = &vk.slots[i];
        if (!ring_make(&slot->gamma_ubo, sizeof s_gamma, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT))
            return 0;
        if (vkAllocateDescriptorSets(vk.dev, &ai, &slot->gamma_set) != VK_SUCCESS)
            return 0;
        memset(w, 0, sizeof w);
        bi.buffer = slot->gamma_ubo.buf;
        bi.offset = 0;
        bi.range = sizeof s_gamma;
        memset(&ii, 0, sizeof ii);
        ii.imageView = vk.color_view;
        ii.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        w[0].sType = w[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w[0].dstSet = w[1].dstSet = slot->gamma_set;
        w[0].dstBinding = 0;
        w[0].descriptorCount = 1;
        w[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        w[0].pBufferInfo = &bi;
        w[1].dstBinding = 8;
        w[1].descriptorCount = 1;
        w[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        w[1].pImageInfo = &ii;
        vkUpdateDescriptorSets(vk.dev, 2, w, 0, NULL);
    }

    vs = shader_make(s_gamma_vs, 1, "gamma_vs");
    fs = shader_make(s_gamma_ps, 0, "gamma_ps");
    if (!vs || !fs)
        return 0;
    memset(st, 0, sizeof st);
    st[0].sType = st[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    st[0].module = vk.shaders[vs - 1];
    st[0].pName = "main";
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    st[1].module = vk.shaders[fs - 1];
    st[1].pName = "main";
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    vps.viewportCount = 1;
    vps.scissorCount = 1;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.lineWidth = 1.0f;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    memset(&catt, 0, sizeof catt);
    catt.colorWriteMask = 0xF;
    cb.attachmentCount = 1;
    cb.pAttachments = &catt;
    dy.dynamicStateCount = 2;
    dy.pDynamicStates = dyn;
    ci.stageCount = 2;
    ci.pStages = st;
    ci.pVertexInputState = &vi;
    ci.pInputAssemblyState = &ia;
    ci.pViewportState = &vps;
    ci.pRasterizationState = &rs;
    ci.pMultisampleState = &ms;
    ci.pColorBlendState = &cb;
    ci.pDynamicState = &dy;
    ci.layout = vk.gamma_pl;
    if (match_vk.enabled) ci.pNext = &match_output_format;
    else ci.renderPass = vk.gamma_pass;
    VkResult result=create_cached_pipeline(&ci, &vk.gamma_pipe);
    if (result != VK_SUCCESS) {
        vk.gamma_pipe = VK_NULL_HANDLE;
        if (result == VK_ERROR_DEVICE_LOST)
            return device_ok(result,"create gamma pipeline");
        LOG("the gamma pass could not be built; the window shows the picture without the ramp");
        return 0;
    }
    LOG("gamma ramp applied at presentation");
    return 1;
}

/* The picture through the ramp into vk.final, left ready to be copied from.
 * The main pass has ended; the colour target comes back as an attachment. */
static int gamma_draw_vsj_body(void)
{
    VkRenderPassBeginInfo rp = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    VkViewport vp;
    VkRect2D sc;

    if (!s_gamma_on || !gamma_make())
        return 0;
    if (vk.slot_count == FRAME_SLOTS || s_gamma_dirty) {
        memcpy(vk.work->gamma_ubo.map, s_gamma, sizeof s_gamma);
        s_gamma_dirty = 0;
    }
    image_layout(draw_cmd(), vk.color, VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    rp.renderPass = vk.gamma_pass;
    rp.framebuffer = vk.gamma_fb;
    rp.renderArea.extent.width = vk.tw;
    rp.renderArea.extent.height = vk.th;
    if (match_vk.enabled) {
        match_output(vk.final,vk.final_view,rp.renderArea,vk.gamma_pipe,vk.gamma_pl,vk.work->gamma_set);
    } else {
        vkCmdBeginRenderPass(draw_cmd(), &rp, VK_SUBPASS_CONTENTS_INLINE);
        vp.x = vp.y = 0.0f;
        vp.width = (float)vk.tw; vp.height = (float)vk.th;
        vp.minDepth = 0.0f; vp.maxDepth = 1.0f;
        sc.offset.x = sc.offset.y = 0;
        sc.extent.width = vk.tw; sc.extent.height = vk.th;
        vkCmdSetViewport(draw_cmd(), 0, 1, &vp);
        vkCmdSetScissor(draw_cmd(), 0, 1, &sc);
        vkCmdBindPipeline(draw_cmd(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.gamma_pipe);
        vkCmdBindDescriptorSets(draw_cmd(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.gamma_pl, 0, 1,
                                &vk.work->gamma_set, 0, NULL);
        vkCmdDraw(draw_cmd(), 3, 1, 0, 0);
        sn_touch(vk.final);
        vkCmdEndRenderPass(draw_cmd());
    }
    image_layout(draw_cmd(), vk.color, VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    return 1;
}
static int gamma_draw(void){
 VsjGammaArguments a={(uint32_t)s_gamma_on,vk.tw,vk.th,&s_gamma[0][0],sizeof s_gamma};
 if(vsj_backend_enabled())vsj_backend_event(VSJ_GAMMA,VSJ_PRE,&a,sizeof a,0,__func__);
 int result=gamma_draw_vsj_body();
 if(vsj_backend_enabled())vsj_backend_event(VSJ_GAMMA,VSJ_POST,&a,sizeof a,result,__func__);
 return result;
}


/* RECOMP_PRESENT_PACING=1: every two seconds, how evenly frames were
 * finished -- the line and the arithmetic of the Direct3D 11 backend's
 * d3d8_present_trace_pacing, which the test tooling reads. Without a window
 * these are frames completed, not frames shown. */
static void trace_pacing(void)
{
    static int on = -1;
    static LARGE_INTEGER freq, last, window_start;
    static double ms[512], sorted[512];
    static unsigned n;
    LARGE_INTEGER now;

    if (on < 0) {
        const char *e = getenv("RECOMP_PRESENT_PACING");
        on = e && *e == '1';
        QueryPerformanceFrequency(&freq);
    }
    if (!on)
        return;
    QueryPerformanceCounter(&now);
    if (last.QuadPart && n < 512)
        ms[n++] = (double)(now.QuadPart - last.QuadPart) * 1000.0 / (double)freq.QuadPart;
    last = now;
    if (!window_start.QuadPart)
        window_start = now;
    if (now.QuadPart - window_start.QuadPart >= 2 * freq.QuadPart && n) {
        double lo = ms[0], hi = ms[0], sum = 0, median;
        unsigned i, j, late = 0;
        for (i = 0; i < n; i++) {
            if (ms[i] < lo) lo = ms[i];
            if (ms[i] > hi) hi = ms[i];
            sum += ms[i];
            for (j = i; j > 0 && sorted[j - 1] > ms[i]; j--) sorted[j] = sorted[j - 1];
            sorted[j] = ms[i];
        }
        median = sorted[n / 2];
        for (i = 0; i < n; i++) if (ms[i] > median * 1.5) late++;
        fprintf(stderr, "[PACING] %u presents, interval %.2f / %.2f / %.2f ms (min/mean/max), "
                        "median %.2f, %u late, sync interval %d\n",
                n, lo, sum / n, hi, median, late, 0);
        n = 0;
        window_start = now;
    }
}

/* ── The host's overlay ────────────────────────────────────────────────── */

/* What the overlay draws into, per swap-chain image. Called with the device
 * idle (swapchain_make), so nothing here is still in use. The pass outlives a
 * rebuild that keeps the format (overlay_format). */
static void overlay_release(void)
{
    unsigned i;
    for (i = 0; i < SWAP_IMAGES; i++) {
        if (vk.ov_fb[i])   vkDestroyFramebuffer(vk.dev, vk.ov_fb[i], NULL);
        if (vk.ov_view[i]) vkDestroyImageView(vk.dev, vk.ov_view[i], NULL);
        vk.ov_fb[i] = VK_NULL_HANDLE;
        vk.ov_view[i] = VK_NULL_HANDLE;
    }
}

static void overlay_format(VkFormat format)
{
    if (vk.ov_pass && vk.ov_fmt != format) {
        vkDestroyRenderPass(vk.dev, vk.ov_pass, NULL);
        vk.ov_pass = VK_NULL_HANDLE;
    }
}

/* The pass and the framebuffer for this image, made the first time they are
 * wanted. Returns 0 when they cannot be made (the frame goes without). */
static int overlay_prepare(uint32_t image)
{
    VkAttachmentDescription att;
    VkAttachmentReference ref = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sub;
    VkRenderPassCreateInfo rpci = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    VkFramebufferCreateInfo fbci = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };

    if (!vk.ov_pass) {
        memset(&att, 0, sizeof att);
        att.format = vk.swap_fmt;
        att.samples = VK_SAMPLE_COUNT_1_BIT;
        att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        att.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        att.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        memset(&sub, 0, sizeof sub);
        sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount = 1;
        sub.pColorAttachments = &ref;
        rpci.attachmentCount = 1;
        rpci.pAttachments = &att;
        rpci.subpassCount = 1;
        rpci.pSubpasses = &sub;
        if (vkCreateRenderPass(vk.dev, &rpci, NULL, &vk.ov_pass) != VK_SUCCESS) {
            vk.ov_pass = VK_NULL_HANDLE;
            LOG("the overlay's render pass could not be made; the window shows the picture alone");
            return 0;
        }
        vk.ov_fmt = vk.swap_fmt;
        vk.ov_gen++;
    }
    if (vk.ov_fb[image])
        return 1;
    vi.image = vk.swap_img[image];
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = vk.swap_fmt;
    vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    vi.subresourceRange.levelCount = 1;
    vi.subresourceRange.layerCount = 1;
    if (vkCreateImageView(vk.dev, &vi, NULL, &vk.ov_view[image]) != VK_SUCCESS) {
        vk.ov_view[image] = VK_NULL_HANDLE;
        return 0;
    }
    fbci.renderPass = vk.ov_pass;
    fbci.attachmentCount = 1;
    fbci.pAttachments = &vk.ov_view[image];
    fbci.width = vk.swap_ext.width;
    fbci.height = vk.swap_ext.height;
    fbci.layers = 1;
    if (vkCreateFramebuffer(vk.dev, &fbci, NULL, &vk.ov_fb[image]) != VK_SUCCESS) {
        vk.ov_fb[image] = VK_NULL_HANDLE;
        return 0;
    }
    return 1;
}

/* Draw the host's overlay on the window's image, which is in transfer-destination
 * layout, and leave it ready to present. Returns 0 (image untouched) when there
 * is nothing to draw. */
static int overlay_draw(uint32_t image)
{
    VkRenderPassBeginInfo rp = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    D3D8VkOverlayFrame f;

    if (!s_have_overlay || !(vk.swap_usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)
            || !s_overlay.active(s_overlay.user) || !overlay_prepare(image))
        return 0;
    image_layout(draw_cmd(), vk.swap_img[image], VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    rp.renderPass = vk.ov_pass;
    rp.framebuffer = vk.ov_fb[image];
    rp.renderArea.extent = vk.swap_ext;
    vkCmdBeginRenderPass(draw_cmd(), &rp, VK_SUBPASS_CONTENTS_INLINE);
    memset(&f, 0, sizeof f);
    f.instance = vk.inst;
    f.physical_device = vk.phys;
    f.device = vk.dev;
    f.queue = vk.queue;
    f.queue_family = vk.qfam;
    f.command_buffer = draw_cmd();
    f.render_pass = vk.ov_pass;
    f.image_count = vk.swap_n;
    f.width = vk.swap_ext.width;
    f.height = vk.swap_ext.height;
    f.format = (int)vk.swap_fmt;
    f.generation = vk.ov_gen;
    vsj_backend_untracked();
    /* It gets the queue, and nothing says when it has stopped using it. */
    static int shared;
    if (!shared) shared = queue_client_enter();
    s_overlay.draw(&f, s_overlay.user);
    vkCmdEndRenderPass(draw_cmd());            /* leaves the image presentable */
    return 1;
}

/* RECOMP_WINDOW_SHOT=<file.bmp>: write what the window shows, overlay and all,
 * once, after the overlay has been drawn RECOMP_WINDOW_SHOT_FRAME times (20). For checking a menu on a
 * machine where nobody can take a screenshot. Returns 1 when this frame's
 * commands carry the copy. */
#define TOPSPIN_WINDOW_SHOT_SAFETY 1
static Ring     s_shot_ring;
static int      s_shot_pending, s_shot_done;
static unsigned s_shot_frames;

static int shot_record(uint32_t image)
{
    static const char *path;
    static int looked, after = 20;
    VkBufferImageCopy c;
    VkDeviceSize bytes = (VkDeviceSize)vk.swap_ext.width * vk.swap_ext.height * 4;

    if (!looked) {
        looked = 1;
        path = getenv("RECOMP_WINDOW_SHOT");
        if (path && !*path)
            path = NULL;
        if (getenv("RECOMP_WINDOW_SHOT_FRAME") && atoi(getenv("RECOMP_WINDOW_SHOT_FRAME")) > 0)
            after = atoi(getenv("RECOMP_WINDOW_SHOT_FRAME"));
    }
    if (!path || s_shot_done || (int)++s_shot_frames < after)
        return 0;
    if(!(vk.swap_usage&VK_IMAGE_USAGE_TRANSFER_SRC_BIT)) {
        s_shot_done=1;LOG("RECOMP_WINDOW_SHOT: surface lacks supported transfer-source usage; capture disabled");return 0;
    }
    if(vk.swap_fmt!=VK_FORMAT_B8G8R8A8_UNORM && vk.swap_fmt!=VK_FORMAT_R8G8B8A8_UNORM
       && vk.swap_fmt!=VK_FORMAT_B8G8R8A8_SRGB && vk.swap_fmt!=VK_FORMAT_R8G8B8A8_SRGB) {
        s_shot_done=1;LOG("RECOMP_WINDOW_SHOT: unsupported swapchain pixel format %u",vk.swap_fmt);return 0;
    }
    if(!vk.swap_ext.width || !vk.swap_ext.height || vk.swap_ext.width>INT32_MAX
       || vk.swap_ext.height>INT32_MAX || bytes>64u*1024u*1024u
       || image>=vk.swap_n || image>=sizeof vk.swap_img/sizeof vk.swap_img[0]) {
        s_shot_done=1;LOG("RECOMP_WINDOW_SHOT: invalid or over-budget swapchain extent/image");return 0;
    }
    if (s_shot_ring.size < bytes) {
        if (s_shot_ring.buf) {
            vkDestroyBuffer(vk.dev, s_shot_ring.buf, NULL);
            vkFreeMemory(vk.dev, s_shot_ring.mem, NULL);
        }
        if (!ring_make_ex(&s_shot_ring, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, 1)) {
            s_shot_done = 1;
            return 0;
        }
    }
    image_layout(draw_cmd(), vk.swap_img[image], VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    memset(&c, 0, sizeof c);
    c.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    c.imageSubresource.layerCount = 1;
    c.imageExtent.width = vk.swap_ext.width;
    c.imageExtent.height = vk.swap_ext.height;
    c.imageExtent.depth = 1;
    vkCmdCopyImageToBuffer(draw_cmd(), vk.swap_img[image], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           s_shot_ring.buf, 1, &c);
    image_layout(draw_cmd(), vk.swap_img[image], VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    s_shot_pending = 1;
    return 1;
}

/* After the frame has finished: the copy is in the buffer. A 32-bit BMP,
 * top-down, which every image tool reads. */
static void shot_write(void)
{
    const char *path = getenv("RECOMP_WINDOW_SHOT");
    uint32_t w = vk.swap_ext.width, h = vk.swap_ext.height, x, y;
    uint32_t pixel_bytes = w * h * 4, head[13];
    uint8_t magic[2] = { 'B', 'M' };
    int swap = vk.swap_fmt == VK_FORMAT_R8G8B8A8_UNORM || vk.swap_fmt == VK_FORMAT_R8G8B8A8_SRGB;
    int ok=1;
    FILE *f;

    s_shot_pending = 0;
    s_shot_done = 1;
    if (!device_ok(ring_invalidate(&s_shot_ring), "invalidate window readback"))
        return;
    f = path ? fopen(path, "wb") : NULL;
    if (!f) {
        LOG("RECOMP_WINDOW_SHOT: cannot write %s", path ? path : "(nothing)");
        return;
    }
    head[0] = 14 + 40 + pixel_bytes;            /* file size */
    head[1] = 0;
    head[2] = 14 + 40;                          /* pixel data offset */
    head[3] = 40;                               /* BITMAPINFOHEADER */
    head[4] = w;
    head[5] = (uint32_t)-(int32_t)h;            /* negative: top-down */
    head[6] = 1 | (32u << 16);                  /* planes, bits per pixel */
    head[7] = 0;                                /* BI_RGB */
    head[8] = pixel_bytes;
    head[9] = head[10] = 2835;
    head[11] = head[12] = 0;
    if(fwrite(magic, 1, 2, f)!=2 || fwrite(head, 4, 13, f)!=13)ok=0;
    for (y = 0; ok && y < h; y++) {
        const uint8_t *row = s_shot_ring.map + (size_t)y * w * 4;
        if (!swap) {
            if(fwrite(row, 4, w, f)!=w)ok=0;
        } else {
            for (x = 0; x < w; x++) {
                uint8_t px[4] = { row[x * 4 + 2], row[x * 4 + 1], row[x * 4], row[x * 4 + 3] };
                if(fwrite(px, 1, 4, f)!=4){ok=0;break;}
            }
        }
    }
    if(fclose(f))ok=0;
    if(!ok){remove(path);LOG("RECOMP_WINDOW_SHOT: failed writing %s",path);return;}
    LOG("final swapchain GPU picture written to %s (%ux%u); after overlay, before present", path, w, h);
}

/* Display identity is independent of the last draw target. The GPU copy
 * preserves vk.color as the stable gamma/readback source. djultra64. */
static void rt_present_copy(void)
{
    RtColor *c=rt_presented;
    if(!c) return;
    last_picture_recorded(vk.color);
    VkImageLayout old=c->layout;
    VkImageBlit b={0};
    gpu_work.copies[COPY_STAGE]++;
    gpu_span_begin(PC_VK_GPU_STAGED_COPY);
    rt_layout(c,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    image_layout(vk.cmd,vk.color,VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    if(c->raster_width==vk.tw && c->raster_height==vk.th && c->color_format==VK_FORMAT_R8G8B8A8_UNORM) {
        rt_copy(c->tex.img,vk.color,VK_IMAGE_ASPECT_COLOR_BIT,vk.tw,vk.th);
    } else {
        b.srcSubresource.aspectMask=b.dstSubresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        b.srcSubresource.layerCount=b.dstSubresource.layerCount=1;
        b.srcOffsets[1]=(VkOffset3D){(int32_t)c->raster_width,(int32_t)c->raster_height,1};
        b.dstOffsets[1]=(VkOffset3D){(int32_t)vk.tw,(int32_t)vk.th,1};
        put_blit(c->tex.img,vk.color,&b);
        sn_touch(vk.color);
    }
    image_layout(vk.cmd,vk.color,VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    rt_layout(c,old);
    gpu_span_end();
}

/* Move the existing resolve forward in the same command stream. This is
 * neither a queue submission nor a second copy. The stall may arrive after
 * the title has reused this exact image, even with a different format. */
void pc_vk_stage_display(uint32_t color)
{
    rt_display_resolved=0;
    rt_presented=NULL;
    rt_missing_at_completion=color;
    if(!vk.ready || vk.device_failed || !color) return;
    RtColor *c=rt_find(color);
    if(!c || c->depth_only || c->color_bytes!=4) return;
    frame_begin();
    if(!vk.frame_open) return;
    pass_end();
    rt_presented=c;
    c->displayed=1;
    rt_missing_at_completion=0;
    rt_note_use(&c->life);
    if(kept.on && kept.staged) kept.broken="two pictures";
    kept.end=kept.count;
    rt_present_copy();
    rt_display_resolved=1;
    rt_display_recording=vk.frame;
    rt_display_draws=gpu_work.draws;
    kept.staged=kept.count;
}

#include "d3d8_vk_last_picture.inc"
#include "d3d8_vk_reduce.inc"

/* A finished picture of the canvas's size, a transfer source, to the window's
 * image, a transfer destination. The view is for a reduction by area. picture
 * is for last_picture_shown, once the window has accepted it. 0 if the device
 * failed. */
static int window_blit(VkImage from, VkImageView view, uint32_t image, WindowPicture *picture)
{
    VkImageBlit blit;
    const VkClearColorValue black = { .float32 = { 0, 0, 0, 1 } };
    const VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };

    memset(&blit, 0, sizeof blit);
    blit.srcSubresource.aspectMask = blit.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    blit.srcSubresource.layerCount = blit.dstSubresource.layerCount = 1;
    blit.srcOffsets[1].x = (int32_t)vk.tw;
    blit.srcOffsets[1].y = (int32_t)vk.th;
    blit.srcOffsets[1].z = 1;
    present_rect(vk.swap_ext.width, vk.swap_ext.height, blit.dstOffsets);
    const uint32_t out_width = (uint32_t)(blit.dstOffsets[1].x - blit.dstOffsets[0].x);
    const uint32_t out_height = (uint32_t)(blit.dstOffsets[1].y - blit.dstOffsets[0].y);
    output_kind = output_choose(out_width, out_height);
    if (output_kind == OUTPUT_AREA) {
        if (reduce_draw(from, view, out_width, out_height)) {
            from = reduce.image;
            last_picture_recorded(from);
            blit.srcOffsets[1] = (VkOffset3D){(int32_t)out_width, (int32_t)out_height, 1};
        } else {
            output_kind = OUTPUT_LINEAR;
            gpu_work.reduce_failures++;
        }
        if (vk.device_failed) return 0;
    }
    /* A full-extent blit overwrites every pixel. Only letterboxing or
     * pillarboxing needs a black background and the extra barrier. */
    if (blit.dstOffsets[0].x || blit.dstOffsets[0].y ||
        blit.dstOffsets[1].x != (int32_t)vk.swap_ext.width ||
        blit.dstOffsets[1].y != (int32_t)vk.swap_ext.height) {
        vkCmdClearColorImage(draw_cmd(), vk.swap_img[image], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                             &black, 1, &range);
        /* Final swapchain WAW: command order alone does not make the clear
         * visible before the overlapping blit. Own integration: djultra64. */
        VkImageMemoryBarrier clear_to_blit = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = vk.swap_img[image],
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
        };
        vkCmdPipelineBarrier(draw_cmd(), VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                             0, NULL, 0, NULL, 1, &clear_to_blit);
    }
    vkCmdBlitImage(draw_cmd(), from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   vk.swap_img[image], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
                   s_linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
    *picture = (WindowPicture){ from, blit, vk.swap_ext };
    return 1;
}

/* When the title's last picture, or the one in between that took its turn, was
 * given to the window. */
static uint64_t title_queued_ns = PC_VK_NS_UNKNOWN;
uint64_t pc_vk_title_queued_ns(void) { return title_queued_ns; }
int pc_vk_title_result(uint64_t present_id, PcVkResult *result)
{
    if (!present_id || present_id != title_result_id || !result) return 0;
    *result = title_result;
    return 1;
}
#include "d3d8_vk_scanout.inc"
#include "d3d8_vk_between.inc"

/* Whether this recording will be shown at exactly half the canvas, from the
 * window as it is now. The swap chain must already have the window's size and
 * be usable: anything pending keeps the ordinary cutouts. Once per recording.
 * A resize between here and its present still affects that one picture. */
static int cut_half(void)
{
    static uint64_t recording = UINT64_MAX;
    static int half;
    if (recording == vk.frame) return half;
    recording = vk.frame;
    half = 0;
    if (vk.th <= REDUCE_ORDINARY_LINES || !vk.window_requested || !vk.swap || vk.surface_lost
        || vk.must_replace_swap || scene_source_active()) return 0;
    const VkExtent2D pixels = wsi_drawable();
    if (!pixels.width || !pixels.height || pixels.width != vk.swap_drawable.width
        || pixels.height != vk.swap_drawable.height) return 0;
    VkOffset3D to[2];
    present_rect(vk.swap_ext.width, vk.swap_ext.height, to);
    half = output_choose((uint32_t)(to[1].x - to[0].x), (uint32_t)(to[1].y - to[0].y)) == OUTPUT_HALF;
    return half;
}

/* Log a change in the *displayed* source, independent of attachments that
 * happen to be active when the title flips. No readback or GPU query.
 * Rotating back buffers and camera clips do not constitute changes. */
static void trace_raster(int queued)
{
    const RtColor *c = rt_presented;
    const uint32_t ww = queued ? vk.swap_ext.width : 0;
    const uint32_t wh = queued ? vk.swap_ext.height : 0;
    D3D8PresentRect rect = d3d8_present_fit(s_aspect_num, s_aspect_den, ww, wh, s_keep_aspect);
    const uint32_t logical_w = c ? c->desc.width : vk.lw;
    const uint32_t logical_h = c ? c->desc.height : vk.lh;
    const uint32_t rw = c ? c->raster_width : vk.tw;
    const uint32_t rh = c ? c->raster_height : vk.th;
    const uint32_t key[] = { c != NULL, logical_w, logical_h, rw, rh, vk.tw, vk.th,
                             ww, wh, rect.x, rect.y, rect.width, rect.height,
                             queued ? (uint32_t)output_kind : OUTPUT_NONE };
    static uint32_t last[sizeof key / sizeof key[0]];
    static uint64_t changes, last_report;
    if (!memcmp(last, key, sizeof key)) return;
    memcpy(last, key, sizeof key);
    /* Bound noisy resizes and pathological games alternating sources. */
    if (++changes > 64 && rt_presents - last_report < 300) return;
    last_report = rt_presents;
    LOG("[RASTER] frame=%llu source=%s logical=%ux%u raster=%ux%u canvas=%ux%u "
        "window=%ux%u viewport=%ux%u+%u+%u changes=%llu targets_mib=%llu/%llu output=%s",
        (unsigned long long)rt_presents, c ? "target" : "main", logical_w, logical_h,
        rw, rh, vk.tw, vk.th, ww, wh, rect.width, rect.height, rect.x, rect.y,
        (unsigned long long)changes, (unsigned long long)(rt_gpu_bytes >> 20),
        (unsigned long long)(rt_budget >> 20), output_names[queued ? output_kind : OUTPUT_NONE]);
}

#include "pc_selector.inc"

static PcVkResult canvas_present(void)
{
    uint32_t image = 0;
    VkResult r;
    int have = 0, shot = 0, suboptimal = 0;
    uint32_t first = 0;                 /* the window's image for the picture in between */
    WindowPicture picture = {0}, other = {0};
    VkSemaphore acquired = VK_NULL_HANDLE;

    PcVkResult result = vk.window_requested ? PC_VK_SKIPPED : PC_VK_OFFSCREEN;
    PcVkFrameEvent *event = &gpu_frames[gpu_frame % GPU_FRAMES].event;
    if (!vk.ready)
        return PC_VK_FAILED;
    {
        /* The line the Direct3D 11 backend prints every two seconds; the
         * unattended-run tooling reads the frame rate from it. */
        static uint32_t frames;
        static ULONGLONG last;
        ULONGLONG now = GetTickCount64();
        frames++;
        if (!last)
            last = now;
        if (now - last >= 2000) {
            LARGE_INTEGER qf;
            QueryPerformanceFrequency(&qf);
            fprintf(stderr, "  [D3D] %.1fs: %u present (%.1f fps)\n", (double)(now - last) / 1000.0,
                    frames, (double)frames * 1000.0 / (double)(now - last));
            fprintf(stderr, "  [VKPERF] a frame is %.2f ms: GPU fence %.2f, acquire %.2f, present %.2f\n",
                        (double)(now - last) / frames,
                        (double)g_fence_wait_ticks * 1000.0 / (double)qf.QuadPart / frames,
                        (double)g_acquire_ticks * 1000.0 / (double)qf.QuadPart / frames,
                        (double)g_present_ticks * 1000.0 / (double)qf.QuadPart / frames);
            g_fence_wait_ticks = g_acquire_ticks = g_present_ticks = 0;
            if (g_queue_stats.queued || g_queue_stats.skipped) {
                PcPresentReport perf = pc_present_finish(&g_queue_stats);
                const double ms = qf.QuadPart > 0 ? 1000.0 / (double)qf.QuadPart : 0;
                char screen[640];
                scanout_text(screen, sizeof screen);
                LOG("[FRAME-PACING] queued=%u skipped=%u samples=%u queue_interval_ms "
                    "min=%.2f p50=%.2f p95=%.2f p99=%.2f max=%.2f%s",
                    perf.queued, perf.skipped, perf.samples, perf.low * ms, perf.p50 * ms,
                    perf.p95 * ms, perf.p99 * ms, perf.high * ms, screen);
            }
            gpu_work_lines();
            match_report();
            figure_line();
            cut_line(0);
            cache_perf_line();
            cache_tick(now);
            fflush(stderr);
            frames = 0;
            last = now;
        }
    }
    frame_begin();
    if (!vk.frame_open) return PC_VK_FAILED;
    pass_end();

    if(!rt_display_resolved) rt_present_copy();
    selector_draw();
    rt_display_resolved=0;
    rt_missing_at_completion=0;
    rt_presents++; /* ages render targets for reclaim */
    ++read_receipt;
    display_effect = VK_NULL_HANDLE;
    if (scene_source_active()) {
        dpt_source_only();
        /* Continuous delayed stream owns WSI until a genuine drained cut.
         * Capture failure never substitutes an undelayed original frame. */
        scene_source_receipt();
        frame_submit_wait(VK_NULL_HANDLE); /* Original guest completion work. */
        if (vk.device_failed) return PC_VK_FAILED;
        (void)d3d8_vk_scene_wsi_maintenance();
        trace_pacing();
        return PC_VK_DEFERRED;
    }
    /* Upload before acquiring; the plane is mixed into the finished canvas. */
    const int plane = video.visible && video_upload();
    VkExtent2D pixels = vk.window_requested ? wsi_drawable() : (VkExtent2D){0};
    int visible = pixels.width && pixels.height;
    if (visible && (!vk.swap || vk.surface_lost || vk.must_replace_swap ||
                    pixels.width != vk.swap_drawable.width ||
                    pixels.height != vk.swap_drawable.height))
        swapchain_make();
    if (visible && vk.swap && !vk.surface_lost && !vk.must_replace_swap && !vk.device_failed &&
        later_spare(&image, &acquired)) {
        have = 1;                       /* of a picture that was left out: there is nothing to wait for */
        event->acquire_ns = 0;
    } else if (visible && vk.swap && !vk.surface_lost && !vk.must_replace_swap && !vk.device_failed) {
        /* A short wait: a covered or minimised window may have no image to
         * give, and the title must keep running at its own pace regardless. */
        LARGE_INTEGER qa, qb;
        int dpt_a_ok=QueryPerformanceCounter(&qa);
        r = vkAcquireNextImageKHR(vk.dev, vk.swap, 20 * 1000 * 1000ull, vk.work->acquired,
                                  VK_NULL_HANDLE, &image);
        int dpt_b_ok=QueryPerformanceCounter(&qb);
        dpt_result(DPT_ACQUIRE, (int32_t)r);
        dpt_ticks(DPT_ACQUIRE,dpt_a_ok&&dpt_b_ok,dpt_a_ok?qa.QuadPart:0,dpt_b_ok?qb.QuadPart:0);
        if (dpt_a_ok && dpt_b_ok)
            g_acquire_ticks += (uint64_t)(qb.QuadPart - qa.QuadPart);
        event->acquire_ns = dpt_a_ok && dpt_b_ok ? ticks_ns(qb.QuadPart - qa.QuadPart) : PC_VK_NS_UNKNOWN;
        if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) {
            if (image >= vk.swap_n) {
                device_ok(VK_ERROR_INITIALIZATION_FAILED,"acquired image index outside chain");
                return PC_VK_FAILED;
            }
            have = 1;
            acquired = vk.work->acquired;
            suboptimal = r == VK_SUBOPTIMAL_KHR;
        } else if (r == VK_ERROR_OUT_OF_DATE_KHR) {
            vk.must_replace_swap = 1;
            swapchain_make();
        } else if (r != VK_TIMEOUT && r != VK_NOT_READY) {
            wsi_error("acquire", r);
        }
        /* VK_NOT_READY, VK_TIMEOUT: no image free; this frame is not shown. */
    }
    if (vk.device_failed) return PC_VK_FAILED;
    const int keep = between_keep_begin(have);
    const int pair = keep && between_pair_begin(&first);
    if (vk.device_failed) return PC_VK_FAILED;
    /* Also without a swap image (minimised or occluded window): capturing this
     * present must give the colours of a shown frame. djultra64. */
    if (s_gamma_on) gpu_span_begin(PC_VK_GPU_COMPOSE);
    const int ramped = gamma_draw();
    gpu_span_end();
    if (vk.device_failed) return PC_VK_FAILED;
    if (ramped) {
        display_effect = vk.final;
        last_picture_recorded(vk.final);
    }
    if (plane) last_picture_recorded(video.out);
    if (have) {
        VkImage from = vk.color;
        if (ramped)
            from = vk.final;                /* already a transfer source */
        else
            image_layout(draw_cmd(), vk.color, VK_IMAGE_ASPECT_COLOR_BIT,
                         VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        image_layout(draw_cmd(), vk.swap_img[image], VK_IMAGE_ASPECT_COLOR_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        if (plane) {
            gpu_span_begin(PC_VK_GPU_COMPOSE);
            video_compose(from);
            from = video.out;
        }
        gpu_span_begin(PC_VK_GPU_OUTPUT);
        if (pair && !between_pair_draw(first, &other)) return PC_VK_FAILED;
        if (!window_blit(from, plane ? video.out_view : ramped ? vk.final_view : vk.color_view, image, &picture))
            return PC_VK_FAILED;
        if (overlay_draw(image))
            shot = shot_record(image);
        else
            image_layout(draw_cmd(), vk.swap_img[image], VK_IMAGE_ASPECT_COLOR_BIT,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        if (!ramped)
            image_layout(draw_cmd(), vk.color, VK_IMAGE_ASPECT_COLOR_BIT,
                         VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        gpu_span_end();
    } else if (plane) {
        gpu_span_begin(PC_VK_GPU_COMPOSE);
        if (!ramped)
            image_layout(draw_cmd(), vk.color, VK_IMAGE_ASPECT_COLOR_BIT,
                         VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        video_compose(ramped ? vk.final : vk.color);
        if (!ramped)
            image_layout(draw_cmd(), vk.color, VK_IMAGE_ASPECT_COLOR_BIT,
                         VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        gpu_span_end();
    }
    VkSemaphore ready = have ? vk.swap_ready[image] : VK_NULL_HANDLE;
    frame_enqueue_two((const VkSemaphore[2]){ acquired,
                                              pair ? between.acquired : VK_NULL_HANDLE },
                      (const VkSemaphore[2]){ ready, pair ? vk.swap_ready[first] : VK_NULL_HANDLE });
    if (!vk.work->serial || vk.device_failed) return PC_VK_FAILED;
    if (keep && (!pair || between_pair_present(first, &other, &picture))) {
        /* The title's picture is complete in an image of the window. It is
         * given to the window later, see pc_vk_show_later. */
        later_keep(image, &picture);
        if (vk.slot_count == 1) frame_drain_for(DRAIN_ONE_SLOT);
        trace_pacing();
        return vk.device_failed ? PC_VK_FAILED : PC_VK_KEPT;
    }
    if (vk.device_failed) return PC_VK_FAILED;
    if (!ready) frame_drain_for(DRAIN_NO_SIGNAL);
    if (vk.device_failed) return PC_VK_FAILED;
    if (!vk.window_requested) trace_raster(0);
    if (have) {
        VkPresentInfoKHR pi = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
        if (ready) {
            pi.waitSemaphoreCount = 1;
            pi.pWaitSemaphores = &ready;
        }
        pi.swapchainCount = 1;
        pi.pSwapchains = &vk.swap;
        pi.pImageIndices = &image;
        ScanoutRequest shown = {0};
        pi.pNext = scanout_request(&shown);
        LARGE_INTEGER qa, qb;
        int dpt_a_ok=QueryPerformanceCounter(&qa);
        r = vkQueuePresentKHR(vk.queue, &pi);
        int dpt_b_ok=QueryPerformanceCounter(&qb);
        dpt_result(DPT_QUEUE_PRESENT, (int32_t)r);
        dpt_ticks(DPT_QUEUE_PRESENT,dpt_a_ok&&dpt_b_ok,dpt_a_ok?qa.QuadPart:0,dpt_b_ok?qb.QuadPart:0);
        if (dpt_a_ok && dpt_b_ok)
            g_present_ticks += (uint64_t)(qb.QuadPart - qa.QuadPart);
        event->queue_ns = dpt_a_ok && dpt_b_ok ? ticks_ns(qb.QuadPart - qa.QuadPart) : PC_VK_NS_UNKNOWN;
        event->time_ns = dpt_b_ok ? ticks_ns(qb.QuadPart) : PC_VK_NS_UNKNOWN;
        if (r == VK_ERROR_DEVICE_LOST) {
            device_ok(r,"present");
            return PC_VK_FAILED;
        }
        /* Host overlays can own single-buffered resources. Explicit
         * snapshots/WSI leases and captures require a fully fenced cut. */
        if (ready && (vk.slot_count == 1 || shot || vk.work->capture || sn_enabled ||
                      s_have_overlay || (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR))) {
            frame_drain_for(vk.slot_count == 1 ? DRAIN_ONE_SLOT : shot || vk.work->capture ? DRAIN_CAPTURE :
                            sn_enabled ? DRAIN_SNAPSHOT : s_have_overlay ? DRAIN_OVERLAY : DRAIN_WINDOW);
        }
        if (vk.device_failed) return PC_VK_FAILED;
        if (shot && s_shot_pending) {
            shot_write();
            if (vk.device_failed) return PC_VK_FAILED;
        }
        const int queued = r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR;
        if (queued) {
            title_queued_ns = event->time_ns;
            scanout_queued(&shown, event->time_ns, event->gpu_ns, vk.slot_count == 1);
        }
        else if (shown.id && r != VK_ERROR_OUT_OF_DATE_KHR && r != VK_ERROR_SURFACE_LOST_KHR)
            scanout_refuse("an image was refused", (int)r);     /* the next chain is made without */
        pc_present_observe(&g_queue_stats, queued, dpt_b_ok ? qb.QuadPart : 0);
        if (queued) { result = PC_VK_QUEUED; last_picture_shown(&picture); trace_raster(1); }
        if (!queued) {
            /* A failed enqueue can strand both an acquired image and an
             * unconsumed signal. A minimized window or failed capabilities
             * query can defer replacement across several calls. */
            vk.must_replace_swap = 1;
            if (r != VK_ERROR_OUT_OF_DATE_KHR) wsi_error("present", r);
            swapchain_make();
        } else {
            if (vk.wsi_errors)
                LOG("[WSI] presentation recovered after %u failures", vk.wsi_errors);
            vk.wsi_errors = 0;
            /* Consume the acquired semaphore and present its image before
             * retiring the chain. A continuously suboptimal compositor must
             * not force a device-wide idle on every frame. */
            if (suboptimal || r == VK_SUBOPTIMAL_KHR) {
                if (!vk.refreshed_suboptimal) {
                    swapchain_make();
                    vk.refreshed_suboptimal = vk.swap && !vk.wsi_errors;
                }
            } else {
                vk.refreshed_suboptimal = 0;
            }
        }
        trace_pacing();
    }
    if (!have && vk.window_requested)
        pc_present_observe(&g_queue_stats, 0, 0);
    if (!have)
        trace_pacing();
    /* Explicit WSI leases retain the original synchronous boundary. */
    (void)d3d8_vk_scene_wsi_maintenance();
    return vk.device_failed ? PC_VK_FAILED : result;
}

PcVkResult pc_vk_present(PcVkFrame *frame)
{
    if (frame) *frame = (PcVkFrame){ .result = PC_VK_FAILED };
    between.took = 0;
    pc_vk_drop_later();                 /* its turn has passed: this one waits for nothing */
    title_queued_ns = PC_VK_NS_UNKNOWN;
    if (!vk.ready) return gpu_present_close(PC_VK_FAILED);
    dpt_begin_present();
    vsj_backend_boundary(VSJ_HOST_ENTER, 0, 0);
    PcVkResult result = canvas_present();
    dpt_end_present(result == PC_VK_FAILED ? (int32_t)D3DERR_INVALIDCALL : 0);
    kept.begun = 0;
    between.shown = NULL;
    between.keep = 0;
    between.before = gpu_present_id;
    vsj_backend_boundary(VSJ_HOST_LEAVE, 0, 0);
    if (result != PC_VK_FAILED) {
        vk.canvas_present_submission = vk.frame;
        if (frame) *frame = (PcVkFrame){read_receipt, vk.tw, vk.th, result};
    }
    result = gpu_present_close(result);
    /* The image itself was reported above. What became of the ones before it
     * follows, and never the other way round. */
    if (result != PC_VK_FAILED) scanout_collect();
    return result;
}

static HRESULT __stdcall dev_Present(IDirect3DDevice8 *s, const RECT *src, const RECT *dst,
                                     HWND window, void *dirty)
{
    (void)s; (void)src; (void)dst; (void)window; (void)dirty;
    return pc_vk_present(NULL) == PC_VK_FAILED ? D3DERR_INVALIDCALL : D3D_OK;
}


static HRESULT __stdcall dev_GetBackBuffer(IDirect3DDevice8 *s, INT i, DWORD t, IDirect3DSurface8 **pp)
{
    VkBackSurface *b;
    (void)s; (void)i; (void)t;
    if (!pp || !vk.ready)
        return D3DERR_INVALIDCALL;
    b = calloc(1, sizeof *b);
    if (!b)
        return D3DERR_INVALIDCALL;
    b->iface.lpVtbl = &g_sf_vtbl;
    b->ref = 1;
    *pp = &b->iface;
    return D3D_OK;
}

static HRESULT __stdcall dev_BeginScene(IDirect3DDevice8 *s) { (void)s; return D3D_OK; }
static HRESULT __stdcall dev_EndScene(IDirect3DDevice8 *s) { (void)s; return D3D_OK; }

/* The whole target, whatever the scissor and the colour mask say, as the
 * Direct3D 11 backend clears it. */
static HRESULT canvas_clear(DWORD count, const D3DRECT *rects,
                            DWORD flags, D3DCOLOR color, float z, DWORD stencil)
{
    VkClearAttachment att[2];
    VkClearRect rect;
    uint32_t n = 0;

    if (!vk.ready || (count && !rects)
        || (count && rt_active && (!rt_active->desc.width || !rt_active->desc.height)))
        return D3DERR_INVALIDCALL;
    for (DWORD i=0;i<count;i++)
        if (rects[i].x2<rects[i].x1 || rects[i].y2<rects[i].y1)
            return D3DERR_INVALIDCALL;
    memset(att, 0, sizeof att);
    if ((flags & D3DCLEAR_TARGET) && !(rt_active && rt_active->depth_only)) {
        att[n].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        color_to_float(color, att[n].clearValue.color.float32);
        n++;
    }
    if ((flags & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL)) && (!rt_active || rt_active->depth)) {
        if (flags & D3DCLEAR_ZBUFFER) att[n].aspectMask |= VK_IMAGE_ASPECT_DEPTH_BIT;
        if (flags & D3DCLEAR_STENCIL) att[n].aspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;
        att[n].clearValue.depthStencil.depth = z;
        att[n].clearValue.depthStencil.stencil = stencil & 0xFF;
        n++;
    }
    if (!n)
        return D3D_OK;
    frame_begin();
    if (!vk.frame_open) return D3DERR_INVALIDCALL;
    pass_begin();
    memset(&rect, 0, sizeof rect);
    rect.rect.extent.width = rt_active?rt_active->raster_width:vk.tw;
    rect.rect.extent.height = rt_active?rt_active->raster_height:vk.th;
    rect.layerCount = 1;
    if (!count) {
        gpu_work.clears++;
        put_clear(n, att, &rect);
        sn_targets(((flags&D3DCLEAR_TARGET)?1u:0)|((flags&(D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL))?2u:0));
    } else {
        /* NV097 clear rectangles use raster pixels, as surface clip does.
         * Expand to the selected attachment's AA backing dimensions exactly
         * once; explicit rectangles remain independent of draw scissor.
         * Inclusive NV endpoints were already converted to exclusive D3DRECT
         * endpoints by PGRAPH. Host-main API keeps its canvas scaling.
         * Own compatibility work: djultra64. */
        const uint32_t lw=rt_active?rt_active->desc.width:vk.lw;
        const uint32_t lh=rt_active?rt_active->desc.height:vk.lh;
        const uint32_t width=rect.rect.extent.width,height=rect.rect.extent.height;
        for (DWORD i=0;i<count;i++) {
            uint32_t left=raster_edge(rects[i].x1,lw,width);
            uint32_t top=raster_edge(rects[i].y1,lh,height);
            uint32_t right=raster_edge(rects[i].x2,lw,width);
            uint32_t bottom=raster_edge(rects[i].y2,lh,height);
            if(left>=right || top>=bottom)continue;
            rect.rect.offset=(VkOffset2D){(int32_t)left,(int32_t)top};
            rect.rect.extent=(VkExtent2D){right-left,bottom-top};
            gpu_work.clears++;
            put_clear(n,att,&rect);
            sn_targets(((flags&D3DCLEAR_TARGET)?1u:0)|((flags&(D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL))?2u:0));
        }
    }
    return D3D_OK;
}
static HRESULT record_clear(DWORD count,const D3DRECT*rects,DWORD flags,D3DCOLOR color,float depth,DWORD stencil){
 if(!vsj_backend_enabled())return canvas_clear(count,rects,flags,color,depth,stencil);
 VsjClearArguments a={count,flags,color,stencil,depth,rects};vsj_backend_event(VSJ_CLEAR,VSJ_PRE,&a,sizeof a,0,__func__);
 HRESULT result=canvas_clear(count,rects,flags,color,depth,stencil);
 vsj_backend_event(VSJ_CLEAR,VSJ_POST,&a,sizeof a,result,__func__);return result;
}
static HRESULT __stdcall dev_Clear(IDirect3DDevice8*s,DWORD count,const D3DRECT*rects,DWORD flags,D3DCOLOR color,float depth,DWORD stencil){
    (void)s;
    return record_clear(count,rects,flags,color,depth,stencil);
}

int pc_vk_ready(void) { return vk.ready && !vk.device_failed; }

int pc_vk_clear(const PcVkRect *region,uint32_t flags,uint32_t argb,float depth,uint32_t stencil)
{
    if(flags & ~(PC_VK_CLEAR_COLOR|PC_VK_CLEAR_DEPTH|PC_VK_CLEAR_STENCIL)) return 0;
    D3DRECT rect;
    if(region) rect=(D3DRECT){region->x1,region->y1,region->x2,region->y2};
    return SUCCEEDED(record_clear(region!=NULL,region?&rect:NULL,flags,argb,depth,stencil));
}

/* Replace a whole material in one call. Keep one set of shader inputs for
 * rendering, snapshots and diagnostics, including alpha-only writes. */
int pc_vk_set_material(const PcVkMaterial *m)
{
    if(!pc_vk_ready() || !m) return 0;
    vk.rs[D3DRS_ZENABLE]=m->depth_test;
    vk.rs[D3DRS_ZFUNC]=m->depth_func;
    vk.rs[D3DRS_ZWRITEENABLE]=m->depth_write;
    vk.rs[D3DRS_STENCILENABLE]=m->stencil_test;
    vk.rs[D3DRS_STENCILFUNC]=m->stencil_func;
    vk.rs[D3DRS_STENCILREF]=m->stencil_ref;
    vk.rs[D3DRS_STENCILMASK]=m->stencil_read;
    vk.rs[D3DRS_STENCILWRITEMASK]=m->stencil_write;
    vk.rs[D3DRS_STENCILFAIL]=m->stencil_fail;
    vk.rs[D3DRS_STENCILZFAIL]=m->depth_fail;
    vk.rs[D3DRS_STENCILPASS]=m->stencil_pass;
    vk.rs[D3DRS_CULLMODE]=m->cull;
    vk.rs[D3DRS_ALPHABLENDENABLE]=m->blend;
    vk.rs[D3DRS_SRCBLEND]=m->src;
    vk.rs[D3DRS_DESTBLEND]=m->dst;
    vk.rs[D3DRS_BLENDOP]=m->operation;
    vk.rs[D3DRS_ALPHATESTENABLE]=m->alpha_test;
    vk.rs[D3DRS_ALPHAREF]=m->alpha_ref;
    vk.rs[D3DRS_ALPHAFUNC]=m->alpha_func;
    vk.rs[D3DRS_COLORWRITEENABLE]=m->color_mask;
    d3d8_SetBlendColor(m->constant);
    return 1;
}


static HRESULT __stdcall dev_SetTransform(IDirect3DDevice8 *s, D3DTRANSFORMSTATETYPE st, const D3DMATRIX *m)
{ (void)s; (void)st; (void)m; return D3D_OK; }
static HRESULT __stdcall dev_GetTransform(IDirect3DDevice8 *s, D3DTRANSFORMSTATETYPE st, D3DMATRIX *m)
{ (void)s; (void)st; if (m) memset(m, 0, sizeof *m); return D3D_OK; }

static HRESULT __stdcall dev_SetRenderState(IDirect3DDevice8 *s, D3DRENDERSTATETYPE st, DWORD v)
{
    (void)s;
    if ((DWORD)st < MAX_RS)
        vk.rs[(DWORD)st] = v;
    return D3D_OK;
}
static HRESULT __stdcall dev_GetRenderState(IDirect3DDevice8 *s, D3DRENDERSTATETYPE st, DWORD *pv)
{
    (void)s;
    if (!pv || (DWORD)st >= MAX_RS) return D3DERR_INVALIDCALL;
    *pv = vk.rs[(DWORD)st];
    return D3D_OK;
}
static HRESULT __stdcall dev_SetTextureStageState(IDirect3DDevice8 *s, DWORD stage,
                                                  D3DTEXTURESTAGESTATETYPE type, DWORD v)
{
    (void)s;
    if (stage < STAGES && (DWORD)type < 32)
        vk.tss[stage][(DWORD)type] = v;
    return D3D_OK;
}
static HRESULT __stdcall dev_GetTextureStageState(IDirect3DDevice8 *s, DWORD stage,
                                                  D3DTEXTURESTAGESTATETYPE type, DWORD *pv)
{
    (void)s;
    if (!pv || stage >= STAGES || (DWORD)type >= 32) return D3DERR_INVALIDCALL;
    *pv = vk.tss[stage][(DWORD)type];
    return D3D_OK;
}
static HRESULT __stdcall dev_SetTexture(IDirect3DDevice8 *s, DWORD stage, IDirect3DBaseTexture8 *t)
{
    (void)s;
    if (stage < STAGES)
        vk.tex[stage] = (VkTex *)t;
    return D3D_OK;
}
static HRESULT __stdcall dev_GetTexture(IDirect3DDevice8 *s, DWORD stage, IDirect3DBaseTexture8 **pp)
{
    (void)s;
    if (!pp || stage >= STAGES) return D3DERR_INVALIDCALL;
    *pp = (IDirect3DBaseTexture8 *)vk.tex[stage];
    if (vk.tex[stage])
        vk.tex[stage]->ref++;
    return D3D_OK;
}
static HRESULT __stdcall dev_SetStreamSource(IDirect3DDevice8 *s, UINT n, IDirect3DVertexBuffer8 *vb, UINT stride)
{ (void)s; (void)n; (void)vb; (void)stride; return D3D_OK; }
static HRESULT __stdcall dev_GetStreamSource(IDirect3DDevice8 *s, UINT n, IDirect3DVertexBuffer8 **pp, UINT *stride)
{ (void)s; (void)n; if (pp) *pp = NULL; if (stride) *stride = 0; return D3D_OK; }
static HRESULT __stdcall dev_SetIndices(IDirect3DDevice8 *s, IDirect3DIndexBuffer8 *ib, UINT base)
{ (void)s; (void)ib; (void)base; return D3D_OK; }
static HRESULT __stdcall dev_GetIndices(IDirect3DDevice8 *s, IDirect3DIndexBuffer8 **pp, UINT *base)
{ (void)s; if (pp) *pp = NULL; if (base) *base = 0; return D3D_OK; }

static HRESULT __stdcall dev_DrawPrimitive(IDirect3DDevice8 *s, D3DPRIMITIVETYPE pt, UINT start, UINT count)
{ (void)s; (void)pt; (void)start; (void)count; return D3DERR_INVALIDCALL; }
static HRESULT __stdcall dev_DrawIndexedPrimitive(IDirect3DDevice8 *s, D3DPRIMITIVETYPE pt,
                                                  UINT minv, UINT nv, UINT start, UINT count)
{ (void)s; (void)pt; (void)minv; (void)nv; (void)start; (void)count; return D3DERR_INVALIDCALL; }

/* Exact state used by fixed draws, identified by the bound YUV texture.
 * The diagnostic never starts a pass or reads GPU pixels. djultra64. */
#define TOPSPIN_MOVIE_TRACE_DIAGNOSTIC 1
static void movie_trace_fixed(const void *data, unsigned stride, unsigned count)
{
    static int enabled=-1;
    typedef struct {uint32_t dims[10],rs[MAX_RS],tss[32];VkRect2D sc;float bounds[8];} Tuple;
    static Tuple seen[16];static unsigned shown;
    const VkTex *tex=vk.tex[0];Tuple t;unsigned i,j,finite=0;
    if(enabled<0){const char*e=getenv("TOPSPIN_MOVIE_TRACE");enabled=e&&!strcmp(e,"1");}
    if(!enabled||shown==16||!tex||(tex->format!=D3DFMT_YUY2&&tex->format!=D3DFMT_UYVY)||!data||!count)return;
    memset(&t,0,sizeof t);t.sc=draw_scissor();
    uint32_t dims[10]={rt_active?rt_active->desc.width:0,rt_active?rt_active->desc.height:0,
        rt_active?rt_active->raster_width:vk.tw,rt_active?rt_active->raster_height:vk.th,
        rt_active?rt_active->desc.format:0,tex->format,tex->width,tex->height,tex->pitch,count};
    memcpy(t.dims,dims,sizeof dims);memcpy(t.rs,vk.rs,sizeof t.rs);memcpy(t.tss,vk.tss[0],sizeof t.tss);
    for(i=0;i<count;i++){
        float p[7];memcpy(p,(const uint8_t*)data+(size_t)i*stride,28);
        const float a[4]={p[0],p[1],p[5],p[6]};
        if(!isfinite(a[0])||!isfinite(a[1])||!isfinite(a[2])||!isfinite(a[3]))continue;
        for(j=0;j<4;j++){if(!finite||a[j]<t.bounds[j])t.bounds[j]=a[j];if(!finite||a[j]>t.bounds[j+4])t.bounds[j+4]=a[j];}finite++;
    }
    for(i=0;i<shown;i++)if(!memcmp(&seen[i],&t,sizeof t))return;
    seen[shown++]=t;
    fprintf(stderr,"[MOVIE-VK] tuple=%u hostFrame=%llu target=%08X zeta=%08X fmt=%08X pitch=%u/%u logical=%ux%u physical=%ux%u viewport=0,%u,%u,-%u scissor=%ux%u+%d+%d rawScissor=%ux%u+%u+%u vertices=%u finite=%u bbox=%g,%g..%g,%g uv=%g,%g..%g,%g texfmt=%02X size=%ux%u pitch=%u depth=%u/%u/%u stencil=%u/%u/%u alpha=%u/%u/%u blend=%u/%u/%u mask=%u cull=%u\n",
        shown,(unsigned long long)vk.frame,rt_active?rt_active->desc.color:0,rt_active?rt_active->desc.zeta:0,t.dims[4],rt_active?rt_active->desc.color_pitch:0,rt_active?rt_active->desc.zeta_pitch:0,
        t.dims[0],t.dims[1],t.dims[2],t.dims[3],t.dims[3],t.dims[2],t.dims[3],t.sc.extent.width,t.sc.extent.height,t.sc.offset.x,t.sc.offset.y,
        vk.scissor[2],vk.scissor[3],vk.scissor[0],vk.scissor[1],count,finite,t.bounds[0],t.bounds[1],t.bounds[4],t.bounds[5],t.bounds[2],t.bounds[3],t.bounds[6],t.bounds[7],
        tex->format,tex->width,tex->height,tex->pitch,vk.rs[D3DRS_ZENABLE],vk.rs[D3DRS_ZFUNC],vk.rs[D3DRS_ZWRITEENABLE],vk.rs[D3DRS_STENCILENABLE],vk.rs[D3DRS_STENCILFUNC],vk.rs[D3DRS_STENCILREF],
        vk.rs[D3DRS_ALPHATESTENABLE],vk.rs[D3DRS_ALPHAFUNC],vk.rs[D3DRS_ALPHAREF],vk.rs[D3DRS_ALPHABLENDENABLE],vk.rs[D3DRS_SRCBLEND],vk.rs[D3DRS_DESTBLEND],vk.rs[D3DRS_COLORWRITEENABLE],vk.rs[D3DRS_CULLMODE]);
    fprintf(stderr,"  movie-vk tss0=");for(i=0;i<32;i++)fprintf(stderr,"%s%08X",i?",":"",t.tss[i]);fprintf(stderr,"\n");
}

/* Pre-transformed vertices, 28 bytes each: x, y, z, rhw, colour, u, v. */
static HRESULT record_screen_vertices(VkPrimitiveTopology topo,VkDeviceSize vat,uint32_t count)
{
    vk.dyn_off[0] = ps_constants();
    vk.dyn_off[2] = frame_constants(1.0f, NULL);
    vk.dyn_off[1] = 0;                      /* unread by this vertex shader */

    rt_feedback_resolve();
    if(!vk.frame_open) return D3DERR_INVALIDCALL;
    pass_begin();
    if (!bind_draw(vk.vs_fixed, 0, 0, topo))
        return D3DERR_INVALIDCALL;
    put_vertices(vk.work->vtx.buf, vat);
    if(vsj_backend_enabled()){
        VsjGeometryArguments a={vk.work->vtx.map+vat,(size_t)count*32,32,count,VSJ_GEOMETRY_FIXED_GPU32};
        vsj_backend_event(VSJ_UP_DRAW,VSJ_GEOMETRY,&a,sizeof a,0,__func__);
    }
    put_draw(count, 1);
    sn_targets(3);
    if(sn_accessible()){if(sn_draw_serial==UINT64_MAX)sn_versions.broken=1;else sn_draw_serial++;}
    return D3D_OK;
}

/* Convert the producer stream directly into the mapped Vulkan vertex ring.
 * The only expanded data is the data the GPU will actually consume. */
int pc_vk_draw_screen(PcVkTopology topology,const PcVkScreenVertex *vertices,
                      uint32_t count,float depth_scale)
{
    typedef struct { float x,y,z,rhw;uint32_t color;float u,v,fog; } ScreenGpu;
    _Static_assert(sizeof(ScreenGpu)==32,"fixed Vulkan layout");
    uint64_t n=count;
    VkPrimitiveTopology native=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    if(!pc_vk_ready() || !vertices || !isfinite(depth_scale)) return 0;
    switch(topology) {
    case PC_VK_TRIANGLES: n-=n%3; break;
    case PC_VK_STRIP:
        if(n<3) return 0;
        native=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
        break;
    case PC_VK_FAN: n=n>=3?(n-2)*3:0; break;
    case PC_VK_POINTS: n*=6; break;
    case PC_VK_QUADS: n=n/4*6; break;
    case PC_VK_QUAD_STRIP: n=n>=4?((n-2)/2)*6:0; break;
    case PC_VK_LINES:
        n-=n%2;
        native=VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
        break;
    case PC_VK_LINE_LOOP:
    case PC_VK_LINE_STRIP:
        if(n<2) return 0;
        n+=topology==PC_VK_LINE_LOOP;
        native=VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
        break;
    default: return 0;
    }
    if(!n || n>UINT32_MAX || !draw_reserve(n*sizeof(ScreenGpu)+4,0,
                sizeof(NV2APSConstants)+48+2*vk.ubo_align)) return 0;
    const VkDeviceSize offset=ring_take(&vk.work->vtx,n*sizeof(ScreenGpu),4);
    uint8_t *base=vk.work->vtx.map+offset;
    for(uint32_t i=0;i<(uint32_t)n;++i) {
        uint32_t source=i;
        if(topology==PC_VK_POINTS) source=i/6;
        else if(topology==PC_VK_QUADS) {
            static const unsigned corner[]={0,1,2,0,2,3};
            source=(i/6)*4+corner[i%6];
        } else if(topology==PC_VK_QUAD_STRIP) {
            static const unsigned corner[]={0,1,3,0,3,2};
            source=(i/6)*2+corner[i%6];
        } else if(topology==PC_VK_FAN) source=i%3==0?0:i/3+i%3;
        else if(i==count) source=0; /* close a line loop */
        const PcVkScreenVertex *v=vertices+source;
        float z=v->z*depth_scale;
        /* Restore clip coordinates in the screen vertex shader. The rasterizer
         * clips triangles, lines and points and interpolates colors, fog and
         * texture coordinates with the same W as the programmable path.
         * Points exactly on the eye plane have no finite screen position. */
        float rhw=fabsf(v->w)>1e-20f?1.0f/v->w:-1e20f;
        ScreenGpu gpu={v->x,v->y,z<0?0:z>1?1:z,rhw,v->color,v->u,v->v,v->fog};
        if(topology==PC_VK_POINTS) {
            /* Expand to triangles. The fixed screen shader has no PointSize. */
            static const float dx[]={-1,1,1,-1,1,-1},dy[]={-1,-1,1,-1,1,1};
            float half=vk.points && vk.point_size>0.0f ? vk.point_size*0.5f : 0.5f;
            gpu.x+=half*dx[i%6];
            gpu.y+=half*dy[i%6];
        }
        memcpy(base+(size_t)i*sizeof gpu,&gpu,sizeof gpu);
    }
    movie_trace_fixed(base,sizeof(ScreenGpu),(uint32_t)n);
    if(kept.on) {
        /* Two triangles, or a strip of them. */
        static const unsigned strip[6]={0,1,2,2,1,3};
        const int two=native==VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST && n==6;
        const ScreenGpu *v=(const ScreenGpu *)base;
        float p[6][4];
        for(unsigned i=0;i<6 && (two || (native==VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP && n==4));++i) {
            const ScreenGpu *c=&v[two?i:strip[i]];
            p[i][0]=c->x;p[i][1]=c->y;p[i][2]=c->z;p[i][3]=c->rhw;
            if(i==5) kept.whole=kept_covers(p);
        }
    }
    const int drawn=vsj_backend_enabled()?-1:SUCCEEDED(record_screen_vertices(native,offset,(uint32_t)n));
    kept.whole=0;
    if(drawn>=0) return drawn;
    /* Keep the diagnostic replay stream in its established packed format. */
    uint32_t primitive=D3DPT_TRIANGLELIST,primitives=(uint32_t)n/3;
    if(native==VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP){primitive=D3DPT_TRIANGLESTRIP;primitives=(uint32_t)n-2;}
    if(native==VK_PRIMITIVE_TOPOLOGY_LINE_LIST){primitive=D3DPT_LINELIST;primitives=(uint32_t)n/2;}
    if(native==VK_PRIMITIVE_TOPOLOGY_LINE_STRIP){primitive=D3DPT_LINESTRIP;primitives=(uint32_t)n-1;}
    VsjUpArguments a={primitive,primitives,sizeof(ScreenGpu),base};
    vsj_backend_event(VSJ_UP_DRAW,VSJ_PRE,&a,sizeof a,0,__func__);
    HRESULT result=record_screen_vertices(native,offset,(uint32_t)n);
    vsj_backend_event(VSJ_UP_DRAW,VSJ_POST,&a,sizeof a,result,__func__);
    return SUCCEEDED(result);
}

static HRESULT __stdcall dev_DrawPrimitiveUP_vsj_body(IDirect3DDevice8 *s, D3DPRIMITIVETYPE pt,
                                             UINT prims, const void *data, UINT stride)
{
    VkPrimitiveTopology topo;
    uint32_t count, i;
    VkDeviceSize vat;
    const uint8_t *src = data;

    (void)s;
    /* The bound keeps the vertex count below from wrapping. */
    if (!vk.ready || !data || (stride != 28 && stride != 32) || !prims || prims > (1u << 26))
        return D3DERR_INVALIDCALL;
    switch (pt) {
    case D3DPT_POINTLIST:     topo = VK_PRIMITIVE_TOPOLOGY_POINT_LIST;     count = prims; break;
    case D3DPT_LINELIST:      topo = VK_PRIMITIVE_TOPOLOGY_LINE_LIST;      count = prims * 2; break;
    case D3DPT_LINESTRIP:     topo = VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;     count = prims + 1; break;
    case D3DPT_TRIANGLELIST:  topo = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;  count = prims * 3; break;
    case D3DPT_TRIANGLESTRIP: topo = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP; count = prims + 2; break;
    case D3DPT_TRIANGLEFAN:   topo = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;  count = prims * 3; break;
    default: return D3DERR_INVALIDCALL;
    }

    movie_trace_fixed(data,stride,pt==D3DPT_TRIANGLEFAN?prims+2:count);
    if (!draw_reserve((VkDeviceSize)count * 32 + 4, 0,
                      sizeof(NV2APSConstants) + 48 + 2 * vk.ubo_align))
        return D3DERR_INVALIDCALL;
    vat = ring_take(&vk.work->vtx, (VkDeviceSize)count * 32, 4);
    float fog_data[4];d3d8_combiners_resolve_fog(vk.rs,fog_data,NULL);
    for(i=0;i<count;i++) {
        uint32_t source=i;
        if(pt==D3DPT_TRIANGLEFAN)source=i%3==0?0:i/3+(i%3);
        const uint8_t *v=src+(size_t)source*stride;
        uint8_t *dst=vk.work->vtx.map+vat+(size_t)i*32;
        memcpy(dst,v,28);
        float factor;
        if(stride==32)memcpy(&factor,v+28,4);
        else {float z;memcpy(&z,v+8,4);factor=d3d8_nv_fog_factor(z,(int)fog_data[3],(unsigned)fog_data[2],fog_data[0],fog_data[1]);}
        memcpy(dst+28,&factor,4);
    }
    return record_screen_vertices(topo,vat,count);
}
static HRESULT __stdcall dev_DrawPrimitiveUP(IDirect3DDevice8*s,D3DPRIMITIVETYPE pt,UINT prims,const void*vertices,UINT stride){
 if(!vsj_backend_enabled())return dev_DrawPrimitiveUP_vsj_body(s,pt,prims,vertices,stride);
 VsjUpArguments a={pt,prims,stride,vertices};vsj_backend_event(VSJ_UP_DRAW,VSJ_PRE,&a,sizeof a,0,__func__);
 HRESULT result=dev_DrawPrimitiveUP_vsj_body(s,pt,prims,vertices,stride);
 vsj_backend_event(VSJ_UP_DRAW,VSJ_POST,&a,sizeof a,result,__func__);return result;
}


static HRESULT __stdcall dev_DrawIndexedPrimitiveUP(IDirect3DDevice8 *s, D3DPRIMITIVETYPE pt,
        UINT minv, UINT nv, UINT prims, const void *idx, D3DFORMAT ifmt, const void *data, UINT stride)
{ (void)s; (void)pt; (void)minv; (void)nv; (void)prims; (void)idx; (void)ifmt; (void)data; (void)stride;
  return D3DERR_INVALIDCALL; }

static HRESULT texture_allocate(UINT w,UINT h,UINT levels,D3DFORMAT fmt,VkTex **pp)
{
    VkTex *t;
    uint32_t cb = compressed_bytes(fmt, w, h), longest, most = 1, l;

    if (!pp || !w || !h || w > 4096 || h > 4096)
        return D3DERR_INVALIDCALL;
    /* One level unless a full chain is asked for (the title makes none; texture packs do). */
    for (longest = w > h ? w : h; longest > 1; longest >>= 1)
        most++;
    if (levels == 0 || levels > MAX_TEX_LEVELS)
        levels = levels ? MAX_TEX_LEVELS : 1;
    if (levels > most)
        levels = most;
    t = calloc(1, sizeof *t);
    if (!t)
        return D3DERR_INVALIDCALL;
    t->iface.lpVtbl = &g_tex_vtbl;
    t->ref = 1;
    t->width = w; t->height = h; t->format = fmt; t->levels = levels;
    UINT bpp = d3d8_format_bpp(fmt) / 8;
    t->pitch = cb ? cb / ((h + 3) / 4) : w * (bpp ? bpp : 4);
    t->sys_bytes = cb ? cb : t->pitch * h;
    t->lvl_pitch[0] = t->pitch;
    t->lvl_offset[1] = t->sys_bytes;
    for (l = 1; l < levels; l++) {
        uint32_t lw = w >> l ? w >> l : 1, lh = h >> l ? h >> l : 1;
        uint32_t lcb = compressed_bytes(fmt, lw, lh);
        t->lvl_pitch[l] = lcb ? lcb / ((lh + 3) / 4) : lw * (bpp ? bpp : 4);
        t->lvl_offset[l + 1] = t->lvl_offset[l] + (lcb ? lcb : t->lvl_pitch[l] * lh);
    }
    t->sys = calloc(1, t->lvl_offset[levels]);
    if (!t->sys) {
        free(t);
        return D3DERR_INVALIDCALL;
    }
    *pp = t;
    return D3D_OK;
}

static HRESULT __stdcall dev_CreateTexture(IDirect3DDevice8 *s, UINT w, UINT h, UINT levels,
        DWORD usage, D3DFORMAT fmt, D3DPOOL pool, IDirect3DTexture8 **pp)
{
    VkTex *t=NULL;
    (void)s; (void)usage; (void)pool;
    if(!pp) return D3DERR_INVALIDCALL;
    HRESULT hr=texture_allocate(w,h,levels,fmt,&t);
    *pp=t?&t->iface:NULL;
    return hr;
}

PcVkTexture *pc_vk_texture_create(uint32_t w,uint32_t h,uint32_t format,uint32_t levels)
{
    VkTex *t=NULL;
    if(!pc_vk_ready() || !w || !h || w>4096 || h>4096 || !levels || levels>MAX_TEX_LEVELS ||
       (!compressed_bytes(format,w,h) && d3d8_format_bpp(format)<8) ||
       FAILED(texture_allocate(w,h,levels,format,&t))) return NULL;
    if(t->levels!=levels) {texture_drop(t);return NULL;}
    return t;
}

/* Compare with the bytes we already own, including small edits inside a
 * block or a final mip. No sampled signature, timer or GPU readback.
 * Validate the whole chain before touching any level. */
static int update_texture_layers(VkTex *t,const void *data,uint32_t bytes,
                                 uint32_t stride,unsigned layers,int force)
{
    if(!pc_vk_ready() || !t || !data || t->borrowed || (t->cube?6u:1u)!=layers) return -1;
    const uint32_t total = t->lvl_offset[t->levels];
    if (!total) return -1;
    const unsigned complete = (1u << t->levels) - 1u;
    int changed=0;
    /* The last face need not have trailing padding. Never compare the
     * padding at the end of a face as part of a texture. */
    if(stride<total || (uint64_t)(layers-1)*stride+total!=bytes) return -1;
    for(unsigned layer=0;layer<layers;++layer) {
        const uint8_t *source=(const uint8_t *)data+(size_t)layer*stride;
        const unsigned have = t->cube ? t->face_have[layer] : t->have;
        const int compared = !force && (have & complete) == complete;
        /* The CPU copy and the guest span are tightly packed up to the last
         * mip of this face. Compare all bytes on this draw. A mismatch in a
         * multi-level chain still updates each changed level individually. */
        if (compared && pc_texture_equal(source, cube_pixels(t, layer, 0), total))
            continue;
        for(unsigned level=0;level<t->levels;++level) {
            uint8_t *pixels=cube_pixels(t,layer,level);
            uint32_t n=t->lvl_offset[level + 1] - t->lvl_offset[level];
            if(force || !(have&(1u<<level)) || (compared && t->levels == 1) ||
               !pc_texture_equal(source,pixels,n)) {
                memcpy(pixels,source,n);
                HRESULT hr=t->cube?cube_upload_face(t,layer,level):texture_upload(t,level);
                if(FAILED(hr)) {
                    if(t->cube) t->face_have[layer]&=~(1u<<level);
                    else t->have&=~(1u<<level);
                    return -1;
                }
                changed=1;
            }
            source+=n;
        }
    }
    return changed;
}

int pc_vk_texture_update(PcVkTexture *t,const void *data,uint32_t bytes,int force)
{
    return update_texture_layers(t,data,bytes,bytes,1,force);
}

int pc_vk_cube_update(PcVkTexture *t,const void *data,uint32_t bytes,uint32_t stride)
{
    return update_texture_layers(t,data,bytes,stride,6,0);
}

void pc_vk_set_fog(uint32_t enabled,uint32_t argb)
{
    vk.rs[D3DRS_FOGENABLE]=enabled!=0;
    vk.rs[D3DRS_FOGCOLOR]=argb;
}

void pc_vk_sampler_address(unsigned stage,uint32_t u,uint32_t v)
{
    if(stage>=STAGES) return;
    vk.tss[stage][13]=u;
    vk.tss[stage][14]=v;
}
void pc_vk_sampler_filter(unsigned stage,uint32_t min,uint32_t mag,uint32_t mip)
{
    if(stage>=STAGES) return;
    vk.tss[stage][16]=mag;
    vk.tss[stage][17]=min;
    vk.tss[stage][18]=mip;
}

int pc_vk_texture_bind(unsigned stage,PcVkTexture *t)
{
    if(!pc_vk_ready() || stage>=STAGES || (t && (!t->img || t->borrowed))) return 0;
    vk.tex[stage]=t;
    if(t && !t->cube) {
        vk.tss[stage][1]=vk.tss[stage][4]=4; /* modulate */
        vk.tss[stage][2]=vk.tss[stage][5]=2; /* texture */
        vk.tss[stage][3]=vk.tss[stage][6]=0; /* diffuse */
        pc_vk_sampler_address(stage,3,3);
    }
    return 1;
}

PcVkTexture *pc_vk_cube_create(uint32_t edge,uint32_t format,uint32_t levels)
{
    if(!pc_vk_ready() || !edge || edge>4096 || (edge&(edge-1)) || !levels ||
       levels>MAX_TEX_LEVELS || !(edge>>(levels-1)) || format==0x0b ||
       (!compressed_bytes(format,edge,edge) && !d3d8_format_is_swizzled(format)) ||
       (uint64_t)edge*edge*4>vk.work->stage.size) return NULL;
    VkPhysicalDeviceProperties props;
    VkImageFormatProperties ip;
    vkGetPhysicalDeviceProperties(vk.phys,&props);
    if(edge>props.limits.maxImageDimensionCube ||
       vkGetPhysicalDeviceImageFormatProperties(vk.phys,VK_FORMAT_R8G8B8A8_UNORM,
            VK_IMAGE_TYPE_2D,VK_IMAGE_TILING_OPTIMAL,
            VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,
            VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT,&ip)!=VK_SUCCESS ||
       ip.maxArrayLayers<6 || edge>ip.maxExtent.width || levels>ip.maxMipLevels) return NULL;
    VkTex *t=pc_vk_texture_create(edge,edge,format,levels);
    if(!t) return NULL;
    t->cube=1;
    for (unsigned f = 0; f < 5; f++) {
        t->faces[f] = calloc(1, t->lvl_offset[levels]);
        if (!t->faces[f]) { texture_drop(t); return NULL; }
    }
    t->iface.lpVtbl=(const IDirect3DTexture8Vtbl*)&g_cube_vtbl;
    return t;
}

/* Available through the SDK's appended CreateCubeTexture slot too. */
int32_t d3d8_vk_create_cube_texture(uint32_t edge,uint32_t levels,uint32_t format,IDirect3DCubeTexture8**out)
{
    if(!out) return D3DERR_INVALIDCALL;
    *out=(IDirect3DCubeTexture8*)pc_vk_cube_create(edge,format,levels);
    return *out?D3D_OK:D3DERR_INVALIDCALL;
}
static HRESULT __stdcall dev_CreateCubeTexture(IDirect3DDevice8*s,UINT edge,UINT levels,DWORD usage,D3DFORMAT format,D3DPOOL pool,IDirect3DCubeTexture8**out)
{(void)s;(void)usage;(void)pool;return d3d8_vk_create_cube_texture(edge,levels,format,out);}

static HRESULT __stdcall dev_CreateVertexBuffer(IDirect3DDevice8 *s, UINT len, DWORD usage,
        DWORD fvf, D3DPOOL pool, IDirect3DVertexBuffer8 **pp)
{ (void)s; (void)len; (void)usage; (void)fvf; (void)pool; if (pp) *pp = NULL; return D3DERR_INVALIDCALL; }
static HRESULT __stdcall dev_CreateIndexBuffer(IDirect3DDevice8 *s, UINT len, DWORD usage,
        D3DFORMAT fmt, D3DPOOL pool, IDirect3DIndexBuffer8 **pp)
{ (void)s; (void)len; (void)usage; (void)fmt; (void)pool; if (pp) *pp = NULL; return D3DERR_INVALIDCALL; }
static HRESULT __stdcall dev_CreateRenderTarget(IDirect3DDevice8 *s, UINT w, UINT h,
        D3DFORMAT fmt, D3DMULTISAMPLE_TYPE ms, BOOL lockable, IDirect3DSurface8 **pp)
{ (void)s; (void)w; (void)h; (void)fmt; (void)ms; (void)lockable; if (pp) *pp = NULL; return D3DERR_INVALIDCALL; }
static HRESULT __stdcall dev_CreateDepthStencilSurface(IDirect3DDevice8 *s, UINT w, UINT h,
        D3DFORMAT fmt, D3DMULTISAMPLE_TYPE ms, IDirect3DSurface8 **pp)
{ (void)s; (void)w; (void)h; (void)fmt; (void)ms; if (pp) *pp = NULL; return D3DERR_INVALIDCALL; }
static HRESULT __stdcall dev_SetRenderTarget(IDirect3DDevice8 *s, IDirect3DSurface8 *rt, IDirect3DSurface8 *ds)
{ (void)s; (void)rt; (void)ds; return D3D_OK; }
static HRESULT __stdcall dev_GetRenderTarget(IDirect3DDevice8 *s, IDirect3DSurface8 **pp)
{ (void)s; if (pp) *pp = NULL; return D3DERR_INVALIDCALL; }
static HRESULT __stdcall dev_GetDepthStencilSurface(IDirect3DDevice8 *s, IDirect3DSurface8 **pp)
{ (void)s; if (pp) *pp = NULL; return D3DERR_INVALIDCALL; }
static HRESULT __stdcall dev_SetViewport(IDirect3DDevice8 *s, const D3DVIEWPORT8 *vp)
{ (void)s; (void)vp; return D3D_OK; }
static HRESULT __stdcall dev_GetViewport(IDirect3DDevice8 *s, D3DVIEWPORT8 *vp)
{
    (void)s;
    if (!vp) return D3DERR_INVALIDCALL;
    memset(vp, 0, sizeof *vp);
    vp->Width = vk.lw; vp->Height = vk.lh; vp->MaxZ = 1.0f;
    return D3D_OK;
}
static HRESULT __stdcall dev_SetMaterial(IDirect3DDevice8 *s, const D3DMATERIAL8 *m) { (void)s; (void)m; return D3D_OK; }
static HRESULT __stdcall dev_GetMaterial(IDirect3DDevice8 *s, D3DMATERIAL8 *m) { (void)s; (void)m; return D3D_OK; }
static HRESULT __stdcall dev_SetLight(IDirect3DDevice8 *s, DWORD i, const D3DLIGHT8 *l) { (void)s; (void)i; (void)l; return D3D_OK; }
static HRESULT __stdcall dev_GetLight(IDirect3DDevice8 *s, DWORD i, D3DLIGHT8 *l) { (void)s; (void)i; (void)l; return D3D_OK; }
static HRESULT __stdcall dev_LightEnable(IDirect3DDevice8 *s, DWORD i, BOOL en) { (void)s; (void)i; (void)en; return D3D_OK; }
static HRESULT __stdcall dev_SetVertexShader(IDirect3DDevice8 *s, DWORD h) { (void)s; (void)h; return D3D_OK; }
static HRESULT __stdcall dev_GetVertexShader(IDirect3DDevice8 *s, DWORD *p) { (void)s; if (p) *p = 0; return D3D_OK; }
static HRESULT __stdcall dev_SetVertexShaderConstant(IDirect3DDevice8 *s, INT reg, const void *d, DWORD n)
{ (void)s; (void)reg; (void)d; (void)n; return D3D_OK; }
static HRESULT __stdcall dev_SetPixelShader(IDirect3DDevice8 *s, DWORD h) { (void)s; (void)h; return D3D_OK; }
static HRESULT __stdcall dev_GetPixelShader(IDirect3DDevice8 *s, DWORD *p) { (void)s; if (p) *p = 0; return D3D_OK; }
static HRESULT __stdcall dev_SetPixelShaderConstant(IDirect3DDevice8 *s, INT reg, const void *d, DWORD n)
{ (void)s; (void)reg; (void)d; (void)n; return D3D_OK; }
static void __stdcall dev_SetGammaRamp(IDirect3DDevice8 *s, DWORD f, const D3DGAMMARAMP *r) { (void)s; (void)f; (void)r; }
static void __stdcall dev_GetGammaRamp(IDirect3DDevice8 *s, D3DGAMMARAMP *r) { (void)s; (void)r; }
static HRESULT __stdcall dev_SetPalette(IDirect3DDevice8 *s, DWORD n, const void *e) { (void)s; (void)n; (void)e; return D3D_OK; }
static HRESULT __stdcall dev_BeginPush(IDirect3DDevice8 *s, DWORD c, DWORD **pp) { (void)s; (void)c; (void)pp; return D3DERR_INVALIDCALL; }
static HRESULT __stdcall dev_EndPush(IDirect3DDevice8 *s, DWORD *p) { (void)s; (void)p; return D3DERR_INVALIDCALL; }
static HRESULT __stdcall dev_Swap(IDirect3DDevice8 *s, DWORD flags)
{ (void)flags; return dev_Present(s, NULL, NULL, NULL, NULL); }

static const IDirect3DDevice8Vtbl g_device_vtbl = {
    dev_QueryInterface, dev_AddRef, dev_Release,
    dev_GetDirect3D, dev_GetDeviceCaps, dev_GetDisplayMode, dev_GetCreationParameters,
    dev_Reset, dev_Present, dev_GetBackBuffer,
    dev_BeginScene, dev_EndScene, dev_Clear,
    dev_SetTransform, dev_GetTransform,
    dev_SetRenderState, dev_GetRenderState,
    dev_SetTextureStageState, dev_GetTextureStageState,
    dev_SetTexture, dev_GetTexture,
    dev_SetStreamSource, dev_GetStreamSource,
    dev_SetIndices, dev_GetIndices,
    dev_DrawPrimitive, dev_DrawIndexedPrimitive,
    dev_DrawPrimitiveUP, dev_DrawIndexedPrimitiveUP,
    dev_CreateTexture, dev_CreateVertexBuffer, dev_CreateIndexBuffer,
    dev_CreateRenderTarget, dev_CreateDepthStencilSurface,
    dev_SetRenderTarget, dev_GetRenderTarget, dev_GetDepthStencilSurface,
    dev_SetViewport, dev_GetViewport,
    dev_SetMaterial, dev_GetMaterial,
    dev_SetLight, dev_GetLight, dev_LightEnable,
    dev_SetVertexShader, dev_GetVertexShader, dev_SetVertexShaderConstant,
    dev_SetPixelShader, dev_GetPixelShader, dev_SetPixelShaderConstant,
    dev_SetGammaRamp, dev_GetGammaRamp,
    dev_SetPalette,
    dev_BeginPush, dev_EndPush,
    dev_Swap,
    NULL, /* appended CreateImageSurface */
    dev_CreateCubeTexture,
    NULL, /* appended CreateVolumeTexture */
};

/* ── Bring-up ──────────────────────────────────────────────────────────── */

static int has_ext(const VkExtensionProperties *e, uint32_t n, const char *name)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        if (!strcmp(e[i].extensionName, name))
            return 1;
    return 0;
}

static uint32_t wsi_extent(int pixels, uint32_t minimum, uint32_t maximum)
{
    if (pixels <= 0) return 0;
    uint32_t n = (uint32_t)pixels;
    return n < minimum ? minimum : n > maximum ? maximum : n;
}

static int wsi_new_surface(void)
{
    VkSurfaceKHR replacement = VK_NULL_HANDLE;
    if (!s_host.create_surface(vk.inst, &replacement, s_host.user) || !replacement) {
        wsi_error("host surface", VK_ERROR_INITIALIZATION_FAILED);
        return 0;
    }
    if (vk.dev) {
        VkBool32 supported = VK_FALSE;
        VkResult r = vkGetPhysicalDeviceSurfaceSupportKHR(vk.phys, vk.qfam, replacement, &supported);
        if (r != VK_SUCCESS || !supported) {
            vkDestroySurfaceKHR(vk.inst, replacement, NULL);
            wsi_error("presentation support", r == VK_SUCCESS ? VK_ERROR_INITIALIZATION_FAILED : r);
            return 0;
        }
    }
    vk.surface = replacement;
    vk.surface_lost = 0;
    return 1;
}

/* The submit fence covers graphics, not consumption by presentation.
 * Reuse the binary signal only after acquiring and waiting on that same
 * image. Retire all signals at the chain's existing idle boundary. */
static void swap_signals_release(void)
{
    for(unsigned i=0;i<SWAP_IMAGES;i++) {
        if(vk.swap_ready[i]) vkDestroySemaphore(vk.dev,vk.swap_ready[i],NULL);
        vk.swap_ready[i]=VK_NULL_HANDLE;
    }
}

static void swap_signals_make(void)
{
    const char *host_wait=getenv("RECOMP_PRESENT_HOST_WAIT");
    if(host_wait && !strcmp(host_wait,"1")) return;
    VkSemaphoreCreateInfo ci={VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    for(uint32_t i=0;i<vk.swap_n;i++) {
        VkSemaphore sem=VK_NULL_HANDLE;
        VkResult result=vkCreateSemaphore(vk.dev,&ci,NULL,&sem);
        if(result!=VK_SUCCESS) {
            swap_signals_release();
            if(result==VK_ERROR_DEVICE_LOST) device_ok(result,"create window signal");
            else LOG("[WSI] cannot allocate image signal (%d), using host waits for this chain",(int)result);
            return;
        }
        vk.swap_ready[i]=sem;
    }
}

/* The picture reaches the window by a blit, whatever its format. */
static int wsi_format_blits(VkFormat format)
{
    VkFormatProperties props;
    vkGetPhysicalDeviceFormatProperties(vk.phys, format, &props);
    return (props.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT) != 0;
}

static void swapchain_make(void)
{
    pc_vk_display_changed();
    VkSurfaceCapabilitiesKHR caps;
    VkSwapchainCreateInfoKHR ci = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    VkSurfaceFormatKHR fmts[64];
    VkPresentModeKHR modes[16];
    uint32_t nf = 64, nm = 16, i;
    VkSwapchainKHR old = vk.swap;

    if (!vk.window_requested || scene_wsi_defer())
        return;
    VkExtent2D drawable = wsi_drawable();
    if (!drawable.width || !drawable.height)
        return;
    if (old) {
        frame_drain_for(DRAIN_RESIZE);
        if (vk.device_failed) return;
        VkResult waited = vkDeviceWaitIdle(vk.dev);
        if (!scene_wsi_wait_ok(waited) || waited != VK_SUCCESS) {
            wsi_error("wait for previous window", waited);
            return;
        }
        overlay_release();
    }
    if (vk.surface_lost && vk.surface) {
        later_forget();
        swap_signals_release();
        if (old) vkDestroySwapchainKHR(vk.dev, old, NULL);
        old = vk.swap = VK_NULL_HANDLE;
        vk.swap_n = 0;
        vkDestroySurfaceKHR(vk.inst, vk.surface, NULL);
        vk.surface = VK_NULL_HANDLE;
        scene_wsi_changed();
    }
    if (!vk.surface && !wsi_new_surface())
        return;
    VkResult r = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(vk.phys, vk.surface, &caps);
    if (r != VK_SUCCESS) {
        wsi_error("surface capabilities", r);
        return;
    }
    if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)
            || !caps.supportedCompositeAlpha) {
        wsi_error("window blit support", VK_ERROR_FORMAT_NOT_SUPPORTED);
        return;
    }
    r = vkGetPhysicalDeviceSurfaceFormatsKHR(vk.phys, vk.surface, &nf, fmts);
    if ((r != VK_SUCCESS && r != VK_INCOMPLETE) || !nf) {
        wsi_error("surface formats", r == VK_SUCCESS ? VK_ERROR_FORMAT_NOT_SUPPORTED : r);
        return;
    }
    r = vkGetPhysicalDeviceSurfacePresentModesKHR(vk.phys, vk.surface, &nm, modes);
    if (r != VK_SUCCESS && r != VK_INCOMPLETE) {
        wsi_error("present modes", r);
        return;
    }

    ci.surface = vk.surface;
    for (i = 0; i < nf; i++) {
        const VkFormat format = fmts[i].format == VK_FORMAT_UNDEFINED ? VK_FORMAT_B8G8R8A8_UNORM : fmts[i].format;
        /* A UNORM format: the picture is already display-referred. Otherwise
         * the first one that can receive the blit. */
        const int display = format == VK_FORMAT_B8G8R8A8_UNORM || format == VK_FORMAT_R8G8B8A8_UNORM;
        if ((!display && ci.imageFormat != VK_FORMAT_UNDEFINED) || !wsi_format_blits(format)) continue;
        ci.imageFormat = format;
        ci.imageColorSpace = fmts[i].colorSpace;
        if (display) break;
    }
    if (ci.imageFormat == VK_FORMAT_UNDEFINED) {
        wsi_error("window format blit support", VK_ERROR_FORMAT_NOT_SUPPORTED);
        return;
    }
    ci.imageExtent = caps.currentExtent;
    if (caps.currentExtent.width == 0xFFFFFFFFu) {
        ci.imageExtent.width = wsi_extent((int)drawable.width, caps.minImageExtent.width, caps.maxImageExtent.width);
        ci.imageExtent.height = wsi_extent((int)drawable.height, caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    if (!ci.imageExtent.width || !ci.imageExtent.height)
        return;                             /* minimised: nothing to show */
    ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT |
        (caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
    if (getenv("RECOMP_WINDOW_SHOT") && (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT))
        ci.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.preTransform = caps.currentTransform;
    /* Prefer opaque, the lowest bit, then the first supported alternative. */
    ci.compositeAlpha = (VkCompositeAlphaFlagBitsKHR)(caps.supportedCompositeAlpha &
                                                     (0u - caps.supportedCompositeAlpha));
    /* The title's own timer paces frames, so the display should not as well
     * unless asked: waiting on both halves the frame rate when they beat.
     * Asked, it still only does on a display refreshing at a multiple of 60
     * -- the Direct3D 11 backend's rule (d3d8_present_interval_for). The
     * Steam Deck OLED's panel runs at 90 Hz and FIFO there held the title to
     * about 40 frames a second. An unknown rate (0) does not sync either, as
     * on Windows: SDL's X11 driver under Xwayland reports none. */
    ci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    {
        unsigned hz = (s_have_host && s_host.refresh_hz) ? s_host.refresh_hz(s_host.user) : 0;
        unsigned k = (hz + 30) / 60, nearest = k * 60;
        unsigned off = hz > nearest ? hz - nearest : nearest - hz;
        int sync = s_vsync && k >= 1 && k <= 4 && off <= 1;
        static unsigned told;
        if (s_vsync && !sync && told++ < 4)
            LOG("display refreshes at %u Hz, not a multiple of 60: vsync not used", hz);
        if (!sync && !vk.prefer_fifo) {
            /* Prefer a replaceable pending frame over tearing, regardless
             * of enumeration order. Immediate remains the low-latency fallback. */
            for (i = 0; i < nm; i++) {
                if (modes[i] == VK_PRESENT_MODE_MAILBOX_KHR) {
                    ci.presentMode = modes[i];
                    break;
                }
                if (modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR)
                    ci.presentMode = modes[i];
            }
        }
    }
    ci.minImageCount = ci.presentMode == VK_PRESENT_MODE_MAILBOX_KHR ? 3u : 2u;
    /* A replay fills two at a time while one waits and one is on the screen. */
    if (between_pairs && ci.presentMode != VK_PRESENT_MODE_FIFO_KHR) ci.minImageCount = 4;
    if (ci.minImageCount < caps.minImageCount) ci.minImageCount = caps.minImageCount;
    if (caps.maxImageCount && ci.minImageCount > caps.maxImageCount)
        ci.minImageCount = caps.maxImageCount;
    ci.clipped = VK_TRUE;
    ci.oldSwapchain = old;
    /* Supplying oldSwapchain retires it even on failure. Never reuse it on
     * the next attempt. A driver rejecting a low-latency mode can use FIFO. */
    overlay_format(ci.imageFormat);
    ci.flags = scanout_flags();
    r = vkCreateSwapchainKHR(vk.dev, &ci, NULL, &vk.swap);
    if (r != VK_SUCCESS && ci.flags && r != VK_ERROR_DEVICE_LOST && r != VK_ERROR_SURFACE_LOST_KHR) {
        /* Perhaps only the display times are at fault. Once more without them. */
        scanout_refuse("window images cannot be made with them", (int)r);
        ci.flags = 0;
        ci.oldSwapchain = VK_NULL_HANDLE;
        r = vkCreateSwapchainKHR(vk.dev, &ci, NULL, &vk.swap);
    }
    later_forget();                     /* its images went with the chain */
    swap_signals_release();
    vk.swap_n = 0;
    if (r != VK_SUCCESS) {
        vk.swap = VK_NULL_HANDLE;
        wsi_error("create swap chain", r);
        if (r == VK_ERROR_INITIALIZATION_FAILED && ci.presentMode != VK_PRESENT_MODE_FIFO_KHR)
            vk.prefer_fifo = 1;
    } else {
        /* The driver may make more images than were asked for, and acquire
         * can return any of them: take all or present nothing. */
        uint32_t made = 0;
        r = vkGetSwapchainImagesKHR(vk.dev, vk.swap, &made, NULL);
        if (r == VK_SUCCESS && made && made <= SWAP_IMAGES) {
            vk.swap_n = made;
            r = vkGetSwapchainImagesKHR(vk.dev, vk.swap, &vk.swap_n, vk.swap_img);
        }
        if (r != VK_SUCCESS || !vk.swap_n || vk.swap_n != made) {
            if (ci.flags) scanout_refuse("no window images with them", (int)r);
            wsi_error("swap chain images", r == VK_SUCCESS ? VK_INCOMPLETE : r);
            vkDestroySwapchainKHR(vk.dev, vk.swap, NULL);
            vk.swap = VK_NULL_HANDLE;
            vk.swap_n = 0;
        } else {
            vk.present_mode = ci.presentMode;
            vk.swap_ext = ci.imageExtent;
            vk.swap_drawable = drawable;
            vk.refreshed_suboptimal = 0;
            vk.swap_fmt = ci.imageFormat;
            vk.swap_usage = ci.imageUsage;
            vk.must_replace_swap = 0;
            swap_signals_make();
            LOG("swap chain %ux%u, %u images, present mode %d", ci.imageExtent.width,
                ci.imageExtent.height, vk.swap_n, (int)ci.presentMode);
            scanout_begin(ci.flags);
        }
    }
    if (old)
        vkDestroySwapchainKHR(vk.dev, old, NULL);
    scene_wsi_changed();
}

static int device_make(void)
{
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
    VkExtensionProperties iext[256];
    PcGpu selected;
    VkPhysicalDeviceProperties props;
    VkPhysicalDeviceFeatures available, enabled={0};
    const char *inst_ext[32], *dev_ext[8], *layers[1];
    uint32_t n_iext = 256, n_inst = 0, n_dev = 0, i;
    float prio = 1.0f;
    int want_surface = s_have_host && s_host.create_surface && !getenv("RECOMP_HEADLESS");

    vkEnumerateInstanceExtensionProperties(NULL, &n_iext, iext);
    if (want_surface)
        for (i = 0; i < s_host.instance_extension_count && n_inst < 28; i++)
            inst_ext[n_inst++] = s_host.instance_extensions[i];
    /* MoltenVK is a "portability" driver, which the loader hides unless asked. */
    if (has_ext(iext, n_iext, "VK_KHR_portability_enumeration")) {
        inst_ext[n_inst++] = "VK_KHR_portability_enumeration";
        ici.flags |= 0x00000001;            /* ENUMERATE_PORTABILITY */
    }
    if (has_ext(iext, n_iext, "VK_KHR_get_physical_device_properties2"))
        inst_ext[n_inst++] = "VK_KHR_get_physical_device_properties2";
    /* Only for the display times, so it comes last and can be left out again. */
    int scanout_instance = want_surface && scanout_wanted() && n_iext <= 256
        && has_ext(iext, n_iext, "VK_KHR_get_surface_capabilities2");
    if (scanout_instance) inst_ext[n_inst++] = "VK_KHR_get_surface_capabilities2";
    app.pApplicationName = g_window_title;
    app.apiVersion = match_vk.enabled ? VK_API_VERSION_1_3 : VK_API_VERSION_1_1;
    ici.pApplicationInfo = &app;
    ici.enabledExtensionCount = n_inst;
    ici.ppEnabledExtensionNames = inst_ext;
    if (getenv("RECOMP_VK_VALIDATE")) {
        layers[0] = "VK_LAYER_KHRONOS_validation";
        ici.enabledLayerCount = 1;
        ici.ppEnabledLayerNames = layers;
    }
    VkResult instance = vkCreateInstance(&ici, NULL, &vk.inst);
    if (instance != VK_SUCCESS && scanout_instance) {
        scanout_instance = 0;
        ici.enabledExtensionCount = --n_inst;
        instance = vkCreateInstance(&ici, NULL, &vk.inst);
    }
    if (instance != VK_SUCCESS) {
        ici.enabledLayerCount = 0;
        if (vkCreateInstance(&ici, NULL, &vk.inst) != VK_SUCCESS) {
            LOG("no Vulkan instance (is a Vulkan driver installed?)");
            return 0;
        }
    }
    vk.window_requested = want_surface;
    if (want_surface)
        wsi_new_surface();
    if (!pc_gpu_choose(vk.inst, vk.surface, want_surface, &selected)) return 0;
    vk.phys = selected.device;
    vk.qfam = selected.family;
    props = selected.properties;
    VkPhysicalDeviceDynamicRenderingFeatures rendering = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES };
    if (match_vk.enabled) {
        VkPhysicalDeviceFeatures2 features = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &rendering };
        vkGetPhysicalDeviceFeatures2(vk.phys, &features);
        if (props.apiVersion < VK_API_VERSION_1_3 || !rendering.dynamicRendering) {
            LOG("[MATCH-VK] %s lacks Vulkan 1.3 dynamic rendering. Start without MAXSPIN_VK_MATCH.", props.deviceName);
            return 0;
        }
    }
    if(!raster_limits_from_properties(&props.limits,&vk.max_raster_width,&vk.max_raster_height)) {
        LOG("device has no compatible full-attachment viewport extent");return 0;
    }
    vkGetPhysicalDeviceFeatures(vk.phys,&available);
    const char *af=getenv("RECOMP_MAX_ANISOTROPY");
    vk.max_anisotropy=1.0f;
    if(af && !strcmp(af,"1") && available.samplerAnisotropy
       && isfinite(props.limits.maxSamplerAnisotropy) && props.limits.maxSamplerAnisotropy>1.0f) {
        enabled.samplerAnisotropy=VK_TRUE;
        vk.max_anisotropy=props.limits.maxSamplerAnisotropy;
    }
    dci.pEnabledFeatures=&enabled;
    vkGetPhysicalDeviceMemoryProperties(vk.phys, &vk.memprops);
    vk.ubo_align = props.limits.minUniformBufferOffsetAlignment;
    if (vk.ubo_align < 16)
        vk.ubo_align = 16;
    /* RECOMP_GPU_TIMING=0 records no timestamps. */
    const char *timing = getenv("RECOMP_GPU_TIMING");
    if ((!timing || strcmp(timing, "0")) && isfinite(props.limits.timestampPeriod)
            && props.limits.timestampPeriod > 0) {
        uint32_t count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(vk.phys, &count, NULL);
        VkQueueFamilyProperties *families = count ? calloc(count, sizeof *families) : NULL;
        if (families) {
            vkGetPhysicalDeviceQueueFamilyProperties(vk.phys, &count, families);
            /* 36 to 64 bits, or no timestamps at all. */
            const uint32_t bits = vk.qfam < count ? families[vk.qfam].timestampValidBits : 0;
            vk.stamp_mask = bits == 64 ? UINT64_MAX : bits >= 36 && bits < 64 ? (UINT64_C(1) << bits) - 1u : 0;
            vk.stamp_ns = props.limits.timestampPeriod;
            free(families);
        }
    }

    if (want_surface)
        dev_ext[n_dev++] = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    if (selected.portability)
        dev_ext[n_dev++] = "VK_KHR_portability_subset";
    qci.queueFamilyIndex = vk.qfam;
    qci.queueCount = 1;
    qci.pQueuePriorities = &prio;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = n_dev;
    dci.ppEnabledExtensionNames = dev_ext;
    /* Times from the display are never worth a session without a device. */
    const unsigned scanout_ext = want_surface ? scanout_extensions(scanout_instance, dev_ext + n_dev, 8 - n_dev) : 0;
#ifdef SCANOUT_API
    if (scanout_ext) dci.pNext = &scanout_features.timing;
#endif
    if (match_vk.enabled) {
        rendering.pNext = (void *)dci.pNext;
        dci.pNext = &rendering;
    }
    dci.enabledExtensionCount = n_dev + scanout_ext;
    VkResult made = vkCreateDevice(vk.phys, &dci, NULL, &vk.dev);
    if (made == VK_SUCCESS && scanout_ext) scanout_device();
    if (made != VK_SUCCESS && scanout_ext) {
        rendering.pNext = NULL;
        dci.pNext = match_vk.enabled ? &rendering : NULL;
        dci.enabledExtensionCount = n_dev;
        made = vkCreateDevice(vk.phys, &dci, NULL, &vk.dev);
    }
    if (made != VK_SUCCESS) {
        LOG("no Vulkan logical device");
        return 0;
    }
    if (match_vk.enabled && !match_connect()) return 0;
    vkGetDeviceQueue(vk.dev, vk.qfam, 0, &vk.queue);
    if(af && !strcmp(af,"1"))LOG("max anisotropy %.1fx for eligible 2D RGB mip chains",vk.max_anisotropy);
    snprintf(vk.gpu_name, sizeof vk.gpu_name, "%s", props.deviceName);
    LOG("%s, Vulkan %u.%u.%u%s", props.deviceName, VK_VERSION_MAJOR(props.apiVersion),
        VK_VERSION_MINOR(props.apiVersion), VK_VERSION_PATCH(props.apiVersion),
        vk.surface ? "" : " (no window: off screen)");
    return 1;
}

/* Query the exact driver footprint (including tiling and alignment) of the
 * same images the target pool creates. Nothing is bound, recorded or cached. */
static int attachment_bytes(uint32_t width,uint32_t height,VkFormat format,
                            VkImageUsageFlags usage,uint64_t *bytes)
{
    VkImageFormatProperties props;
    if (vk.device_failed || !width || !height || width > vk.max_raster_width ||
        height > vk.max_raster_height ||
        vkGetPhysicalDeviceImageFormatProperties(vk.phys,format,VK_IMAGE_TYPE_2D,
            VK_IMAGE_TILING_OPTIMAL,usage,0,&props) != VK_SUCCESS ||
        width > props.maxExtent.width || height > props.maxExtent.height ||
        !(props.sampleCounts & VK_SAMPLE_COUNT_1_BIT)) return 0;
    VkImageCreateInfo desc = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    desc.imageType = VK_IMAGE_TYPE_2D;
    desc.format = format;
    desc.extent = (VkExtent3D){width,height,1};
    desc.mipLevels = desc.arrayLayers = 1;
    desc.samples = VK_SAMPLE_COUNT_1_BIT;
    desc.tiling = VK_IMAGE_TILING_OPTIMAL;
    desc.usage = usage;
    VkImage image;
    VkResult result = vkCreateImage(vk.dev,&desc,NULL,&image);
    if (result == VK_ERROR_DEVICE_LOST) return device_ok(result,"measure render target");
    if (result != VK_SUCCESS) return 0;
    VkMemoryRequirements requirements;
    vkGetImageMemoryRequirements(vk.dev,image,&requirements);
    vkDestroyImage(vk.dev,image,NULL);
    *bytes = requirements.size;
    return *bytes && *bytes <= props.maxResourceSize;
}

static int measure_targets(uint32_t width,uint32_t height,uint64_t *color,uint64_t *depth)
{
    return attachment_bytes(width,height,VK_FORMAT_R8G8B8A8_UNORM,RT_COLOR_USAGE,color)
        && attachment_bytes(width,height,vk.depth_fmt,RT_DEPTH_USAGE,depth);
}

/* below: admit fewer lines than this, zero for the whole adapter limit. */
static int choose_device_raster(uint32_t below)
{
    static uint32_t request[2];     /* what the host asked for, before any fit */
    VkFormatProperties fp;
    vk.depth_fmt = VK_FORMAT_D24_UNORM_S8_UINT;
    vkGetPhysicalDeviceFormatProperties(vk.phys, vk.depth_fmt, &fp);
    if (!(fp.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT))
        vk.depth_fmt = VK_FORMAT_D32_SFLOAT_S8_UINT;
    if (!s_pc_raster.width || !s_fit_raster) return 1;
    const uint64_t budget = rt_available();
    const PcVkRasterCaps caps = {vk.max_raster_width,
                                 below && below <= vk.max_raster_height ? below - 1u : vk.max_raster_height,
                                 budget,measure_targets,
                                 rt_budget_extended > rt_gpu_bytes ? rt_budget_extended - rt_gpu_bytes : 0};
    if (!below) {
        request[0] = s_pc_raster.width;
        request[1] = s_pc_raster.height;
    } else {
        s_pc_raster.width = request[0];
        s_pc_raster.height = request[1];
    }
    return s_fit_raster(&caps,&s_pc_raster.width,&s_pc_raster.height)
        && !vk.device_failed && s_pc_raster.width && s_pc_raster.height;
}

/* Everything that has the size of the canvas and stays for the session: its
 * two images, their framebuffer and the mapped buffer that reads it back. */
static int canvas_parts_make(void)
{
    if (!image_make(vk.tw, vk.th, VK_FORMAT_R8G8B8A8_UNORM,
                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT
                    | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                    VK_IMAGE_ASPECT_COLOR_BIT, &vk.color, &vk.color_mem, &vk.color_view)
        || !image_make(vk.tw, vk.th, vk.depth_fmt, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                       VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT,
                       &vk.depth, &vk.depth_mem, &vk.depth_view))
        return 0;
    const VkImageView views[] = { vk.color_view, vk.depth_view };
    const VkFramebufferCreateInfo fbci = {
        .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
        .renderPass = vk.pass, .attachmentCount = 2, .pAttachments = views,
        .width = vk.tw, .height = vk.th, .layers = 1 };
    if (vkCreateFramebuffer(vk.dev, &fbci, NULL, &vk.fb) != VK_SUCCESS) {
        vk.fb = VK_NULL_HANDLE;
        return 0;
    }
    return ring_make_ex(&vk.readback, (VkDeviceSize)vk.tw * vk.th * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, 1);
}

/* Before any command: nothing is in use. */
static void canvas_parts_drop(void)
{
    between_drop();
    vk.canvas_read_submission = vk.display_read_submission = vk.canvas_present_submission = 0;
    ring_destroy(&vk.readback);
    if (vk.fb) vkDestroyFramebuffer(vk.dev, vk.fb, NULL);
    rt_image_destroy(vk.depth, vk.depth_mem, vk.depth_view);
    rt_image_destroy(vk.color, vk.color_mem, vk.color_view);
    vk.fb = VK_NULL_HANDLE;
    vk.color = vk.depth = VK_NULL_HANDLE;
    vk.color_mem = vk.depth_mem = VK_NULL_HANDLE;
    vk.color_view = vk.depth_view = VK_NULL_HANDLE;
}

/* Make once, together, and give back what a frame above 2160 lines keeps at
 * the same time: six color and two depth targets and the double-width menu
 * pair. They are the images the target pool will ask for, by the same path and
 * so in the same memory types, while the canvas, the rings and the read-back
 * buffer are resident. A driver that refuses this now would refuse a target in
 * the middle of a frame. Own work: djultra64. */
static int extended_targets_fit(uint64_t *normal, uint64_t *wide)
{
    enum { COLORS = 6, NORMAL = COLORS + 2, COUNT = NORMAL + 2 };
    struct { VkImage image; VkDeviceMemory memory; VkImageView view; } made[COUNT];
    uint64_t color, depth, room = rt_budget_extended;
    unsigned n = 0;
    *normal = *wide = 0;
    /* These also check the extents against every limit of the device. */
    if (vk.tw > vk.max_raster_width / 2u || !measure_targets(vk.tw, vk.th, &color, &depth)
        || !measure_targets(vk.tw * 2u, vk.th, &color, &depth)) return 0;
    for (; n < COUNT; ++n) {
        const int is_color = n < COLORS || n == NORMAL;
        VkDeviceSize charge = 0;
        if (!image_make_layers_budget(n < NORMAL ? vk.tw : vk.tw * 2u, vk.th, 1, 1, 0,
                is_color ? VK_FORMAT_R8G8B8A8_UNORM : vk.depth_fmt,
                is_color ? RT_COLOR_USAGE : RT_DEPTH_USAGE,
                is_color ? VK_IMAGE_ASPECT_COLOR_BIT : VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT,
                &made[n].image, &made[n].memory, &made[n].view, room, &charge)) break;
        room -= charge;
        *(n < NORMAL ? normal : wide) += charge;
    }
    const int complete = n == COUNT;
    while (n--) rt_image_destroy(made[n].image, made[n].memory, made[n].view);
    return complete;
}

/* Settle the canvas before any guest work, after everything whose size does
 * not depend on it. A raster above 2160 lines that the adapter cannot hold
 * goes back whole, and the title policy chooses again with a lower limit from
 * what the player asked for. Every other failure ends device creation. */
static int canvas_make(void)
{
    for (;;) {
        const uint32_t lines = vk.th;
        const int extended = lines > RT_ORDINARY_LINES && s_pc_raster.width && s_fit_raster;
        uint64_t normal = 0, wide = 0;
        if (canvas_parts_make() && (!extended || extended_targets_fit(&normal, &wide))) {
            if (!extended) return 1;
            rt_budget = rt_budget_extended;
            LOG("[CANVAS] %ux%u admitted: %llu MiB for its targets, budget %llu MiB, normal %llu MiB, "
                "wide %llu MiB, readback %llu MiB", vk.tw, vk.th,
                (unsigned long long)((normal + wide) >> 20), (unsigned long long)(rt_budget >> 20),
                (unsigned long long)(normal >> 20), (unsigned long long)(wide >> 20),
                (unsigned long long)(vk.readback.size >> 20));
            return 1;
        }
        canvas_parts_drop();
        if (!extended || vk.device_failed) return 0;
        LOG("[CANVAS] %ux%u cannot be allocated, trying fewer lines", vk.tw, vk.th);
        if (!choose_device_raster(lines) || !raster_size(vk.lw, vk.lh, 1, 0, &vk.tw, &vk.th)
            || vk.th >= lines) return 0;
    }
}

static int resources_make(void)
{
    VkCommandPoolCreateInfo pci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkAttachmentDescription att[2];
    VkAttachmentReference cref = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkAttachmentReference dref = { 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sub;
    VkRenderPassCreateInfo rpci = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    VkDescriptorSetLayoutBinding b[3 + 2 * STAGES];
    VkDescriptorSetLayoutCreateInfo dlci = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkPipelineLayoutCreateInfo plci = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkDescriptorPoolSize ps[3];
    VkDescriptorPoolCreateInfo dpci = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    VkCommandBuffer cbs[2];
    VkImageAspectFlags daspect = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    int i;

    if (!image_make(1, 1, VK_FORMAT_R8G8B8A8_UNORM,
                    VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                    VK_IMAGE_ASPECT_COLOR_BIT, &vk.dummy, &vk.dummy_mem, &vk.dummy_view))
        return 0;
    if(!image_make_layers(1,1,1,6,1,VK_FORMAT_R8G8B8A8_UNORM,
          VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,VK_IMAGE_ASPECT_COLOR_BIT,
          &vk.dummy_cube,&vk.dummy_cube_mem,&vk.dummy_cube_view))return 0;

    memset(att, 0, sizeof att);
    att[0].format = VK_FORMAT_R8G8B8A8_UNORM;
    att[1].format = vk.depth_fmt;
    for (i = 0; i < 2; i++) {
        att[i].samples = VK_SAMPLE_COUNT_1_BIT;
        att[i].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        att[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        att[i].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        att[i].stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE;
    }
    att[0].initialLayout = att[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    att[1].initialLayout = att[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    memset(&sub, 0, sizeof sub);
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments = &cref;
    sub.pDepthStencilAttachment = &dref;
    rpci.attachmentCount = 2;
    rpci.pAttachments = att;
    rpci.subpassCount = 1;
    rpci.pSubpasses = &sub;
    if (vkCreateRenderPass(vk.dev, &rpci, NULL, &vk.pass) != VK_SUCCESS)
        return 0;

    /* Bindings as the HLSL registers map: b0-b2 at 0-2, t0-t3 at 8-11,
     * s0-s3 at 16-19 (the bases given to shaderc below). */
    memset(b, 0, sizeof b);
    for (i = 0; i < 3; i++) {
        b[i].binding = (uint32_t)i;
        b[i].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        b[i].descriptorCount = 1;
        b[i].stageFlags = i == 0 ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
    }
    for (i = 0; i < STAGES; i++) {
        b[3 + i].binding = 8 + (uint32_t)i;
        b[3 + i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        b[3 + i].descriptorCount = 1;
        b[3 + i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        b[3 + STAGES + i].binding = 16 + (uint32_t)i;
        b[3 + STAGES + i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        b[3 + STAGES + i].descriptorCount = 1;
        b[3 + STAGES + i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    dlci.bindingCount = 3 + 2 * STAGES;
    dlci.pBindings = b;
    if (vkCreateDescriptorSetLayout(vk.dev, &dlci, NULL, &vk.dsl) != VK_SUCCESS)
        return 0;
    plci.setLayoutCount = 1;
    plci.pSetLayouts = &vk.dsl;
    if (vkCreatePipelineLayout(vk.dev, &plci, NULL, &vk.pl) != VK_SUCCESS)
        return 0;
    ps[0].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC; ps[0].descriptorCount = 3 * DPOOL_SETS;
    ps[1].type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;          ps[1].descriptorCount = STAGES * DPOOL_SETS;
    ps[2].type = VK_DESCRIPTOR_TYPE_SAMPLER;                ps[2].descriptorCount = STAGES * DPOOL_SETS;
    dpci.maxSets = DPOOL_SETS;
    dpci.poolSizeCount = 3;
    dpci.pPoolSizes = ps;
    /* Game has private upload storage and retirement fences per slot.
     * Let the next camera record while the preceding image is retiring.
     * The second ring costs 132 MiB. Other images retain their own default. */
    const char *flight = getenv("RECOMP_FRAMES_IN_FLIGHT");
    vk.slot_count = (flight ? !strcmp(flight,"2") : pc_vk_match_stats(NULL)) ? FRAME_SLOTS : 1;
    for (unsigned n = 0; n < vk.slot_count; ++n) {
        FrameSlot *slot = &vk.slots[n];
        pci.queueFamilyIndex = vk.qfam;
        pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        if (vkCreateCommandPool(vk.dev, &pci, NULL, &slot->pool) != VK_SUCCESS)
            return 0;
        cai.commandPool = slot->pool;
        cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cai.commandBufferCount = 2;
        if (vkAllocateCommandBuffers(vk.dev, &cai, cbs) != VK_SUCCESS)
            return 0;
        slot->cmd = cbs[0];
        slot->cmd_up = cbs[1];
        if (vkCreateFence(vk.dev, &fci, NULL, &slot->fence) != VK_SUCCESS)
            return 0;
        {
            VkSemaphoreCreateInfo sci = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
            if (vkCreateSemaphore(vk.dev, &sci, NULL, &slot->acquired) != VK_SUCCESS)
                return 0;
        }

        if (vkCreateDescriptorPool(vk.dev, &dpci, NULL, &slot->dpool) != VK_SUCCESS)
            return 0;
        if (vk.stamp_mask) {
            const VkQueryPoolCreateInfo qpci = { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
                .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = GPU_ALL_QUERIES };
            if (vkCreateQueryPool(vk.dev, &qpci, NULL, &slot->queries) != VK_SUCCESS)
                slot->queries = VK_NULL_HANDLE;     /* counted as lost, never fatal */
        }

        if (!ring_make(&slot->vtx, 48u << 20, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)
                || !ring_make(&slot->idx, 4u << 20, VK_BUFFER_USAGE_INDEX_BUFFER_BIT)
                || !ring_make(&slot->ubo, 16u << 20, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT)
                || !ring_make(&slot->stage, 64u << 20, VK_BUFFER_USAGE_TRANSFER_SRC_BIT))
            return 0;
    }
    vk.work = vk.slots;
    vk.cmd = vk.work->cmd;
    vk.cmd_up = vk.work->cmd_up;
    if (!canvas_make())
        return 0;

    /* The attachments into the layouts the render pass expects, and the
     * stand-in for an empty stage cleared to nothing, as Direct3D samples it. */
    {
        VkClearColorValue zero;
        VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        memset(&zero, 0, sizeof zero);
        if (!device_ok(vkBeginCommandBuffer(vk.cmd, &bi), "begin device setup")) return 0;
        image_layout(draw_cmd(), vk.color, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        vkCmdClearColorImage(draw_cmd(), vk.color, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &range);
        sn_touch(vk.color);
        image_layout(draw_cmd(), vk.color, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                     VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        image_layout(draw_cmd(), vk.depth, daspect, VK_IMAGE_LAYOUT_UNDEFINED,
                     VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        image_layout(draw_cmd(), vk.dummy, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        vkCmdClearColorImage(draw_cmd(), vk.dummy, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &range);
        sn_touch(vk.dummy);
        image_layout(draw_cmd(), vk.dummy, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        /* TextureCube requires a cube view even when the stage is empty. */
        range.layerCount=6;
        image_layout_layers(draw_cmd(),vk.dummy_cube,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_UNDEFINED,
                            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,0,1,0,6);
        vkCmdClearColorImage(draw_cmd(),vk.dummy_cube,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,&zero,1,&range);
        sn_touch(vk.dummy_cube);
        image_layout_layers(draw_cmd(),vk.dummy_cube,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,0,1,0,6);
        if (!device_ok(vkEndCommandBuffer(vk.cmd), "finish device setup")) return 0;
        si.commandBufferCount = 1;
        si.pCommandBuffers = &vk.cmd;
        if (!device_ok(vkQueueSubmit(vk.queue, 1, &si, vk.work->fence), "submit device setup") ||
            !device_ok(vkWaitForFences(vk.dev, 1, &vk.work->fence, VK_TRUE, MAXSPIN_FENCE_TIMEOUT_NS),
                       "wait for device setup")) return 0;
    }

    cache_open();
    help_start();
    vk.vs_fixed = shader_make(s_vs_fixed, 1, "vs_fixed");
    vk.ps_tex = shader_make(s_ps_tex, 0, "ps_tex");
    vk.ps_notex = shader_make(s_ps_notex, 0, "ps_notex");
    if (!vk.vs_fixed || !vk.ps_tex || !vk.ps_notex) return 0;
    pc_warm_start();
    return !vk.device_failed;
}

static HRESULT __stdcall d3d_QueryInterface(IDirect3D8 *s, const IID *iid, void **pp)
{ (void)s; (void)iid; (void)pp; return D3DERR_INVALIDCALL; }
static ULONG __stdcall d3d_AddRef(IDirect3D8 *s)  { (void)s; return 1; }
static ULONG __stdcall d3d_Release(IDirect3D8 *s) { (void)s; return 0; }

int pc_vk_set_raster_fit(PcVkRasterFit fit)
{
    if (vk.ready || vk.dev || g_device_made) return 0;
    s_fit_raster = fit;
    return 1;
}

int pc_vk_open_canvas(uint32_t width, uint32_t height)
{
    if (!width || !height || width > 16384 || height > 16384) return 0;
    if (g_device_made) return vk.ready && vk.lw == width && vk.lh == height;
    if (vk.device_failed) return 0;
    memset(&vk, 0, sizeof vk);
    memset(gpu_frames, 0, sizeof gpu_frames);
    memset(set_cache, 0, sizeof set_cache);
    memset(cut_variants, 0, sizeof cut_variants);
    vk.lw = width;
    vk.lh = height;
    vk.scale = s_scaling ? s_render_scale : 1;
    vk.tw = s_scaling ? d3d8_canvas_width(vk.lw, vk.lh, vk.scale, s_canvas_num, s_canvas_den)
                      : vk.lw * vk.scale;
    vk.th = vk.lh * vk.scale;
    if (!device_make() || !choose_device_raster(0)
        || ((s_guest_raster_explicit || s_pc_raster.width)
            && !raster_size(vk.lw,vk.lh,1,0,&vk.tw,&vk.th))
        || !resources_make()) {
        LOG("the device could not be created (requested raster/device limits checked)");
        return 0;
    }
    vk.rs[D3DRS_ZFUNC] = D3DCMP_LESSEQUAL;
    vk.rs[D3DRS_ZWRITEENABLE] = 1;
    vk.rs[D3DRS_SRCBLEND] = D3DBLEND_ONE;
    vk.rs[D3DRS_DESTBLEND] = D3DBLEND_ZERO;
    vk.rs[D3DRS_BLENDOP] = 1;
    vk.rs[D3DRS_ALPHAFUNC] = D3DCMP_ALWAYS;
    vk.rs[D3DRS_COLORWRITEENABLE] = 0xF;
    vk.ready = 1;
    sn_live=sn_enabled;
    sx_device_ready();
    {
        static int registered;
        if (!registered++)
            atexit(pc_vk_shutdown);
        pthread_mutex_lock(&cache_lock);
        cache_online = vk.pcache && vkc_enabled();
        pthread_mutex_unlock(&cache_lock);
    }
    if (vk.window_requested)
        swapchain_make();
    if (vk.device_failed) return 0;
    if(s_pc_raster.width)LOG("PC canvas %ux%u; logical %ux%u; AA1 reference pitch=%u lines=%u",
                              vk.tw,vk.th,vk.lw,vk.lh,s_pc_raster.aa1_pitch,s_pc_raster.aa1_lines);
    if(s_guest_raster_explicit)LOG("guest RGBA raster density %u/%u; logical aliases preserved; depth-only unchanged",s_guest_raster_num,s_guest_raster_den);
    LOG("ready: %ux%u target (%ux%u at scale %u), depth format %s", vk.tw, vk.th, vk.lw, vk.lh,
        vk.scale, vk.depth_fmt == VK_FORMAT_D24_UNORM_S8_UINT ? "D24S8" : "D32FS8");
    g_device.lpVtbl = &g_device_vtbl;
    g_device_made = 1;
    return 1;
}

static HRESULT __stdcall d3d_CreateDevice(IDirect3D8 *s, UINT adapter, DWORD devtype,
        HWND hwnd, DWORD flags, D3DPRESENT_PARAMETERS *pp, IDirect3DDevice8 **out)
{
    (void)s; (void)adapter; (void)devtype; (void)hwnd; (void)flags;
    if (!out || !pp) return D3DERR_INVALIDCALL;
    if (!g_device_made && !pc_vk_open_canvas(pp->BackBufferWidth ? pp->BackBufferWidth : 640,
                                             pp->BackBufferHeight ? pp->BackBufferHeight : 480))
        return D3DERR_INVALIDCALL;
    if (!vk.ready) return D3DERR_INVALIDCALL;
    *out = &g_device;
    return D3D_OK;
}

static const IDirect3D8Vtbl g_d3d8_vtbl = {
    d3d_QueryInterface, d3d_AddRef, d3d_Release,
    d3d_CreateDevice,
};
static IDirect3D8 g_d3d8 = { &g_d3d8_vtbl };

/* ── Public ────────────────────────────────────────────────────────────── */

IDirect3D8 *xbox_Direct3DCreate8(UINT sdk) { (void)sdk; return &g_d3d8; }
IDirect3DDevice8 *xbox_GetD3DDevice(void) { return g_device_made ? &g_device : NULL; }
IDirect3DDevice8 *d3d8_GetDevice(void) { return xbox_GetD3DDevice(); }
void d3d8_PresentFrame(void) { if (g_device_made) dev_Present(&g_device, NULL, NULL, NULL, NULL); }
unsigned d3d8_GetRenderScale(void) { return vk.scale ? vk.scale : 1; }
/* Host pixels per title pixel, across and down (a widescreen canvas is wider). */
float d3d8_GetCanvasScaleX(void) { return vk.lw ? (float)vk.tw / (float)vk.lw : (float)d3d8_GetRenderScale(); }
float d3d8_GetCanvasScaleY(void) { return vk.lh ? (float)vk.th / (float)vk.lh : (float)d3d8_GetRenderScale(); }
UINT d3d8_GetBackbufferWidth(void) { return vk.lw; }
UINT d3d8_GetBackbufferHeight(void) { return vk.lh; }

/* Exact current bindings on the GPU executor after ordered backend submission. */
int d3d8_vk_snapshot_configure(D3D8VkSnapshotOwner owner,void*user){
 if(vk.ready||sn_enabled||!owner)return 0;
 sn_owner=owner;sn_owner_user=user;sn_enabled=1;return 1;
}
static int sn_lock(void*unused){(void)unused;return sn_accessible();}
static void sn_unlock(void*unused){(void)unused;}
static int sn_generation_get(void*unused,VfpGeneration*g,uint64_t*device){
 (void)unused;if(!sn_accessible()||!vk.ready)return 0;
 *g=sn_generation;*device=sn_device_generation;return g->scene&&g->view;
}
static int sn_resolve(void*unused,const VfpResource*resource,VksSource*out){
 (void)unused;if(!sn_accessible()||!resource||!out)return 0;
 return vkr_find(&sn_versions,resource->identity,resource->version,out);
}
static int sn_binding(VkImage image,VkImageLayout layout,unsigned role,uint32_t fmt,uint32_t w,uint32_t h,uint32_t pitch,VfpResource*out){
 VksSource*entry=vkr_image(&sn_versions,image);
 if(!entry||!entry->content_version)return 0;
 entry->layout=layout;
 *out=(VfpResource){entry->storage_identity,entry->content_version,role,fmt,w,h,pitch};return 1;
}
int d3d8_vk_snapshot_bindings(VfpResource*out,uint32_t capacity,uint32_t*count){
 VfpResource resources[6];unsigned n=0;
 if(!out||!count||capacity<6||!vk.ready||!sn_accessible()||(rt_active&&rt_active->depth_only))return 0;
 /* No unsubmitted upload/draw may follow the image transition/copy. Flush
  * first, still on the same executor; future draws rebind through frame_begin. */
 if(!frame_submit())return 0;
 VkImage color=rt_active?rt_active->tex.img:vk.color;
 uint32_t w=rt_active?rt_active->tex.width:vk.lw,h=rt_active?rt_active->tex.height:vk.lh;
 if(!sn_binding(color,rt_active?rt_active->layout:VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VFP_COLOR,rt_active?rt_active->tex.format:D3DFMT_LIN_A8R8G8B8,w,h,rt_active?rt_active->desc.color_pitch:w*4,&resources[n++]))return 0;
 VkImage depth=rt_active?(rt_active->depth?rt_active->depth->img:VK_NULL_HANDLE):vk.depth;
 if(depth&&!sn_binding(depth,rt_active?rt_active->depth->layout:VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,VFP_DEPTH,rt_active&&rt_active->depth->zformat==16?D3DFMT_LIN_D16:D3DFMT_LIN_D24S8,w,h,rt_active?rt_active->desc.zeta_pitch:w*4,&resources[n++]))return 0;
 const NV2ACombinerState*state=d3d8_combiners_nv2a_state();
 for(unsigned stage=0;stage<4;stage++){
  VkTex*t=vk.tex[stage];if(t&&sx_view(t,stage)!=t->view)return 0; /* filteredUI snapshot not implemented: never export original bytes as filtered view */
  VkImage image=t?t->img:VK_NULL_HANDLE;VkImageLayout layout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  if(t&&!t->borrowed){
   if(!t->levels||t->levels>MAX_TEX_LEVELS)return 0;
   uint32_t mask=(1u<<t->levels)-1;
   if(t->cube){for(unsigned face=0;face<6;face++)if((t->face_have[face]&mask)!=mask)return 0;}
   else if((t->have&mask)!=mask)return 0;
  }
  if(!image){unsigned mode=state?(state->texture_program>>(stage*5))&31u:0;image=mode==3? vk.dummy_cube:vk.dummy;}
  /* Both normalized/linear RT views and depth sample views share this exact
   * registry image, storage identity and content version. */
  for(unsigned i=0;i<rt_color_n;i++)if(rt_colors[i]->tex.img==image)layout=rt_colors[i]->layout;
  for(unsigned i=0;i<rt_depth_n;i++)if(rt_depths[i]->img==image)layout=rt_depths[i]->layout;
  if(!sn_binding(image,layout,VFP_TEXTURE0+stage,t?t->format:0,t?t->width:1,t?t->height:1,t?t->pitch:4,&resources[n++]))return 0;
 }
 memcpy(out,resources,n*sizeof*resources);*count=n;return 1;
}
int d3d8_vk_snapshot_capture(VfpBudget*budget,const VfpSource*draw,VfpPacket**out){
 if(!out)return VFP_INVALID;
 *out=NULL;
 if(!draw||!budget||!draw->generation.scene||!draw->generation.view||!sn_accessible())return VFP_NO_PROVIDER;
 VfpResource resources[6];uint32_t count=0;
 if(!d3d8_vk_snapshot_bindings(resources,6,&count))return VFP_RESOURCE;
 sn_generation=draw->generation;
 if(!sn_context){VksAccess access={NULL,sn_lock,sn_unlock,sn_resolve,sn_generation_get};if(!queue_client_enter())return VFP_RESOURCE;sn_context=vks_create(vk.phys,vk.dev,vk.queue,vk.qfam,&access,64u*1024u*1024u);if(!sn_context)return VFP_RESOURCE;}
 VfpSource source=*draw;source.resource_count=count;source.resources=resources;source.texture_mask=15;
 VfpProvider provider=vks_provider(sn_context);return vfp_capture(budget,&provider,&source,out);
}
VksContext*d3d8_vk_snapshot_context(void){return sn_accessible()?sn_context:NULL;}
int d3d8_vk_snapshot_release(VfpPacket**packet){if(!sn_accessible())return 0;vfp_release(packet);if(sn_context)vks_collect(sn_context);return 1;}
int d3d8_vk_snapshot_close(void){return sn_accessible()&&vks_destroy(&sn_context);}

/* Monotonic actual scene draw issue count, not PGRAPH success/clear/present. */
uint64_t d3d8_vk_snapshot_draw_serial(void){return sn_accessible()?sn_draw_serial:0;}
int d3d8_vk_snapshot_draw_state(void*out,uint32_t cap,uint32_t*bytes){
 struct SnapshotDrawState {
  uint32_t version,bytes;DWORD rs[MAX_RS],tss[STAGES][32];
  uint32_t scissor[4];float blend[4];int polygon_offset;float slope,units;
  int points;float point_size;float frame_constants[12];NV2APSConstants ps_constants;NV2ACombinerState combiner;
 } state;
 if(!out||!bytes||cap<sizeof state||!sn_accessible()||!vk.ready||!vk.frame_open||!vk.work->ubo.map||
    (uint64_t)vk.dyn_off[2]+sizeof state.frame_constants>vk.work->ubo.size||
    (uint64_t)vk.dyn_off[0]+sizeof state.ps_constants>vk.work->ubo.size)return 0;
 const NV2ACombinerState*c=d3d8_combiners_nv2a_state();if(!c)return 0;
 memset(&state,0,sizeof state);state.version=1;state.bytes=sizeof state;
 memcpy(state.rs,vk.rs,sizeof state.rs);memcpy(state.tss,vk.tss,sizeof state.tss);
 memcpy(state.scissor,vk.scissor,sizeof state.scissor);memcpy(state.blend,vk.blend_color,sizeof state.blend);
 state.polygon_offset=vk.polygon_offset;state.slope=vk.polygon_slope;state.units=vk.polygon_units;
 state.points=vk.points;state.point_size=vk.point_size;state.combiner=*c;
 memcpy(state.frame_constants,vk.work->ubo.map+vk.dyn_off[2],sizeof state.frame_constants);
 memcpy(&state.ps_constants,vk.work->ubo.map+vk.dyn_off[0],sizeof state.ps_constants);
 memcpy(out,&state,sizeof state);*bytes=sizeof state;return 1;
}

#include "d3d8_vk_coherence.inc"

/* Shared initializer: only identical actual executor authority is reusable.
 * General configure remains one-shot; no late/foreign owner can join it. */
static int snapshot_executor_owner(void*unused){(void)unused;return nv2a_executor_is_owner();}
int d3d8_vk_snapshot_executor_configure(void){
 if(vk.ready||vk.dev||g_device_made)return 0;
 if(sn_enabled)return sn_owner==snapshot_executor_owner&&sn_owner_user==NULL;
 return d3d8_vk_snapshot_configure(snapshot_executor_owner,NULL);
}
int d3d8_vk_coherence_configure(void){
 if(vk.ready||vk.dev||g_device_made)return 0;
 if(!d3d8_vk_snapshot_executor_configure()||!rjp_configure(nv2a_executor_is_owner))return 0;
 int covered=rjp_coverage_begin();
 const char*diag=getenv("TOPSPIN_CREATOR_MATERIAL_DIAGNOSTICS");
 cd_enabled=covered&&diag&&!strcmp(diag,"1");return covered;
}

/* Include at end of exporter94 backend candidate TU. Own work djultra64.
 * Requires original SDK93 executor ownership and exporter94 allocation ledger.
 * Filtering is prepared before SetTexture, NEVER from inside bind_draw/pass. */
#include "sprite_xbr_vk.h"
#include "d3d8_sprite_xbr.h"
#include <stdatomic.h>
static _Atomic unsigned sx_capable;
static void sx_device_ready(void){atomic_store_explicit(&sx_capable,sxvk_supported(vk.phys,vk.qfam),memory_order_release);}
static unsigned sx_factor=1;
static SxVkContext*sx_context;
static _Atomic int sx_init_failed;
typedef struct SxFrozen {VksContext*context;VfpProvider provider;VfpResource resource;void*lease;struct SxFrozen*next;} SxFrozen;
static SxFrozen*sx_pending;
static int sx_owner(void*u){(void)u;return vk.ready&&sn_accessible();}
static int sx_epoch(void*u,VfpGeneration*g,uint64_t*device){(void)u;if(!sx_owner(NULL))return 0;*device=sn_device_generation;*g=(VfpGeneration){sn_device_generation,sn_device_generation};return 1;}
/* Filter lifecycle epoch above is NOT a fabricated title scene/camera. No
 * packet/camera/simulation semantics are imported into this resource cache. */
static int sx_resolve(void*u,const VfpResource*r,VksSource*out){(void)u;return sx_owner(NULL)&&vkr_find(&sn_versions,r->identity,r->version,out);}
/* Every SxFrozen is a queue client: its copy, and the filter that reads it. */
static void sx_collect_sources(void){
 SxFrozen**p=&sx_pending;while(*p){SxFrozen*f=*p;vks_collect(f->context);if(vks_destroy(&f->context)){*p=f->next;free(f);queue_client_leave();}else p=&f->next;}
}
static uint64_t sx_pending_bytes(void){uint64_t n=0;for(SxFrozen*f=sx_pending;f;f=f->next)n+=vks_charged_bytes(f->context);return n;}
static uint64_t sx_external(void*u){(void)u;return sx_pending_bytes();}
static unsigned sx_pending_count(void){unsigned n=0;for(SxFrozen*f=sx_pending;f;f=f->next)n++;return n;}
static void sx_retire_source(SxFrozen*f){
 if(f->lease){f->provider.release(f->provider.user,&f->resource,f->lease);f->lease=NULL;}
 vks_collect(f->context);if(vks_destroy(&f->context)){free(f);queue_client_leave();}else{f->next=sx_pending;sx_pending=f;}
}
static void sx_release(void*u,SxVkSnapshot*s){(void)u;SxFrozen*f=s->lease;sx_retire_source(f);memset(s,0,sizeof*s);}
static int sx_acquire(void*u,const SxVkKey*k,uint64_t allowance,SxVkSnapshot*out){
 (void)u;if(!sx_owner(NULL)||!frame_submit())return 0;sx_collect_sources();if(sx_pending_count()>=32||!allowance)return 0;
 VksSource exact;if(!vkr_find(&sn_versions,k->allocation,k->version,&exact)||exact.device_generation!=k->device_generation||exact.width!=k->width||exact.height!=k->height||exact.mips!=1||exact.layers!=1||exact.format!=VK_FORMAT_R8G8B8A8_UNORM||exact.aspects!=VK_IMAGE_ASPECT_COLOR_BIT||exact.layout!=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)return 0;
 SxFrozen*f=calloc(1,sizeof*f);if(!f)return 0;if(!queue_client_enter()){free(f);return 0;}VksAccess a={NULL,sn_lock,sn_unlock,sx_resolve,sx_epoch};f->context=vks_create(vk.phys,vk.dev,vk.queue,vk.qfam,&a,allowance);if(!f->context){free(f);queue_client_leave();return 0;}
 f->resource=(VfpResource){k->allocation,k->version,VFP_TEXTURE0,k->guest_format,k->width,k->height,k->width*4};f->provider=vks_provider(f->context);
 if(!f->provider.retain(f->provider.user,&f->resource,&f->lease)){sx_retire_source(f);return 0;}
 VkImage image;VkFormat format;uint32_t w,h;if(!vks_image(f->context,f->lease,&image,&format,&w,&h)){sx_retire_source(f);return 0;}
 *out=(SxVkSnapshot){image,format,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,w,h,vks_charged_bytes(f->context),f};return 1;
}
static int sx_init(void)
{
    if (sx_context) return 1;
    if (sx_init_failed || !sx_owner(NULL) || !d3d8_vk_sprite_filter_supported()) return 0;
    sx_init_failed=1;
    SxVkAccess access={NULL,sx_owner,sx_acquire,sx_release,sx_external};
#ifdef MAXSPIN_STATIC_SPIRV
    sx_context=sxvk_create(vk.phys,vk.dev,vk.queue,vk.qfam,sn_device_generation,&access,
                           pc_spv_xbr_linear,sizeof pc_spv_xbr_linear,
                           pc_spv_xbr_rgba8,sizeof pc_spv_xbr_rgba8);
#else
    if (!shader_compiler()) return 0;
    shaderc_compilation_result_t a=pc_compile_xbr(vk.sc,0);
    shaderc_compilation_result_t b=pc_compile_xbr(vk.sc,1);
    if(a && b && shaderc_result_get_compilation_status(a)==shaderc_compilation_status_success &&
            shaderc_result_get_compilation_status(b)==shaderc_compilation_status_success) {
        sx_context=sxvk_create(vk.phys,vk.dev,vk.queue,vk.qfam,sn_device_generation,&access,
                               (const uint32_t*)shaderc_result_get_bytes(a),shaderc_result_get_length(a),
                               (const uint32_t*)shaderc_result_get_bytes(b),shaderc_result_get_length(b));
    }
    if (a) shaderc_result_release(a);
    if (b) shaderc_result_release(b);
#endif
    if (sx_context) sx_init_failed=0;
    return sx_context!=NULL;
}
int d3d8_vk_set_sprite_filter(unsigned factor){if(vk.ready||(factor!=1&&factor!=2&&factor!=4))return 0;sx_factor=factor;return 1;}
int d3d8_vk_sprite_filter_supported(void){return atomic_load_explicit(&sx_capable,memory_order_acquire)!=0;}
unsigned d3d8_vk_sprite_filter_requested(void){return sx_factor;}
unsigned d3d8_vk_sprite_filter_current(void){return sn_enabled&&!atomic_load_explicit(&sx_init_failed,memory_order_acquire)&&d3d8_vk_sprite_filter_supported()?sx_factor:1;}
void d3d8_vk_sprite_texture_admit(void*texture,uint32_t profile,unsigned uploaded_now){
 VkTex*t=texture;if(!t)return;if(!profile)t->sprite_auth=(SxVkAuth){0};t->sprite_view=VK_NULL_HANDLE;t->sprite_storage=t->sprite_version=0;
 if(sx_factor==1||!profile||profile>3||!sx_owner(NULL)||t->cube||t->borrowed||t->format!=D3DFMT_DXT3||t->levels!=1||!(t->have&1)||!t->img)return;
 /* Cache hits do not flush. On a miss, sx_acquire submits earlier original
  * commands before provider94 copies, still before next draw ring allocation. */
 VksSource*current=vkr_image(&sn_versions,t->img);if(!current||!current->content_version)return;
 if(!sxvk_auth(&t->sprite_auth,profile,(int)uploaded_now,current->storage_identity,current->content_version))return;
 current->layout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;SxVkKey key={current->storage_identity,current->content_version,current->device_generation,profile,t->width,t->height,0x0e,sx_factor};
 if(!sx_init())return;VkImageView result=sxvk_get(sx_context,&key);if(result){t->sprite_view=result;t->sprite_storage=key.allocation;t->sprite_version=key.version;}
}
/* Called from bind_draw WITHOUT submit, allocation, owner mutation or filtering.
 * A direct later Upload/LockRect bumps ledger version; stale filtered content
 * cannot be used even if the next draw bypasses the generic ready bind. */
static VkImageView sx_view(const VkTex*t,unsigned stage){
 if(!t||!t->sprite_view||!sx_owner(NULL))return t?t->view:VK_NULL_HANDLE;
 const NV2ACombinerState*cs=d3d8_combiners_binding(NULL);if(!cs||!sxvk_draw_policy(stage,cs->texture_program,cs->explicit_nv2a,cs->texture_control[0],vk.rs[D3DRS_ALPHATESTENABLE]))return t->view;
 VksSource*s=vkr_image(&sn_versions,t->img);return s&&s->storage_identity==t->sprite_storage&&s->content_version==t->sprite_version?t->sprite_view:t->view;
}
int d3d8_vk_sprite_filter_close_idle(void){if(!sx_owner(NULL))return 0;if(!sxvk_destroy_idle(&sx_context))return 0;sx_collect_sources();return sx_pending==NULL;}

#include "visual_scene_provider.inc"

#include "visual_scene_host_policy.inc"

#include "visual_scene_gpu_draw.inc"

#include "visual_scene_replay_device.inc"

#include "visual_scene_wsi.inc"

#include "visual_scene_source_session.inc"
