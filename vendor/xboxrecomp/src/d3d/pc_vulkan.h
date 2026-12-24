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
    PC_VK_DEFERRED = 3     /* separate replay presenter owns the window */
} PcVkResult;

typedef struct {
    uint64_t serial;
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
/* Optional and synchronous. A stale frame can never return newer pixels. */
int pc_vk_read_rgba(const PcVkFrame *frame, PcVkPixels *pixels);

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
