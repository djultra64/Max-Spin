/* PC canvas, native window presentation and diagnostic readback.
 * Render-thread only. Own work: djultra64. */
#ifndef MAXSPIN_PC_VULKAN_H
#define MAXSPIN_PC_VULKAN_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PC_VK_FAILED = -1,
    PC_VK_SKIPPED = 0,     /* rendered, no window image queued */
    PC_VK_QUEUED = 1,      /* accepted by the compositor, not proof of scanout */
    PC_VK_OFFSCREEN = 2,   /* intentional offscreen rendering */
    PC_VK_DEFERRED = 3,    /* separate replay presenter owns the window */
    PC_VK_KEPT = 4         /* complete, given to the window later, see pc_vk_between_keep: its
                            * QUEUED event comes then and says what became of it */
} PcVkResult;

typedef struct {
    uint64_t serial;              /* readback identity, including intermediate pictures */
    uint32_t width, height;       /* actual canvas pixels, before scaling to the window */
    PcVkResult result;
} PcVkFrame;
typedef struct {
    const uint8_t *rgba;          /* top-down RGBA8, borrowed until the next GPU operation */
    uint32_t pitch;
} PcVkPixels;

/* Producer-facing geometry. Screen coordinates and texture coordinates
 * are already divided. Vulkan restores clip W before rasterization. */
typedef struct {
    float x,y,z,u,v;
    uint32_t color;               /* packed ARGB8 */
    float w,fog;                   /* clip W, 1 for a flat UI vertex */
} PcVkScreenVertex;
typedef enum {
    PC_VK_TRIANGLES, PC_VK_STRIP, PC_VK_FAN, PC_VK_QUADS, PC_VK_QUAD_STRIP,
    PC_VK_LINES, PC_VK_LINE_STRIP, PC_VK_LINE_LOOP, PC_VK_POINTS
} PcVkTopology;
typedef struct { int32_t x1,y1,x2,y2; } PcVkRect;
enum { PC_VK_CLEAR_COLOR=1, PC_VK_CLEAR_DEPTH=2, PC_VK_CLEAR_STENCIL=4 };

/* The fixed and programmable producers share these material selectors.
 * Comparison, blend and stencil codes use the existing shader ABI. */
typedef struct {
    uint32_t depth_test,depth_write,depth_func;
    uint32_t stencil_test,stencil_func,stencil_ref,stencil_read,stencil_write;
    uint32_t stencil_fail,depth_fail,stencil_pass;
    uint32_t blend,src,dst,operation,constant;
    uint32_t alpha_test,alpha_ref,alpha_func;
    uint32_t cull,color_mask;
} PcVkMaterial;

/* Select once, before creating the device. The Game worker and synthetic
 * fixtures can opt in. Other workers retain their usual device. */
void pc_vk_select_match(void);
typedef struct {
    uint64_t passes, draws, indexed, blended, stencil, depth_only, intermediate;
    uint64_t players, alpha_test, replay, screen, missing, invalid, pipeline_binds;
    uint64_t vertex_sources, fragment_sources, shader_errors;
} PcVkMatchStats;
void pc_vk_match_shader(int stage); /* 1 vertex, 2 fragment, 0 rejected source */
int pc_vk_match_stats(PcVkMatchStats *out); /* render owner only */
int pc_vk_ready(void);
/* Check whether the executor can publish a CPU-side progress marker.
 * Only the host shutdown gate can run concurrently with the render owner. */
int pc_vk_guest_complete(void);
int pc_vk_stopping(void);
void pc_vk_shutdown(void);
uint64_t pc_vk_completed_submissions(void);
int pc_vk_clear(const PcVkRect *region,uint32_t flags,uint32_t argb,float depth,uint32_t stencil);
int pc_vk_set_material(const PcVkMaterial *material);
void pc_vk_set_fog(uint32_t enabled,uint32_t argb);
int pc_vk_draw_screen(PcVkTopology topology,const PcVkScreenVertex *vertices,
                      uint32_t count,float depth_scale);

/* Indexed scene geometry. Each vertex contains one packed float4 per
 * active input (one float4 for a program with no attributes). A cache
 * hit needs no shader generation or compilation on the producer. */
typedef struct {
    PcVkTopology topology;
    uint32_t program,attributes;
    const char *source;
    const float *constants;        /* 192 float4, keyed by constant_revision */
    uint32_t constant_revision;
    float depth_scale,texture_scale[2];
    const float *vertices;
    uint32_t vertex_count;
    const uint16_t *indices;
    uint32_t index_count;
    uint32_t replay_id;            /* the caller's number for pc_vk_draw_between, 0 for none */
    const float (*screen)[4];      /* where the six corners of two triangles land, in the title's
                                    * pixels, with depth 0 to 1 and w; NULL if the caller does not say */
} PcVkMesh;

typedef enum {
    PC_VK_MESH_FAILED=-2, PC_VK_MESH_UNSUPPORTED=-1,
    PC_VK_MESH_NEEDS_SOURCE=0, PC_VK_MESH_READY=1, PC_VK_MESH_DRAWN=1
} PcVkMeshResult;
/* Preflight before the producer chooses the GPU vertex path. Leaves the
 * current command buffer and all vertex, index and uniform rings untouched. */
PcVkMeshResult pc_vk_prepare_program(uint32_t program,uint32_t attributes,int points,const char *source);
/* An exact installed vertex program can bypass both text generation and shaderc. */
PcVkMeshResult pc_vk_prepared_vertex(uint32_t hash,uint32_t attributes,
                                    const uint32_t (*program)[4],uint32_t capacity);
void pc_vk_set_point_mode(int enabled,float size);
PcVkMeshResult pc_vk_draw_mesh(const PcVkMesh *mesh);
/* Records the draws that still wait for a new shader or pipeline, if any. For
 * a moment when the caller would wait anyway. Render thread only. */
void pc_vk_finish_draws(void);

/* A second picture from the draws of the one just finished, with other vertex
 * constants. It is drawn into images of its own and shown from there. The
 * title's picture stays on the canvas for its own present. Render thread only.
 *
 * keep: whether this picture and the following ones keep their draws. The bank
 * function gives the 192 float4 for a replay_id: 0 leaves the draw as it was, 1
 * is a new bank and 2 is the same one as in the previous call. light: the draw
 * goes into a surface with depth alone, which later draws sample as a shadow
 * map. */
typedef int (*PcVkBetweenBank)(uint32_t replay_id, int light, const float **bank);
typedef enum {
    PC_VK_BETWEEN_REFUSED,      /* these draws cannot be used again */
    PC_VK_BETWEEN_DRAWN,        /* finished, for pc_vk_present_between */
    PC_VK_BETWEEN_NO_TIME,      /* given up before the GPU had any work of it */
    PC_VK_BETWEEN_LATE          /* not finished by latest_ns */
} PcVkBetweenResult;
typedef struct {
    uint64_t title_ns;          /* GPU time of the title's picture */
    uint64_t second_ns;         /* through completion, unknown when the fence timed out */
    uint64_t left_ns;           /* from the last submission of the title's to its end */
    int surfaces;               /* it only lacked surfaces, see pc_vk_between_prepare */
    int checked;                /* completed the draw list check before the deadline */
    uint64_t record_ns;         /* command recording, can overlap the title's GPU work */
    uint64_t shortfall_ns;      /* estimate in excess of the time left, zero if none */
} PcVkBetweenCost;              /* PC_VK_NS_UNKNOWN if not measured */
void pc_vk_keep_draws(int keep);
/* Why there can be none whatever is drawn, or NULL: how the window shows
 * images, something else that reads the display, or what is laid over it. */
const char *pc_vk_between_off(void);
/* Submits the title's picture and waits for it, and for the second one if that
 * is drawn. latest_ns, on the clock of PcVkFrameEvent, is when the second one
 * must be finished, and the end of any wait; 0 for no limit. */
PcVkBetweenResult pc_vk_draw_between(PcVkBetweenBank bank, uint64_t latest_ns, PcVkBetweenCost *cost);
/* For pictures that take most of their time to record. While it is on, what is
 * recorded goes to the GPU in parts. pc_vk_between_submit gives it the rest, as
 * soon as the picture is complete and before the matrices of the second one are
 * known. pc_vk_between_title waits for its end and tells how long that took
 * since then, 0 if it had not ended by latest_ns. */
void pc_vk_between_parts(int on);
/* Start the already staged original only, using a spare pair of commands.
 * Its final submission and presentation still belong to the title. */
int pc_vk_live_part(uint32_t color, uint64_t latest_ns, uint64_t display);
void pc_vk_between_submit(void);
uint64_t pc_vk_between_title(uint64_t latest_ns);
/* Shows it, once. Never waits: PC_VK_SKIPPED if the window cannot have it now. */
PcVkResult pc_vk_present_between(PcVkFrame *frame);
/* The other order, for a passage in which the title's pictures come later than
 * asked, and all by the same time. The next pc_vk_present gives the window the
 * second picture, if there is one, and keeps the title's until due_ns. It
 * returns PC_VK_KEPT, or shows the title's as ever if the window has no image
 * free for that. pc_vk_can_keep: whether the window allows it at all.
 * pc_vk_later_due is that time while one is kept, else 0. pc_vk_show_later
 * gives it to the window, from anywhere on the render thread, also with draws
 * half recorded: it only queues an image that is finished. If the next picture
 * has its turn before, pc_vk_drop_later leaves the kept one out. So does the
 * next pc_vk_present, which never waits for it. */
typedef struct {
    uint64_t present_id, due_ns;
    uint64_t queued_ns;         /* when the window got it, PC_VK_NS_UNKNOWN if it did not */
    PcVkResult result;          /* PC_VK_QUEUED, or PC_VK_SKIPPED: left out or refused */
} PcVkKept;
void pc_vk_between_pairs(int on);               /* request one extra image before creating the swapchain */
int pc_vk_can_keep(void);
int pc_vk_between_took(void);                   /* the last pc_vk_present gave the window the second one first */
void pc_vk_between_forget(void);                /* a second picture that came too late: it is not shown */
void pc_vk_between_keep(uint64_t due_ns);
uint64_t pc_vk_later_due(void);
int pc_vk_show_later(void);                     /* 1 shown, 0 none kept, -1 refused */
void pc_vk_drop_later(void);
int pc_vk_kept_outcome(PcVkKept *out);          /* once for each that was kept: 1, else 0 */
/* Images that the second pictures of the following steps need and that do not
 * exist yet, for as long as before_ns allows: asked before each of them. For
 * the wait after a picture that got none, and only once pc_vk_between_submit
 * has given all of it to the GPU. How many were made, -1 if the memory does not
 * suffice. A timed pc_vk_draw_between leaves only the missing allocation
 * requirements for the same submitted frame and display. A subsequent
 * draw always revalidates the commands and assigns the images again. */
enum { PC_VK_PREPARE_NS = 3000000 };            /* what one wait gives for it */
int pc_vk_between_prepare(uint64_t before_ns);
/* When the title's last picture was given to the window, PC_VK_NS_UNKNOWN if it
 * was not, or not yet. */
uint64_t pc_vk_title_queued_ns(void);
/* Render thread only. Immediate status returned by pc_vk_present for
 * this nonzero title id, before a possible later delivery. A timestamp
 * alone cannot distinguish a rejected image from an unavailable clock. */
int pc_vk_title_result(uint64_t present_id, PcVkResult *result);
/* Changes on a new swapchain, display, timing domain or visibility change. */
uint64_t pc_vk_display_generation(void);
/* Only 1 supplies a time. 0 pending, -1 not known. This separate result
 * needs a confirmed replacement by the original's own intermediate. */
enum { PC_VK_TITLE_REPLACED = -2 };
int pc_vk_title_shown(uint64_t present_id, uint64_t *flip_ns);
/* The first refresh of the display after this time, and how long one is. Worked
 * out from the last certain display time, and 0 unless that is less than a
 * quarter of a second old and the refresh a fixed one close to 60 Hz. */
int pc_vk_next_refresh(uint64_t after_ns, uint64_t *at_ns, uint64_t *refresh_ns);
const char *pc_vk_between_refusal(void);        /* why the last one was not drawn or shown */
/* How often work of the title's had to wait for that of a second picture. */
unsigned pc_vk_between_delayed(void);
/* Once for each picture of the title's: gives the memory back after a while. */
void pc_vk_between_rest(void);
/* For a log. The order in which the picture drew into and sampled the surfaces
 * that it changed after a use is only noted with the log on. check: what stops
 * these draws from being used again, "ok" if nothing does; that order goes to
 * `surfaces`. Changes nothing. */
void pc_vk_between_log(int on);
const char *pc_vk_between_check(char *surfaces, uint32_t size);
const char *pc_vk_between_detail(void);          /* refusal or preparation details for this step */
unsigned pc_vk_between_redone(void);             /* surfaces it drew beside the displayed one */
/* GPU time of recent presents, 0 if unknown. */
uint64_t pc_vk_recent_gpu_ns(void);

typedef struct VkTex PcVkTexture;
PcVkTexture *pc_vk_texture_create(uint32_t width,uint32_t height,uint32_t format,uint32_t levels);
PcVkTexture *pc_vk_cube_create(uint32_t edge,uint32_t format,uint32_t levels);
/* 1 uploaded, 0 identical, -1 error. Bytes include the complete mip chain. */
int pc_vk_texture_update(PcVkTexture *texture,const void *data,uint32_t bytes,int force);
/* Six faces. Each face starts at stride*n and contains exactly one mip chain. */
int pc_vk_cube_update(PcVkTexture *texture,const void *data,uint32_t bytes,uint32_t stride);
void pc_vk_texture_release(PcVkTexture *texture);
int pc_vk_texture_bind(unsigned stage,PcVkTexture *texture);
void pc_vk_sampler_address(unsigned stage,uint32_t u,uint32_t v);
void pc_vk_sampler_filter(unsigned stage,uint32_t min,uint32_t mag,uint32_t mip);

/* Set physical drawing dimensions before device creation. Pass 0,0 for
 * the optional two-sample pass if the title has no separate line density.
 * Logical coordinates and CPU-visible texture storage remain unchanged. */
int pc_vk_set_raster(uint32_t width, uint32_t height,
                     uint32_t aa1_width, uint32_t aa1_height);
/* Optional title policy for an explicit raster. Called on the render thread
 * after adapter selection, before allocating any canvas or scene images.
 * Return zero if no supported raster can be used on this adapter. */
typedef struct PcVkRasterCaps {
    uint32_t max_width, max_height;
    uint64_t target_budget; /* bytes reserved by policy for render targets */
    /* Valid only inside the callback. Measures one RGBA/depth pair, without
     * allocating image memory. Zero if the driver cannot create this pair. */
    int (*measure)(uint32_t width, uint32_t height, uint64_t *color, uint64_t *depth);
    /* Bytes available only to a raster above 2160 lines. Zero means that the
     * ordinary target_budget applies there too. */
    uint64_t extended_target_budget;
} PcVkRasterCaps;
typedef int (*PcVkRasterFit)(const PcVkRasterCaps *caps,
                             uint32_t *raster_width, uint32_t *raster_height);
int pc_vk_set_raster_fit(PcVkRasterFit fit);
int pc_vk_open_canvas(uint32_t logical_width, uint32_t logical_height);
/* Finish the current image on the graphics queue. May precede a change of
 * render target or a new clear. Window submission stays in pc_vk_present. */
void pc_vk_stage_display(uint32_t color);
int pc_vk_select_display(uint32_t color);
/* Planar R, G, B, 256 levels per channel. Call only on the render owner.
 * An identity curve bypasses the color pass. */
void pc_vk_set_display_curve(const uint8_t rgb[768]);
PcVkResult pc_vk_present(PcVkFrame *frame);
/* Render owner only. Consume this frame's fence waits and compile counts. */
uint64_t pc_vk_frame_timing(uint32_t *shaders, uint32_t *pipelines);

/* Bind before starting the render owner. Invalidation is also available
 * to the window thread, even if presentation stops altogether. */
typedef struct { int64_t shift_ns; uint64_t generation, expires_ns; } PcVkClockTarget;
void pc_vk_clock_connect(uint64_t (*generation)(int invalidate));
void pc_vk_display_visible(int visible);
int pc_vk_pace(int64_t shift_ns, int64_t spent_ns, PcVkClockTarget *target);
/* Any thread. The window, its display or the mode of that display may be another
 * one now, so nothing measured before counts for the clock. */
void pc_vk_display_changed(void);
/* As above, with the active window's refresh in Hz and opaque output id.
 * Zero means unknown. Never selects a mode or changes the game's clock. */
void pc_vk_display_mode(uint32_t numerator, uint32_t denominator, uintptr_t output);
uintptr_t pc_vk_display_output(void);

/* ---- Frame events -------------------------------------------------------
 * Identity comes from kernel/pc_frame_tag.h. Times use the same clock and
 * PC_VK_NS_UNKNOWN has the value of PC_FRAME_NS_UNKNOWN. */
#define PC_VK_FRAME_EVENT_VERSION 2u
#define PC_VK_NS_UNKNOWN UINT64_MAX
struct PcFrameTag;

/* Render owner. Following draws and clears belong to this tag until the next
 * call. The tag is copied. NULL means unknown. */
void pc_vk_tag_draws(const struct PcFrameTag *tag);
/* Render owner, immediately before pc_vk_present. Names that presentation and
 * every submission since the previous one. Used once. Zero means unknown. */
void pc_vk_identify_present(uint64_t present_id);
/* The same before pc_vk_present_between. That picture has no number of its own.
 * source_id is that of the title's picture it was made after. If the window
 * accepts it there is a QUEUED event, and one of what became of it, but none
 * for its GPU work, which counts for the title's next picture. */
void pc_vk_identify_between(uint64_t source_id);
typedef enum { PC_VK_PICTURE_TITLE, PC_VK_PICTURE_BETWEEN } PcVkPicture;

typedef enum {
    PC_VK_EVENT_QUEUED = 1,             /* pc_vk_present returned: one for each call, any result */
    PC_VK_EVENT_RETIRED,                /* all submissions of the presentation finished on the GPU */
    /* One of these at most for each image that was queued, some images later
     * and in order. None if the driver was not asked. */
    PC_VK_EVENT_DISPLAYED,              /* the driver gave a time, see certain */
    PC_VK_EVENT_UNSEEN,                 /* it was replaced: its neighbours were shown at two refreshes in a row */
    PC_VK_EVENT_UNTIMED                 /* the driver gave no time, and why is not known */
} PcVkEventKind;
/* GPU timestamp spans of one presentation, summed over its submissions. */
typedef enum {
    PC_VK_GPU_UPLOAD, PC_VK_GPU_DRAW, PC_VK_GPU_STAGED_COPY,
    PC_VK_GPU_COMPOSE,                  /* display curve and video plane */
    PC_VK_GPU_OUTPUT,                   /* reduction or final blit, with the overlay */
    PC_VK_GPU_STAGES
} PcVkGpuStage;

typedef struct PcVkFrameEvent {
    uint64_t present_id;                /* from pc_vk_identify_present, 0 if unknown */
    uint64_t recording;                 /* serial of its last command recording, from 1 */
    uint64_t submission;                /* serial of its last queue submission, 0 if none */
    uint64_t time_ns;                   /* queue return, observed retirement or actual display */
    /* CPU spans, valid in QUEUED. */
    uint64_t acquire_ns;                /* waiting for a window image */
    uint64_t queue_ns;                  /* inside the queue present call */
    uint64_t compile_ns;                /* shader and pipeline creation since the previous present */
    /* Valid in RETIRED. */
    uint64_t fence_ns;                  /* waiting for its fences */
    uint64_t gpu_ns;                    /* first to last timestamp, summed over submissions */
    uint64_t gpu_stage_ns[PC_VK_GPU_STAGES];
    uint32_t version;                   /* PC_VK_FRAME_EVENT_VERSION */
    uint32_t kind;                      /* PcVkEventKind */
    int32_t result;                     /* PcVkResult of the presentation, in every kind */
    uint32_t slot;                      /* recording slot, from 0 */
    uint32_t submissions;               /* queue submissions it needed, with forced flushes */
    uint32_t queries_lost;              /* timestamps unavailable, overflowed or not requested */
    uint32_t picture;                   /* PcVkPicture, in every kind */
    uint64_t source_id;                 /* from pc_vk_identify_between, else present_id */
    /* Valid in DISPLAYED, UNSEEN and UNTIMED. */
    uint64_t serial;                    /* of the images the driver was asked about, from 1 */
    uint64_t queued_ns;                 /* time_ns of its QUEUED event */
    uint32_t certain;                   /* 0: time_ns, always as reported, cannot be true or is not known to be */
    uint32_t later;                     /* QUEUED: of a picture that pc_vk_present had returned PC_VK_KEPT for */
    /* Only if certain, else PC_VK_NS_UNKNOWN. */
    uint64_t waited_ns;                 /* at least this long from the end of its work to its display */
    uint64_t display_gap_ns;            /* since the image shown before it, if both are certain and nothing unknown lies between */
} PcVkFrameEvent;

/* Copy and remove pending events, oldest first. One consumer at a time: the
 * render owner, or the host after the owner stopped. Never waits for the GPU.
 * lost, if not NULL, receives the total dropped by the bounded ring. */
unsigned pc_vk_frame_events(PcVkFrameEvent *out, unsigned capacity, uint64_t *lost);
/* Optional and synchronous. A stale frame can never return newer pixels. */
int pc_vk_read_rgba(const PcVkFrame *frame, PcVkPixels *pixels);

/* After pc_vk_shutdown, on any one thread, with no pc_vk_present in progress
 * and none to follow. The last picture queued for the window: B,G,R,X rows from
 * the top, width * 4 bytes each, valid until the process ends. NULL if there is
 * none, if it was drawn over since, if it needs more than max_bytes, or if
 * anything else can still use the device. The driver decides how long it takes. */
const void *pc_vk_last_picture(uint64_t max_bytes, uint32_t *width, uint32_t *height);

/* A packed 4:2:2 picture mixed over the canvas at presentation, like the NV2A
 * video overlay. The canvas itself is never modified, so hiding the plane
 * leaves nothing behind. Readback after a composed present returns the mix. */
typedef struct {
    const uint8_t *yuy2;             /* BT.601 studio range, top row first; read during the call */
    uint32_t pitch;                  /* bytes per row, at least 2*((width+1)&~1) */
    uint32_t width, height;
    float x, y, w, h;                /* destination, fractions of the reference screen */
    uint32_t aspect_num, aspect_den; /* shape of the reference screen, fitted in the display */
    int cover;                       /* the picture replaces the canvas: black around it */
} PcVkVideoPlane;
int pc_vk_video_show(const PcVkVideoPlane *plane);   /* 0 if it cannot be shown */
void pc_vk_video_hide(void);
uint64_t pc_vk_present_serial(void);                 /* presents completed so far */

#ifdef __cplusplus
}
#endif
#endif
