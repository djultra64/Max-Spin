#include "nv2a_executor_job.h"
#include "resource_provenance.h"
#include "resource_coherence_backend.h"
#include "resource_epoch_api.h"
#ifdef XBOXRECOMP_VISUAL_EXPORT
#include "pb_visual_packet_backend.h"
#include "visual_scene_journal_backend.h"
#endif
#include "../d3d/d3d8_fog.h"
/* Consume title drawing commands and publish graphics state to the Vulkan
 * backend. Rendering, attachment clears and presentation belong to the GPU.
 * The executor keeps the completed color address across a delayed flip,
 * even if the next batch has already bound a different attachment. */
#include <math.h>
#include "visual_pb_hooks.h"
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "nv2a_flip.h"
#include "kernel.h"   /* XBOX_CONTIG_BASE / XBOX_CONTIG_SIZE */
#include "xbox_memory_layout.h"   /* xbox_Nv2aFrameCounterFlip */
/* The swizzle decoder the D3D8 layer already uses -- one implementation of
 * Morton order, not a second one that can disagree with it. */
#include "../d3d/d3d8_swizzle.h"
#include "nv2a_vsh_interp.h"
#include "nv2a_combiner.h"
#include "nv2a_pb_point_capture.h"
#include "nv2a_pb_hair_capture.h"
#if defined(_WIN32)
#include <windows.h>
#define NV_TLS __declspec(thread)
#else
#define NV_TLS __thread
#endif
#include "../nv2a/nv2a_pgraph_d3d11.h"   /* Vulkan command bridge */
#include "nv2a_vsh_cpu.h"                 /* shared vertex-program HLSL adapter */
#include "pc_geometry.h"
#include "../d3d/pc_attachment_import.h"
#include "pc_texture_bindings.h"
#include "pc_commands.h"
#include <stdatomic.h>
#include "pc_material_state.h"
#include "pc_vertex_upload.h"
#include "pc_scene.h"
#include "pc_match_commands.h"

extern ptrdiff_t xbox_GetMemoryOffset(void);
extern uint32_t g_xbox_image_lo, g_xbox_image_hi;

/* Periodic progress markers are diagnostics, not execution controls.
 * Exact opt-in only; errors and explicit capture/trace paths are unchanged.
 * Own integration: djultra64. */
static int runtime_quiet_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0) {
        const char *value = getenv("RECOMP_RUNTIME_QUIET");
        enabled = value && !strcmp(value, "1");
    }
    return enabled;
}

/* Would writing this surface land on the title's own image?
 *
 * NV097_SET_SURFACE_COLOR_OFFSET is an offset within the colour DMA object,
 * not a guest virtual address, and this executor has always used it as one.
 * That is harmless while the two happen to agree and catastrophic when they do
 * not: the Xbox Dashboard names surface 0x00088000 at 1280x960x4, so clearing
 * it wrote 4.9 MB of opaque black from 0x00088000 to 0x00538000 -- straight
 * over its own code, its D3D context at 0x000BBFC0 and the register-block
 * pointer at 0x000BE2C4. The symptom was a title that submitted one perfect
 * frame and then spun forever in a pushbuffer-full loop, three layers away,
 * with every D3D global reading 0xFF000000: the clear colour.
 *
 * So refuse, and say so. Getting the address right needs the DMA object base
 * this ignores (NV097_SET_CONTEXT_DMA_COLOR); until that exists, writing
 * nothing is strictly better than writing over the guest, and a title that
 * cannot draw is easier to debug than one that has been overwritten.
 */
static int surface_hits_image(uint32_t base, uint32_t bytes)
{
    if (!g_xbox_image_hi || !bytes)
        return 0;
    return base < g_xbox_image_hi && base + bytes > g_xbox_image_lo;
}

/* Where a DMA-object offset actually lives.
 *
 * NV097_SET_SURFACE_COLOR_OFFSET is an offset inside the colour DMA object,
 * and for a framebuffer that object covers physical memory -- so the offset
 * is a physical address, not a guest VA. Those are the same number in this
 * runtime, which is why treating it as a VA works until it does not: on
 * hardware the image is mapped at VA 0x00010000 from arbitrary physical
 * pages, so a framebuffer at physical 0x84000 does not overlap it. Here it
 * would.
 *
 * The title tells us which it is by where it allocated. Half-Life 2's
 * framebuffer comes from MmAllocateContiguousMemory, which this runtime
 * serves from the window at XBOX_CONTIG_BASE, so physical P is visible at
 * XBOX_CONTIG_BASE + P -- clear of the image, and the same bytes the title's
 * own writes and the framebuffer window reach.
 *
 * So: use the offset as a VA when that is credible, and fall back to the
 * physical mirror exactly when it is not. Titles whose surfaces already sit
 * in ordinary RAM (Wreckless renders to the tiled alias of physical
 * 0x01954000) keep the first path and are unaffected.
 */
static uint32_t dma_resolve(uint32_t offset)
{
    extern uint32_t xbox_ContiguousAllocatedBytes(void);
    extern uint32_t xbox_PhysicalToVirtual(uint32_t pa);
    extern int xbox_PhysicalNamespaceEnabled(void);

    /* Private disjoint namespace: exact low-RAM backing conversion, including
     * DMA spans beyond the first translated page. Never use high-water guessing. */
    if (offset >= 0x04000000u && offset < 0x08000000u &&
            xbox_PhysicalNamespaceEnabled())
        return xbox_PhysicalToVirtual(offset);


    /* Did this runtime hand the offset out as contiguous memory? Then the
     * bytes live in the window, and that is not a guess: the arena is a bump
     * allocator from XBOX_CONTIG_BASE, so everything below its high-water
     * mark is memory some MmAllocateContiguousMemory call returned. The
     * title's own writes go through the window, so the executor's must too.
     *
     * Checking this BEFORE the image test is the whole point. The image test
     * only catches an offset that would land on the title's code, and whether
     * it does is an accident of where the image happens to end: Half-Life 2's
     * colour surface is physical 0x00A6C000, which clears the image by 700 KB.
     * So it looked like an ordinary VA, and the executor cleared 1.2 MB of
     * black straight through the guest heap -- which faulted the title three
     * frames later on a pointer that had been overwritten, while the real
     * framebuffer at 0x80A6C000 stayed untouched and the screen stayed black. */
    if (offset < xbox_ContiguousAllocatedBytes())
        return XBOX_CONTIG_BASE + offset;
    if (!surface_hits_image(offset, 1))
        return offset;
    if ((uint64_t)offset < XBOX_CONTIG_SIZE)
        return XBOX_CONTIG_BASE + offset;
    return offset;                         /* nothing better to offer */
}


/* NV097 methods this executor acts on. */
/* Blending. The pair this title programs, read from its own pushbuffer
 * rather than guessed: BLEND_ENABLE written 1168 times and left on,
 * SFACTOR 0x0302 (SRC_ALPHA) and DFACTOR 0x0303 (ONE_MINUS_SRC_ALPHA).
 * ALPHA_TEST_ENABLE is written 390 times and left at zero, so this is
 * blending and not an alpha test. */
#define NV097_SET_BLEND_ENABLE            0x0304
#define NV097_SET_BLEND_FUNC_SFACTOR      0x0344
#define NV097_SET_BLEND_FUNC_DFACTOR      0x0348
#define NV097_SET_BLEND_COLOR             0x034C
#define NV097_SET_BLEND_EQUATION          0x0350

#define NV097_SET_SURFACE_CLIP_HORIZONTAL 0x0200
#define NV097_SET_SURFACE_CLIP_VERTICAL   0x0204
#define NV097_SET_SURFACE_FORMAT          0x0208
#define NV097_SET_SURFACE_PITCH           0x020C
#define NV097_SET_SURFACE_COLOR_OFFSET    0x0210
#define NV097_SET_COLOR_CLEAR_VALUE       0x1D90
#define NV097_CLEAR_SURFACE               0x1D94
#define NV097_SET_VERTEX_DATA_ARRAY_OFFSET 0x1720   /* +i*4, 16 attributes */
#define NV097_SET_VERTEX_DATA_ARRAY_FORMAT 0x1760   /* +i*4 */
#define NV097_SET_BEGIN_END               0x17FC
#define NV097_SET_CONTROL0                0x0290
#define NV097_SET_CONTROL0_Z_FORMAT       (1u << 12)

#define NV097_SET_TEXTURE_OFFSET          0x1B00   /* +i*0x40 */
#define NV097_SET_TEXTURE_FORMAT          0x1B04
/* 0x1B20, as in nv2a_regs.h. This copy said 0x1B0C, which is CONTROL0, so the
 * texture's enable/LOD word was taken as its palette address and every
 * palettised texture was expanded through whatever memory that pointed at:
 * Def Jam's text, drawn into I8 textures, came out as solid blue boxes with
 * glyphs missing. */
#define NV097_SET_TEXTURE_PALETTE         0x1B20   /* +i*0x40 */
#define NV097_TEXFMT_SZ_I8_A8R8G8B8       0x0B     /* 8-bit index, ARGB palette */
#define NV097_TEXFMT_LU_IMAGE_A8R8G8B8    0x12     /* linear ARGB, what I8 expands to */
#define NV097_SET_TEXTURE_ADDRESS         0x1B08
#define NV097_SET_TEXTURE_CONTROL0        0x1B0C   /* bit 30: stage enable */
#define NV097_SET_TEXTURE_CONTROL1        0x1B10
#define NV097_SET_TEXTURE_IMAGE_RECT      0x1B1C
/* The buffer flip. A title double-buffers by telling the GPU which buffer
 * the CRTC reads and which it draws into, advancing the write index and
 * then stalling until the flip has happened. Ignoring these means the
 * stall never clears: Half-Life 2's loader submits its initialisation,
 * asks for a flip, and waits for it in a loop that makes no kernel calls
 * and burns no dispatch, which reads as a hang with no cause.
 *
 * ponytail: the flip completes the moment it is asked for, because there is
 * no scanout to be in the middle of. That makes every frame land instantly
 * and a title that paces itself on the flip runs as fast as it can draw.
 * Pacing wants the vblank clock in the kernel, not a sleep in here. */
#define NV097_SET_FLIP_READ               0x0120
#define NV097_SET_FLIP_WRITE              0x0124
#define NV097_SET_FLIP_MODULO             0x0128
#define NV097_FLIP_INCREMENT_WRITE        0x012C
#define NV097_FLIP_STALL                  0x0130
#define NV097_ARRAY_ELEMENT16             0x1800
/* Draw a run of vertices straight out of the arrays, with no index list:
 * bits 0..23 are the first vertex, bits 24..31 the count minus one. It may
 * appear several times inside one BEGIN_END to draw a longer run. */
#define NV097_ARRAY_ELEMENT32             0x1808
#define NV097_DRAW_ARRAYS                 0x1810
#define NV097_INLINE_ARRAY                0x1818
/* Immediate-mode vertices. SET_VERTEX3F/4F carry the position, and writing
 * its last component completes a vertex using whatever the SET_VERTEX_DATA*
 * registers currently hold for the other attributes. This is how Half-Life
 * 2's Xbox loader and the game's own 2D drawing submit every quad -- neither
 * uses INLINE_ARRAY -- so without these the executor saw SET_BEGIN_END pairs
 * with nothing attached and reported `draws 0` while a million and a half
 * textured quads a minute went past it. */
#define NV097_SET_VERTEX3F                0x1500   /* +0..0x08, 3 floats */
#define NV097_SET_VERTEX4F                0x1518   /* +0..0x0C, 4 floats */
#define NV097_SET_VERTEX_DATA2F_M         0x1880   /* + attr*8,  2 floats */
#define NV097_SET_VERTEX_DATA4F_M         0x1A00   /* + attr*16, 4 floats */
#define NV097_SET_VERTEX_DATA4UB          0x1940   /* + attr*4,  4 x u8 */
#define NV097_SET_VERTEX_DATA2S           0x1900   /* + attr*4,  2 x s16 */
#define NV097_SET_VERTEX_DATA4S_M         0x1980   /* + attr*8,  4 x s16 */

/* One immediate vertex, as this file packs it for the shared draw path:
 * position float4, diffuse D3DCOLOR, texcoord0 float2. */
/* An immediate-mode vertex: all 16 attributes as float4. */
#define IMM_VERTEX_DWORDS (NV_VERTEX_ATTRS * 4)

#define NV_VERTEX_ATTRS 16
#define NV_MAX_INDICES  32768
#define NV_MAX_INLINE   65536           /* dwords of INLINE_ARRAY per batch */

typedef PcTextureView Texture;

static struct {
    VertexAttr attr[NV_VERTEX_ATTRS];
    uint32_t   prim;                    /* SET_BEGIN_END parameter, 0 = ended */
    uint32_t   idx[NV_MAX_INDICES];
    uint32_t   idx_count;
    /* INLINE_ARRAY payload: vertices written straight into the pushbuffer
     * instead of into a buffer the title points at. Same vertex format, a
     * different place to read them from. */
    uint32_t   inline_buf[NV_MAX_INLINE];
    uint32_t   inline_count;
    /* Current values of the immediate-mode attributes, and how many complete
     * vertices they have produced in this batch. */
    /* Immediate mode: every attribute's current value, as the SET_VERTEX
     * methods leave it. Writing attribute 0 (position) emits a vertex. */
    float      imm_attr[NV_VERTEX_ATTRS][4];
    uint16_t   imm_used;                /* attributes written since BEGIN */
    uint32_t   imm_count;
    int        inline_active;
    uint32_t   draws, verts, nonzero_draws;
    float      min_x, max_x, min_y, max_y;
    uint32_t color_offset, pitch, format;
    /* A delayed swap may select the next draw target before the wait.
     * Zero is the main PC canvas, so it is a valid pending source. */
    uint32_t completed_color;
    int display_pending;
    uint32_t clip_x, clip_w, clip_y, clip_h;
    uint32_t clear_color;
    uint32_t clear_rect_h,clear_rect_v,clear_rect_known;
    uint32_t clears, unhandled_total;
    uint32_t flip_read, flip_write, flip_modulo, flips;
    uint32_t blend_enable, blend_sfactor, blend_dfactor;
    uint32_t blend_equation, blend_color;
    uint32_t color_mask;        /* SET_COLOR_MASK: A<<24 R<<16 G<<8 B */
    /* Visibility tests (D3D's Begin/EndVisibilityTest): pixels that pass the
     * depth test while counting is on, reported by GET_REPORT. */
    uint32_t zpass_enable, zpass_count, reports;
    Texture  texs[4];                   /* one per texture stage */
    uint32_t texture_control[4], texture_key[4];
    unsigned texture_key_known[4];
    /* Register combiners and the per-pixel state around them. rc_seen: the
     * title has programmed the combiners, so they decide every pixel's
     * colour; until then the old "stage 0 texel * diffuse" stands in. */
    Nv2aCombiner rc;
    int      rc_seen;
    uint32_t clip_plane_mode;           /* SET_SHADER_CLIP_PLANE_MODE */
    uint32_t alpha_test, alpha_func, alpha_ref;
    uint32_t fog_enable, fog_mode, fog_color, fog_gen;
    float fog_plane[4],fog_modelview[16];uint16_t fog_modelview_written;
    float    fog_param[2];
    /* Vertex programs (nv2a_vsh_interp.c) and the depth buffer, which
     * together are what a 3D scene needs and a 2D one never used. */
    uint32_t xf_mode;                   /* TRANSFORM_EXECUTION_MODE: 2 = program */
    float fixed_composite[16];          /* row-major, includes title viewport */
    uint16_t fixed_composite_written;
    uint32_t depth_test, depth_func, depth_mask;
    uint32_t zeta_offset, zstencil_clear, zeta_pitch, control0;
} s_gpu;

/* Current attributes and transform mode have one owner. */
int nv2a_vsh_active(void)
{
    return (s_gpu.xf_mode & 3u) == 2 && nv2a_vsh_program_loaded();
}
void nv2a_vsh_current(int attr, float out[4])
{
    if (attr >= 0 && attr < NV_VERTEX_ATTRS)
        memcpy(out, s_gpu.imm_attr[attr], sizeof s_gpu.imm_attr[attr]);
    else
        memset(out, 0, 4 * sizeof *out);
}

/* Unhandled methods, ranked. The interesting output is not that something was
 * skipped but which things dominate, because that is the order to implement
 * them in. */
#define PB_EXEC_MAX_UNHANDLED 2048
typedef struct { uint32_t method, count, last_param; } PbUnhandled;
static PbUnhandled s_unhandled[PB_EXEC_MAX_UNHANDLED];
static int s_unhandled_count;

/* Every texture-stage register, as the title last set it.
 * Texturing is not implemented yet; knowing which formats and sizes a title
 * actually programs is what decides which ones are worth implementing. */
#define NV_TEX_FIRST 0x1B00
#define NV_TEX_LAST  0x1BFC
static uint32_t s_tex_reg[(NV_TEX_LAST - NV_TEX_FIRST) / 4 + 1];
static uint8_t  s_tex_set[(NV_TEX_LAST - NV_TEX_FIRST) / 4 + 1];

/* Formats whose dimensions come from the format word and whose coordinates
 * arrive normalised, rather than from a pitch and SET_TEXTURE_IMAGE_RECT with
 * coordinates in texels. Swizzled and block-compressed are both in this group,
 * and every place that used to test only for swizzled needs the pair. */
static int tex_size_from_format(uint32_t fmt)
{
    return d3d8_format_is_swizzled(fmt) || d3d8_format_dxt_block_bytes(fmt);
}

static void tex_update_valid(Texture *t)
{
    t->valid = t->offset && t->width && t->height
            && (tex_size_from_format(t->color) || t->pitch) && !t->disabled;
}

/* d3d8_resources.c; its parameter is the D3DFORMAT enum, which this file does
 * not see and which is passed as a plain integer. */
unsigned int d3d8_format_bpp(uint32_t fmt);

/* Texels one row of a linear texture spans in memory: the pitch, which can be
 * wider than the image. The translator is sent the whole row width, so rows
 * land where they are, and coordinates are normalised by it. (Def Jam's movie
 * frames once came in 1344-byte rows for 640 texels; that was a lifter bug
 * padding every aligned row by 64 bytes (patch 0066), and they are 1280 now,
 * but a title may still choose a wider pitch.) */
static uint32_t linear_row_texels(const Texture *t)
{
    uint32_t bpp;

    if (tex_size_from_format(t->color) || !t->pitch)
        return t->width;
    bpp = d3d8_format_bpp(t->color) / 8u;
    if (!bpp || t->pitch % bpp || t->pitch / bpp < t->width)
        return t->width;
    return t->pitch / bpp;
}

static void record_tex_reg(uint32_t method, uint32_t param)
{
    s_tex_reg[(method - NV_TEX_FIRST) / 4] = param;
    s_tex_set[(method - NV_TEX_FIRST) / 4] = 1;
    /* A pitch is a linear texture's property. A swizzled one has no rows and
     * so no pitch, and requiring one here refused every swizzled texture --
     * which is nearly all of them, since swizzled is the Xbox default. That
     * left the title's own textures unsampled and every textured quad drawn in
     * flat vertex colour. */
}

static void note_unhandled(uint32_t method, uint32_t param)
{
    int i;

    /* By index, as nv2a_pb_scan.c's note(): this runs for most words of the
     * stream. The report sorts s_unhandled in place, so the index is kept as
     * method -> entry by a search only when the cached slot no longer holds
     * that method. */
    static uint16_t slot[0x800];
    uint16_t *at = &slot[(method >> 2) & 0x7FFu];

    s_gpu.unhandled_total++;
    if (*at && s_unhandled[*at - 1].method == method) {
        s_unhandled[*at - 1].count++;
        s_unhandled[*at - 1].last_param = param;
        return;
    }
    for (i = 0; i < s_unhandled_count; i++) {
        if (s_unhandled[i].method == method) {
            s_unhandled[i].count++;
            s_unhandled[i].last_param = param;
            *at = (uint16_t)(i + 1);
            return;
        }
    }
    if (s_unhandled_count < PB_EXEC_MAX_UNHANDLED) {
        *at = (uint16_t)(s_unhandled_count + 1);
        s_unhandled[s_unhandled_count].method = method;
        s_unhandled[s_unhandled_count].count = 1;
        s_unhandled[s_unhandled_count].last_param = param;
        s_unhandled_count++;
    }
}

/* Read attribute `a` of vertex `index` as floats. Only the float and the
 * normalised-byte types appear in practice; anything else returns 0 so a
 * caller sees a degenerate vertex rather than reading past the array. */
/* RECOMP_PB_BATCH_DUMP=<flip>[,<flip>...]: which frames get a per-batch dump.
 * A list, so one run can follow an animation across frames. */
/* The render-state block of the 3D class (0x300..0x3FC: alpha test, blend,
 * depth, colour mask, stencil), as last set on subchannel 0. Only read by the
 * batch dump, to say how a batch was meant to be combined with what is under
 * it. */
static uint32_t s_rs[64];
#define RS(m) s_rs[((m) - 0x300) / 4]
/* Colour output words, control and the texture shader (0x1E40-0x1E7C), for
 * captures and the batch dump. The other combiner words the dump prints are
 * the ones the draw uses, in s_gpu.rc. */
static uint32_t s_cmb_c[16];
static uint16_t s_cmb_c_known;

/* getenv is slow in the debug CRT -- it locks and copies -- and this was
 * asked on every method and every draw: the largest single cost of the GPU
 * executor in a fight (58 of 34 samples on its thread, some twice). */
/* A host whose presents are paced by the display (vsync) makes the display
 * the frame clock: this timer then only has to stop the title running away
 * when the display is not pacing (a minimised or covered window presents at
 * once). 0 returns to RECOMP_FLIP_HZ. */
static volatile LONG s_flip_hz_override;
void xbox_Nv2aSetFlipHz(int hz) { InterlockedExchange(&s_flip_hz_override, hz > 0 ? hz : 0); }

/* Executor-only, sampled by the synchronous host Present callback. The
 * request is visible here even when the miniport takes the full IRQ path. */
static uint32_t frame_interval;
static LARGE_INTEGER flip_frequency, flip_left;
static uint64_t flip_exec_ns;

/* Executor-only. Track drawing separately from the image staged at the
 * increment. A later binding (or next image's draw) cannot rename it. */
static PcFrameTag packet, batch_tag, drawing, staged;
static uint64_t next_present;
static int have_draws, completed, requested;
static int packet_indirect, batch_indirect, have_indirect_draws;
/* Fields of the current image that two of its draws claimed with different
 * values. No later draw can bring one of them back. JOIN_STEP stands for
 * WHOLE against INTERMEDIATE. */
enum { JOIN_STEP = 1u << 30, JOIN_TARGETS = 4 };
static uint32_t disputed;
/* How the draws of a worker joined into images. The executor counts in one and
 * leaves a copy with each image, which is what the host may read. */
static struct JoinCounts {
    uint64_t draws, neutral, unmarked, split, images, silent, partial, other;
    uint64_t disputed[6];               /* images: phase, sequence, update, shot, views, step */
    struct { uint32_t w, h; uint64_t n; } target[JOIN_TARGETS]; /* of the neutral draws */
} joined, joined_seen;
static int lost_tag;                    /* a draw of the current image named nothing */
/* One state clock, independent of the periodic legacy stall counters.
 * Exclude the synchronous host presentation itself. Only the measured time
 * from command publication to owner wake moves from idle to late. */
static PcFrameCost frame_cost;
static uint64_t state_start, late;
static unsigned cost_state;
static int clock_failed;

void nv2a_pb_cost_late(uint64_t ns)
{
    late += ns;
}

static void flush_progress(void);

void nv2a_pb_cost_state(unsigned state)
{
    if (state == cost_state) return;
    /* Both the frame-end and idle service paths leave NONE after the
     * synchronous host present returns. Keep log I/O outside its deadline. */
    if (cost_state == PC_EXEC_NONE) flush_progress();
    uint64_t now = pc_commands_now();
    if (now == PC_FRAME_NS_UNKNOWN || now < state_start) clock_failed = 1;
    if (!clock_failed) {
        uint64_t delta = now - state_start;
        switch (cost_state) {
        case PC_EXEC_BUSY: frame_cost.busy_ns += delta; break;
        case PC_EXEC_IDLE:
            if (late > delta) late = delta;
            frame_cost.idle_ns += delta - late;
            frame_cost.wake_late_ns += late;
            late = 0;
            break;
        case PC_EXEC_DISPLAY: frame_cost.stall_ns += delta; break;
        case PC_EXEC_SOFTWARE: frame_cost.software_ns += delta; break;
        }
    }
    state_start = now;
    cost_state = state;
}

/* Only summaries leave the process. Each trace row covers a view/pass/actor
 * in one update, never a list of vertex or palette contents. */
enum { TRACE_ROWS = 48, TRACE_FRAMES = 9, COST_GROUPS = 128, BUSY_BINS = 401 };
typedef struct {
    PcFrameTag tag;
    uint32_t x, y, w, h, draws, accepted, rejected, masked, alias, stale;
    uint32_t first_const, last_const, mesh_revision, vertices, reasons;
} TraceRow;
typedef struct {
    TraceRow rows[TRACE_ROWS];
    uint64_t id;
    unsigned used;
} TraceFrame;
typedef struct {
    PcFrameTag tag;
    uint64_t first, last, n, peak, peak_id, bins[BUSY_BINS], sum[PB_COUNTERS];
} CostGroup;
static CostGroup groups[COST_GROUPS], totals;
enum { COST_SLOW = 16 };
typedef struct {
    PcFrameTag tag;
    uint64_t gap, count[PB_COUNTERS];
} SlowFrame;
static SlowFrame slow[COST_SLOW];
static uint64_t slow_count, last_present;

static void remember_gap(const PcFrameTag *tag, PcReplay *r)
{
    /* Callback-to-callback includes the previous host presentation. Keep
     * the longest gaps paired with this specific frame's exclusive spans. */
    uint64_t previous = last_present;
    last_present = state_start;
    if (!previous || state_start == PC_FRAME_NS_UNKNOWN || state_start <= previous ||
        state_start - previous <= 20000000) return;
    ++slow_count;
    unsigned slot = 0;
    for (unsigned i = 1; i < COST_SLOW; ++i)
        if (slow[i].gap < slow[slot].gap) slot = i;
    if (slow[slot].gap >= state_start - previous) return;
    slow[slot].gap = state_start - previous;
    slow[slot].tag = *tag;
    memcpy(slow[slot].count, r->count, sizeof r->count);
}
/* What made some replay images worth keeping, the least telling one first.
 * LEFT: an actor is no longer drawn in a view, which its visibility test or
 * the end of the shot also does. FAILED: draws were refused, or the image is
 * empty. RETURNED: an actor left a view and came back after a few images. */
enum { LOST_NONE, LOST_LEFT, LOST_FAILED, LOST_RETURNED, LOST_KINDS, LOST_GAP = 6 };
typedef struct {
    TraceFrame frames[TRACE_FRAMES];
    uint64_t trigger;
    unsigned count, next, kind;
} TraceRing;
static TraceRing trace, kept;           /* running, and the images around the last best trigger */
static TraceFrame trace_frame;
static unsigned after_trigger;          /* images still to add before keeping them */
static uint64_t lost_kinds[LOST_KINDS], group_lost;
static unsigned n_groups;
static uint64_t last_summary;
static atomic_int cost_owner;
enum { COST_FREE, COST_ADDING, COST_CLOSED };
static uint32_t previous_revision;
static int rejected_reason;
static uint32_t attempted_vertices;
static uint32_t mesh_program_hash(void)
{
#ifdef XBOXRECOMP_VISUAL_EXPORT
    if (pc_vk_match_stats(NULL)) {
        uint32_t hash;
        pc_match_vertex_info(&hash,NULL);
        return hash;
    }
#endif
    return nv2a_vsh_program_hash();
}

static int mesh_vertex_run(const float in[16][4],NvVshOutput *out)
{
#ifdef XBOXRECOMP_VISUAL_EXPORT
    if (pc_vk_match_stats(NULL)) return pc_match_vertex_run(in,out);
#endif
    return nv2a_vsh_run_ready(in,out);
}

#include "nv2a_interp_probe.inc"
#include "nv2a_between.inc"

static void observe_batch(PcReplay *r, uint64_t accepted, uint64_t meshes, uint64_t masked, uint64_t alias,
                          uint64_t stale, uint32_t revision)
{
    int drawn = r->count[PB_MESH] + r->count[PB_SCREEN] != accepted;
    int suppressed = r->count[PB_NO_WRITE] != masked;
    if (!drawn && !suppressed) ++r->count[rejected_reason];
    if (batch_tag.phase != PC_TAG_PHASE_REPLAY) return;
    unsigned i;
    for (i = 0; i < trace_frame.used; ++i) {
        TraceRow *row = &trace_frame.rows[i];
        const PcFrameTag *t = &row->tag;
        if (t->actor == batch_tag.actor && t->view == batch_tag.view && t->pass == batch_tag.pass &&
            t->shot == batch_tag.shot && t->sequence == batch_tag.sequence &&
            t->update == batch_tag.update && t->valid == batch_tag.valid && t->flags == batch_tag.flags &&
            row->x == s_gpu.clip_x && row->y == s_gpu.clip_y &&
            row->w == s_gpu.clip_w && row->h == s_gpu.clip_h) break;
    }
    if (i == TRACE_ROWS) {
        ++r->count[PB_TRACE_LOST];
        return;
    }
    TraceRow *row = &trace_frame.rows[i];
    if (i == trace_frame.used) {
        ++trace_frame.used;
        *row = (TraceRow){.tag=batch_tag, .first_const=revision, .x=s_gpu.clip_x, .y=s_gpu.clip_y,
                          .w=s_gpu.clip_w, .h=s_gpu.clip_h};
    }
    ++row->draws;
    row->vertices += attempted_vertices;
    row->accepted += drawn;
    row->masked += suppressed;
    if (!drawn && !suppressed) {
        ++row->rejected;
        row->reasons |= 1u << rejected_reason;
    }
    row->alias += (uint32_t)(r->count[PB_ALIAS_FAILED] - alias);
    row->stale += (uint32_t)(r->count[PB_SHADOW_MISMATCH] - stale);
    nv2a_vsh_constants(&row->last_const);
    if (drawn && r->count[PB_MESH] != meshes) row->mesh_revision = r->revision;
}

/* The n-th image before the current one. */
static const TraceFrame *past(unsigned n)
{
    return &trace.frames[(trace.next + TRACE_FRAMES - n) % TRACE_FRAMES];
}

/* b is the next image of the same shot. */
static int follows(const TraceFrame *a, const TraceFrame *b)
{
    if (!a->used || !b->used) return 0;
    const PcFrameTag *t = &a->rows[0].tag, *u = &b->rows[0].tag;
    return t->shot == u->shot && t->sequence == u->sequence && t->update + 1 == u->update &&
           !(u->flags & PC_TAG_DISCONTINUITY);
}

/* The main view is in every image. The insets open and close together with the
 * number of views, and one that closed has lost nobody. */
static int same_view(const TraceFrame *a, const TraceFrame *b, uint32_t view)
{
    const PcFrameTag *t = &a->rows[0].tag, *u = &b->rows[0].tag;
    return !view || (t->view_count == u->view_count && !((t->valid ^ u->valid) & PC_TAG_HAS_VIEW_COUNT));
}

static int actor_row(const TraceRow *row)
{
    const uint32_t bits = PC_TAG_HAS_ACTOR | PC_TAG_HAS_VIEW;
    return row->accepted && (row->tag.valid & bits) == bits;
}

static int draws_actor(const TraceFrame *f, const PcFrameTag *tag)
{
    for (unsigned i = 0; i < f->used; ++i) {
        const PcFrameTag *t = &f->rows[i].tag;
        if (actor_row(&f->rows[i]) && t->actor == tag->actor && t->view == tag->view &&
            t->pass == tag->pass) return 1;
    }
    return 0;
}

static int actor_left(const TraceFrame *previous)
{
    if (!follows(previous, &trace_frame)) return 0;
    for (unsigned i = 0; i < previous->used; ++i) {
        const PcFrameTag *tag = &previous->rows[i].tag;
        if (actor_row(&previous->rows[i]) && same_view(previous, &trace_frame, tag->view) &&
            !draws_actor(&trace_frame, tag)) return 1;
    }
    return 0;
}

/* For how many images an actor of this one was gone, or 0. */
static unsigned actor_returned(void)
{
    for (unsigned i = 0; i < trace_frame.used; ++i) {
        const PcFrameTag *tag = &trace_frame.rows[i].tag;
        if (!actor_row(&trace_frame.rows[i])) continue;
        const TraceFrame *next = &trace_frame;
        for (unsigned n = 1; n <= trace.count && n <= LOST_GAP + 1; ++n) {
            const TraceFrame *f = past(n);
            if (!follows(f, next) || !same_view(f, next, tag->view)) break;
            if (draws_actor(f, tag)) {
                if (n > 1) return n - 1;
                break;
            }
            next = f;
        }
    }
    return 0;
}

/* The ring never stops. A trigger keeps a copy of it, and a later one of the
 * same kind or a more telling one takes its place, so that what every replay
 * does cannot use up the only copy before the fault. */
static void remember_trace(const PcFrameTag *tag, const PcReplay *r)
{
    if (!trace_frame.used && tag->phase != PC_TAG_PHASE_REPLAY) return;
    const TraceFrame *previous = past(1);
    const unsigned gone = actor_returned();
    unsigned kind = LOST_NONE;
    if (gone) kind = LOST_RETURNED;
    else if (r->count[PB_ALIAS_FAILED] || r->count[PB_SHADOW_MISMATCH] ||
             r->count[PB_ROUTE] || r->count[PB_BACKEND] ||
             (trace.count && previous->used && !trace_frame.used)) kind = LOST_FAILED;
    else if (trace.count && actor_left(previous)) kind = LOST_LEFT;
    ++lost_kinds[kind];
    trace_frame.id = tag->present_id;
    trace.frames[trace.next] = trace_frame;
    trace.next = (trace.next + 1) % TRACE_FRAMES;
    if (trace.count < TRACE_FRAMES) ++trace.count;
    if (kind && kind >= kept.kind && (!after_trigger || kind > trace.kind)) {
        trace.trigger = tag->present_id;
        trace.kind = kind;
        /* Leave room for the last image that still had the actor. */
        after_trigger = TRACE_FRAMES - 2 - gone;
        if (after_trigger > TRACE_FRAMES / 2) after_trigger = TRACE_FRAMES / 2;
    } else if (after_trigger && !--after_trigger) kept = trace;
    trace_frame.used = 0;
}

static void add_cost(CostGroup *g, const PcFrameTag *tag, const PcReplay *r)
{
    if (!g->n) g->first = tag->present_id;
    g->last = tag->present_id;
    ++g->n;
    for (unsigned i = 0; i < PB_COUNTERS; ++i) g->sum[i] += r->count[i];
    if (r->count[PB_UNKNOWN_CLOCK]) return;
    uint64_t busy = r->count[PB_BUSY_NS];
    uint64_t bin = (busy + 249999) / 250000;
    ++g->bins[bin < BUSY_BINS ? bin : BUSY_BINS - 1];
    if (busy > g->peak) {
        g->peak = busy;
        g->peak_id = tag->present_id;
    }
}

static void print_cost(const char *kind, const CostGroup *g)
{
    if (!g->n) return;
    static const char *const names[PB_COUNTERS] = {
        [PB_ATTEMPTS]="attempts",
        [PB_VERTICES]="vertices",
        [PB_MESH]="mesh",
        [PB_SCREEN]="screen",
        [PB_GPU_VERTICES]="gpu_vertices",
        [PB_EMPTY]="empty",
        [PB_ROUTE]="route",
        [PB_ALIAS_DROP]="alias_drop",
        [PB_NO_WRITE]="no_write",
        [PB_BACKEND]="backend",
        [PB_SHORT_BATCH]="short_batch",
        [PB_CPU_FALLBACK]="cpu_fallback",
        [PB_GUEST_FAILED]="guest_failed",
        [PB_CLEARS]="clears",
        [PB_EPOCHS]="epochs",
        [PB_ALIAS_PROBES]="alias_probes",
        [PB_ALIAS_OK]="alias_ok",
        [PB_ALIAS_FAILED]="alias_failed",
        [PB_ALIAS_SAVED]="alias_saved",
        [PB_GATHER_VERTICES]="gather_vertices",
        [PB_GATHER_BYTES]="gather_bytes",
        [PB_GATHER_SAMPLES]="gather_samples",
        [PB_GATHER_NS]="gather_ns",
        [PB_CONST_STEPS]="const_steps",
        [PB_CONST_CHANGES]="const_changes",
        [PB_MESH_REVISIONS]="mesh_revisions",
        [PB_EPOCH_HIT]="epoch_hit",
        [PB_HIT_BYTES]="hit_bytes",
        [PB_MISS_COLD]="miss_cold",
        [PB_MISS_OFF]="miss_off",
        [PB_MISS_INDEXED]="miss_indexed",
        [PB_MISS_FORCE]="miss_force",
        [PB_MISS_SMALL]="miss_small",
        [PB_MISS_ALLOCATION]="miss_allocation",
        [PB_MISS_EPOCH]="miss_epoch",
        [PB_MISS_SOURCE]="miss_source",
        [PB_MISS_REUSED]="miss_reused",
        [PB_MISS_COMPLETED]="miss_completed",
        [PB_COMPARE_BYTES]="compare_bytes",
        [PB_UPDATE_BYTES]="update_bytes",
        [PB_CHANGED_LEVELS]="changed_levels",
        [PB_PARTIAL_UNKNOWN]="partial_unknown",
        [PB_UPDATE_FAILED]="update_failed",
        [PB_SHADOW_CHECKS]="shadow_checks",
        [PB_SHADOW_BYTES]="shadow_bytes",
        [PB_SHADOW_MISMATCH]="shadow_mismatch",
        [PB_SHADOW_SKIPPED]="shadow_skipped",
        [PB_TRACE_LOST]="trace_lost",
        [PB_UNKNOWN_CLOCK]="unknown_clock",
        [PB_BUSY_NS]="busy_ns",
        [PB_IDLE_NS]="idle_ns",
        [PB_STALL_NS]="stall_ns",
        [PB_SOFTWARE_NS]="software_ns",
        [PB_WAKE_LATE_NS]="wake_late_ns",
        [PB_INDIRECT_PACKETS]="indirect_packets",
        [PB_INDIRECT_DRAWS]="indirect_draws",
    };
    uint64_t goal = ((g->n - g->sum[PB_UNKNOWN_CLOCK]) * 95 + 99) / 100;
    unsigned bin = 0;
    while (bin < BUSY_BINS - 1 && goal > g->bins[bin]) goal -= g->bins[bin++];
    char fields[2048];
    size_t used = 0;
    for (unsigned i = 0; i < PB_COUNTERS; ++i) {
        int n = snprintf(fields + used, sizeof fields - used, " %s=%llu", names[i],
                         (unsigned long long)g->sum[i]);
        if (n < 0 || (size_t)n >= sizeof fields - used) break;
        used += (size_t)n;
    }
    fields[used] = 0;
    const PcFrameTag *t = &g->tag;
    fprintf(stderr, "[REPLAY-COST] pb=%s generation=%u image=%u leg=%u sequence=%u phase=%u views=%u interval=%u"
            " first=%llu last=%llu n=%llu busy_p95_ms=%.2f busy_max_ns=%llu peak_id=%llu%s\n",
            kind,t->generation,t->image,t->leg,t->sequence,t->phase,t->view_count,t->interval,
            (unsigned long long)g->first,(unsigned long long)g->last,(unsigned long long)g->n,
            !goal ? -1.0 : bin == BUSY_BINS-1 ? -2.0 : bin * .25,
            (unsigned long long)g->peak,(unsigned long long)g->peak_id,fields);
}

static const CostGroup *pending_progress;

static void flush_progress(void)
{
    if (pending_progress) {
        print_cost("progress", pending_progress);
        pending_progress = NULL;
    }
    probe_flush();
}

static void finish_cost(const PcFrameTag *tag)
{
    PcReplay *r = pgraph_replay_counters();
    uint32_t revision;
    nv2a_vsh_constants(&revision);
    r->count[PB_CONST_STEPS] = (uint32_t)(revision - previous_revision);
    previous_revision = revision;
    static uint64_t previous_changes;
    uint64_t changes = nv2a_vsh_constant_changes();
    r->count[PB_CONST_CHANGES] = changes - previous_changes;
    previous_changes = changes;
    if (frame_cost.busy_ns == PC_FRAME_NS_UNKNOWN) ++r->count[PB_UNKNOWN_CLOCK];
    else {
        r->count[PB_BUSY_NS] = frame_cost.busy_ns;
        r->count[PB_IDLE_NS] = frame_cost.idle_ns;
        r->count[PB_STALL_NS] = frame_cost.stall_ns;
        r->count[PB_SOFTWARE_NS] = frame_cost.software_ns;
        r->count[PB_WAKE_LATE_NS] = frame_cost.wake_late_ns;
    }
    /* Ordinary worker handoff bypasses executor shutdown. The host may seal
     * the completed summaries here. Neither side holds this across I/O. */
    int expected = COST_FREE;
    if (!atomic_compare_exchange_strong(&cost_owner, &expected, COST_ADDING)) return;
    if (!totals.n) pc_frame_tag_init(&totals.tag);
    add_cost(&totals, tag, r);
    joined_seen = joined;
    unsigned i;
    for (i = 0; i < n_groups; ++i) {
        PcFrameTag *key = &groups[i].tag;
        if (key->sequence == tag->sequence && key->phase == tag->phase &&
            key->view_count == tag->view_count && key->interval == tag->interval) break;
    }
    if (i < COST_GROUPS) {
        if (i == n_groups) groups[n_groups++].tag = *tag;
        add_cost(&groups[i], tag, r);
    } else ++group_lost;
    remember_trace(tag, r);
    remember_gap(tag, r);
    probe_frame(tag);
    memset(r->count, 0, sizeof r->count);
    atomic_store(&cost_owner, COST_FREE);
    if (!last_summary) last_summary = state_start;
    if (state_start != PC_FRAME_NS_UNKNOWN && state_start >= last_summary &&
        state_start - last_summary >= UINT64_C(2000000000)) {
        last_summary = state_start;
        if (i < COST_GROUPS) pending_progress = &groups[i];
    }
}

/* neutral: draws that name their update and no phase. unmarked: neither. split:
 * primitives whose own commands disagreed. disputed: images in which two draws
 * claimed different values, by field. silent: images whose phase nobody told.
 * partial: images with unmarked draws, whose fields come from the others. */
static void join_report(const PcFrameTag *worker)
{
    char targets[JOIN_TARGETS*48] = " none";
    size_t used = 0;
    for (unsigned i = 0; i < JOIN_TARGETS && joined_seen.target[i].n; ++i) {
        int n = snprintf(targets + used, sizeof targets - used, " %ux%u:%llu", joined_seen.target[i].w,
                         joined_seen.target[i].h, (unsigned long long)joined_seen.target[i].n);
        if (n < 0 || (size_t)n >= sizeof targets - used) break;
        used += (size_t)n;
    }
    fprintf(stderr, "[REPLAY-TRACE] pb=join generation=%u image=%u leg=%u images=%llu silent=%llu draws=%llu"
            " neutral=%llu unmarked=%llu split=%llu disputed_phase=%llu disputed_sequence=%llu"
            " disputed_update=%llu disputed_shot=%llu disputed_views=%llu disputed_step=%llu"
            " neutral_targets%s other=%llu partial=%llu\n",
            worker->generation, worker->image, worker->leg,
            (unsigned long long)joined_seen.images, (unsigned long long)joined_seen.silent,
            (unsigned long long)joined_seen.draws, (unsigned long long)joined_seen.neutral,
            (unsigned long long)joined_seen.unmarked, (unsigned long long)joined_seen.split,
            (unsigned long long)joined_seen.disputed[0], (unsigned long long)joined_seen.disputed[1],
            (unsigned long long)joined_seen.disputed[2], (unsigned long long)joined_seen.disputed[3],
            (unsigned long long)joined_seen.disputed[4], (unsigned long long)joined_seen.disputed[5],
            targets, (unsigned long long)joined_seen.other, (unsigned long long)joined_seen.partial);
}

void nv2a_pb_cost_report(void)
{
    /* A terminating host cannot wait indefinitely for a stopped owner. */
    int expected;
    uint64_t start = pc_commands_now();
    do {
        expected = COST_FREE;
        if (atomic_compare_exchange_strong(&cost_owner, &expected, COST_CLOSED)) break;
        if (expected == COST_CLOSED) return;
        uint64_t now = pc_commands_now();
        if (now == PC_FRAME_NS_UNKNOWN || now - start >= 50000000) {
            fputs("[REPLAY-COST] pb=owner-busy\n",stderr);
            return;
        }
    } while (1);
    probe_report();
    for (unsigned i = 0; i < n_groups; ++i) print_cost("group", &groups[i]);
    print_cost("total", &totals);
    uint64_t refused, discarded;
    PcFrameTag worker;
    pc_frame_tag_init(&worker);
    pc_commands_mark_losses(&refused, &discarded);
    fprintf(stderr, "[REPLAY-TRACE] pb=marks generation=%u image=%u leg=%u refused=%llu discarded=%llu\n",
            worker.generation, worker.image, worker.leg,
            (unsigned long long)refused, (unsigned long long)discarded);
    join_report(&worker);
    if (!totals.n) return;
    for (unsigned i = 0; i < COST_SLOW && slow[i].gap; ++i) {
        const PcFrameTag *t = &slow[i].tag;
        const uint64_t *c = slow[i].count;
        fprintf(stderr,"[REPLAY-COST] pb=gap generation=%u image=%u leg=%u sequence=%u phase=%u views=%u"
                " present_id=%llu over20=%llu gap_ns=%llu busy_ns=%llu idle_ns=%llu stall_ns=%llu"
                " software_ns=%llu wake_late_ns=%llu attempts=%llu gather_ns=%llu compare_bytes=%llu update_bytes=%llu\n",
                t->generation,t->image,t->leg,t->sequence,t->phase,t->view_count,
                (unsigned long long)t->present_id,(unsigned long long)slow_count,(unsigned long long)slow[i].gap,
                (unsigned long long)c[PB_BUSY_NS],(unsigned long long)c[PB_IDLE_NS],
                (unsigned long long)c[PB_STALL_NS],(unsigned long long)c[PB_SOFTWARE_NS],
                (unsigned long long)c[PB_WAKE_LATE_NS],(unsigned long long)c[PB_ATTEMPTS],
                (unsigned long long)c[PB_GATHER_NS],(unsigned long long)c[PB_COMPARE_BYTES],
                (unsigned long long)c[PB_UPDATE_BYTES]);
    }
    static const char *const kinds[LOST_KINDS] = {"none", "left", "failed", "returned"};
    if (after_trigger) kept = trace;    /* ended before its last images */
    const TraceRing *ring = kept.kind ? &kept : &trace;
    fprintf(stderr,"[REPLAY-TRACE] pb=ring generation=%u image=%u leg=%u trigger=%llu frames=%u ungrouped=%llu"
            " kind=%s left=%llu failed=%llu returned=%llu\n",
            totals.tag.generation,totals.tag.image,totals.tag.leg,(unsigned long long)ring->trigger,
            ring->count,(unsigned long long)group_lost,kinds[ring->kind],
            (unsigned long long)lost_kinds[LOST_LEFT],(unsigned long long)lost_kinds[LOST_FAILED],
            (unsigned long long)lost_kinds[LOST_RETURNED]);
    /* Keep routine image handoffs short: an actor that only left is no news
     * unless the trace was asked for. Leg 3 is the validation worker. */
    const char *detail = getenv("TOPSPIN_REPLAY_TRACE");
    if (ring->kind < LOST_FAILED && !(ring->kind && detail && !strcmp(detail, "1")) &&
        totals.tag.leg != 3) return;
    for (unsigned i = 0; i < ring->count; ++i) {
        const TraceFrame *f = &ring->frames[(ring->next + TRACE_FRAMES - ring->count + i) % TRACE_FRAMES];
        for (unsigned j = 0; j < f->used; ++j) {
            const TraceRow *row = &f->rows[j];
            const PcFrameTag *t = &row->tag;
            fprintf(stderr, "[REPLAY-TRACE] pb=batch generation=%u image=%u leg=%u present_id=%llu sequence=%u"
                    " update=%u shot=%u views=%u view=%u pass=%u actor=%u valid=%x flags=%x publication=%u wrap=%u"
                    " rect=%u,%u,%u,%u attempts=%u accepted=%u rejected=%u masked=%u reasons=%x vertices=%u"
                    " alias_failed=%u stale=%u const_first=%u const_last=%u mesh_revision=%u\n",
                    t->generation,t->image,t->leg,(unsigned long long)f->id,t->sequence,t->update,t->shot,
                    t->view_count,t->view,t->pass,t->actor,t->valid,t->flags,t->publication,t->wrap,
                    row->x,row->y,row->w,row->h,row->draws,row->accepted,row->rejected,row->masked,row->reasons,
                    row->vertices,row->alias,row->stale,row->first_const,row->last_const,row->mesh_revision);
        }
    }
}
static void deliver_frame(const PcFrameTag *tag)
{
    const PcFrameCallbacks *cb = pc_frame_callbacks();
    nv2a_pb_cost_state(PC_EXEC_NONE);
    if (clock_failed)
        frame_cost = (PcFrameCost){UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX};
    pc_commands_presented(tag);
    finish_cost(tag);
    if (cb->present) cb->present(tag, &frame_cost);
    frame_cost = (PcFrameCost){0};
    late = clock_failed = 0;
}

void nv2a_pb_tag_reset(void)
{
    pc_frame_tag_init(&packet);
    packet_indirect = batch_indirect = 0;
    batch_tag = packet;
    /* A skipped partial batch must not lend its actor or phase to later
     * commands. Keep the identity of an already completed image intact. */
    if (have_draws) {
        drawing = packet;
        drawing.flags = PC_TAG_MIXED;
        disputed = UINT32_MAX;
    }
    if (!completed && staged.present_id) {
        uint64_t id = staged.present_id;
        uint32_t interval = staged.interval;
        staged = packet;
        staged.flags = PC_TAG_MIXED;
        staged.present_id = id;
        staged.interval = interval;
        staged.valid |= PC_TAG_HAS_PRESENT | (interval ? PC_TAG_HAS_INTERVAL : 0);
    }
#ifdef XBOXRECOMP_VISUAL_EXPORT
    pc_vk_tag_draws(NULL);
#endif
}

static void join_publication(PcFrameTag *a, const PcFrameTag *b)
{
    a->publication = b->publication;
    a->valid = (a->valid & ~PC_TAG_HAS_PUBLICATION) | (b->valid & PC_TAG_HAS_PUBLICATION);
    if ((a->valid & b->valid & PC_TAG_HAS_RANGE) && a->wrap == b->wrap &&
        a->packet_begin <= b->packet_begin) a->packet_end = b->packet_end;
    else {
        a->valid &= ~PC_TAG_HAS_RANGE;
        a->wrap = a->packet_begin = a->packet_end = 0;
    }
}

/* One packet or primitive. What a part of it does not say is unknown for all
 * of it, so a field in only one of them is a disagreement too. */
static void intersect_tag(PcFrameTag *a, const PcFrameTag *b)
{
#define INTERSECT(bit, field) \
    if (((a->valid ^ b->valid) & bit) || a->field != b->field) { \
        a->field = 0; a->valid &= ~bit; a->flags |= PC_TAG_MIXED; \
    }
    INTERSECT(PC_TAG_HAS_PHASE, phase)
    INTERSECT(PC_TAG_HAS_SEQUENCE, sequence)
    INTERSECT(PC_TAG_HAS_UPDATE, update)
    INTERSECT(PC_TAG_HAS_SHOT, shot)
    INTERSECT(PC_TAG_HAS_VIEW_COUNT, view_count)
    INTERSECT(PC_TAG_HAS_VIEW, view)
    INTERSECT(PC_TAG_HAS_PASS, pass)
    INTERSECT(PC_TAG_HAS_ACTOR, actor)
#undef INTERSECT
    if ((a->flags ^ b->flags) & (PC_TAG_WHOLE | PC_TAG_INTERMEDIATE))
        a->flags |= PC_TAG_MIXED;
    a->flags = ((a->flags | b->flags) & (PC_TAG_MIXED | PC_TAG_DISCONTINUITY | PC_TAG_VIEW_CUT)) |
               (a->flags & b->flags & (PC_TAG_WHOLE | PC_TAG_INTERMEDIATE | PC_TAG_VERIFIED_SCENE));
    if (a->flags & PC_TAG_MIXED) a->flags &= ~PC_TAG_VERIFIED_SCENE;
    join_publication(a, b);
}

/* One more draw of an image. The title also draws during its update, before
 * the image can tell its phase or sequence: those draws name only the update.
 * They do not deny the rest, so a field nobody has claimed yet is taken from
 * whoever claims it. Two different values leave it unknown for this image. */
static void join_image(PcFrameTag *a, const PcFrameTag *b)
{
    const uint32_t step = PC_TAG_WHOLE | PC_TAG_INTERMEDIATE;
#define JOIN(bit, field) \
    if ((b->valid & bit) && !(disputed & bit)) { \
        if (!(a->valid & bit)) { \
            a->field = b->field; a->valid |= bit; \
        } else if (a->field != b->field) { \
            a->field = 0; a->valid &= ~bit; a->flags |= PC_TAG_MIXED; disputed |= bit; \
        } \
    }
    JOIN(PC_TAG_HAS_PHASE, phase)
    JOIN(PC_TAG_HAS_SEQUENCE, sequence)
    JOIN(PC_TAG_HAS_UPDATE, update)
    JOIN(PC_TAG_HAS_SHOT, shot)
    JOIN(PC_TAG_HAS_VIEW_COUNT, view_count)
#undef JOIN
    a->flags |= b->flags & (PC_TAG_MIXED | PC_TAG_DISCONTINUITY);
    if (!(disputed & JOIN_STEP)) a->flags |= b->flags & step;
    if ((a->flags & step) == step) {
        a->flags = (a->flags & ~step) | PC_TAG_MIXED;
        disputed |= JOIN_STEP;
    }
    join_publication(a, b);
}

static void count_draw(const PcFrameTag *tag)
{
    ++joined.draws;
    joined.split += (tag->flags & PC_TAG_MIXED) != 0;
    if (tag->valid & PC_TAG_HAS_PHASE) return;
    if (!(tag->valid & PC_TAG_HAS_UPDATE)) {
        ++joined.unmarked;
        lost_tag = 1;
        return;
    }
    ++joined.neutral;
    for (unsigned i = 0; i < JOIN_TARGETS; ++i) {
        if (!joined.target[i].n) {
            joined.target[i].w = s_gpu.clip_w;
            joined.target[i].h = s_gpu.clip_h;
        } else if (joined.target[i].w != s_gpu.clip_w || joined.target[i].h != s_gpu.clip_h) continue;
        ++joined.target[i].n;
        return;
    }
    ++joined.other;
}

static void count_image(void)
{
    static const uint32_t field[] = {PC_TAG_HAS_PHASE, PC_TAG_HAS_SEQUENCE, PC_TAG_HAS_UPDATE,
                                     PC_TAG_HAS_SHOT, PC_TAG_HAS_VIEW_COUNT, JOIN_STEP};
    ++joined.images;
    joined.silent += !((drawing.valid | disputed) & PC_TAG_HAS_PHASE);
    joined.partial += lost_tag;
    lost_tag = 0;
    for (unsigned i = 0; i < sizeof field/sizeof *field; ++i)
        joined.disputed[i] += (disputed & field[i]) != 0;
}

void nv2a_pb_tag_packet(uint32_t at, uint32_t end, int continuation, int indirect)
{
    PcFrameTag t;
    /* A CALL target has no in-ring publication. Leave the return cursor
     * untouched. Never use whatever scene happened to issue that CALL. */
    packet_indirect = indirect;
    if (s_gpu.prim && !indirect) batch_indirect = 0;
    if (indirect) {
        if (!continuation) ++pgraph_replay_counters()->count[PB_INDIRECT_PACKETS];
        pc_frame_tag_init(&t);
    } else pc_commands_packet(at, end, &t);
    if (continuation) {
        PcFrameTag header = packet;
        intersect_tag(&header, &t);
        t = header;
    }
    if (!memcmp(&packet, &t, sizeof t)) return;
    packet = t;
    if (s_gpu.prim) intersect_tag(&batch_tag, &packet);
    if (between_use) between_tag(&t);
#ifdef XBOXRECOMP_VISUAL_EXPORT
    pc_vk_tag_draws(s_gpu.prim ? &batch_tag : &packet);
#endif
}

static PcFrameTag frame_identity(void)
{
    PcFrameTag tag = s_gpu.prim ? batch_tag : packet;
    if (!tag.version) pc_frame_tag_init(&tag);
    tag.valid &= ~(PC_TAG_HAS_VIEW | PC_TAG_HAS_PASS | PC_TAG_HAS_ACTOR);
    tag.view = tag.pass = tag.actor = 0;
    tag.flags &= ~PC_TAG_VERIFIED_SCENE;
    return tag;
}

static void tag_draw(void)
{
    /* Only wholly indirect batches lack a publication by construction.
     * A primitive crossing CALL/RETURN still participates in intersection. */
    if (s_gpu.prim ? batch_indirect : packet_indirect) {
        ++pgraph_replay_counters()->count[PB_INDIRECT_DRAWS];
        have_indirect_draws = 1;
        return;
    }
    PcFrameTag tag = frame_identity();
    count_draw(&tag);
    if (have_draws) join_image(&drawing, &tag);
    else {
        drawing = tag;
        disputed = 0;
    }
    have_draws = 1;
}

static void frame_stage(uint32_t stage, uint32_t detail)
{
    const PcFrameCallbacks *cb = pc_frame_callbacks();
    if (!staged.present_id) {
        if (have_indirect_draws && !have_draws) pc_frame_tag_init(&staged);
        else staged = have_draws ? drawing : frame_identity();
        staged.flags &= ~PC_TAG_VIEW_CUT;       /* of one view alone */
        staged.present_id = ++next_present;
        staged.valid |= PC_TAG_HAS_PRESENT;
    }
    if (stage == PC_FRAME_STAGE_REQUESTED) {
        uint32_t interval = (detail >> 5) & 7u;
        if (requested) {
            staged.flags |= PC_TAG_MIXED;
            if (staged.interval != interval) interval = 0;
        }
        requested = 1;
        staged.interval = interval;
        if (interval) staged.valid |= PC_TAG_HAS_INTERVAL;
        else staged.valid &= ~PC_TAG_HAS_INTERVAL;
    }
    if (stage == PC_FRAME_STAGE_COMPLETED || (!completed && stage == PC_FRAME_STAGE_STALLED)) {
        if (have_draws || have_indirect_draws) {
            /* An indirect-only frame cannot borrow the flip packet's tag. */
            if (!have_draws) pc_frame_tag_init(&drawing);
            else count_image();
            drawing.present_id = staged.present_id;
            drawing.interval = staged.interval;
            drawing.valid |= staged.valid & (PC_TAG_HAS_PRESENT | PC_TAG_HAS_INTERVAL);
            drawing.flags |= staged.flags & PC_TAG_MIXED;
            staged = drawing;
            staged.flags &= ~PC_TAG_VIEW_CUT;
        }
        if (completed) staged.flags |= PC_TAG_MIXED;
        staged.flip = s_gpu.flips;
        staged.valid |= PC_TAG_HAS_FLIP;
        completed = 1;
        have_draws = have_indirect_draws = 0;
    }
    if (stage == PC_FRAME_STAGE_STALLED) nv2a_pb_cost_state(PC_EXEC_DISPLAY);
    if (stage == PC_FRAME_STAGE_RELEASED) nv2a_pb_cost_state(PC_EXEC_BUSY);
    if (cb->stage) cb->stage(&staged, stage, detail, pc_commands_now());
}

static void before_host_present(void)
{
    deliver_frame(&staged);
}

/* Optional entry for the host's idle movie path, which bypasses FLIP_STALL.
 * No guest commands, inferred interval or borrowed in-progress identity. */
void nv2a_pb_idle_present(void)
{
    PcFrameTag tag;
    pc_frame_tag_init(&tag);
    tag.present_id = ++next_present;
    tag.flip = s_gpu.flips;
    tag.valid |= PC_TAG_HAS_PRESENT | PC_TAG_HAS_FLIP;
    const PcFrameCallbacks *cb = pc_frame_callbacks();
    if (cb->stage) cb->stage(&tag, PC_FRAME_STAGE_RELEASED, 0, pc_commands_now());
    deliver_frame(&tag);
}

static void flip_wait_enter(void)
{
    LARGE_INTEGER now;
    flip_exec_ns = 0;
    if (!flip_frequency.QuadPart) QueryPerformanceFrequency(&flip_frequency);
    if (flip_left.QuadPart && flip_frequency.QuadPart && QueryPerformanceCounter(&now))
        flip_exec_ns = (uint64_t)((now.QuadPart - flip_left.QuadPart) *
                                  (1e9 / flip_frequency.QuadPart));
}

uint32_t nv2a_pb_frame_timing(uint64_t *exec_ns)
{
    *exec_ns = flip_exec_ns;
    uint32_t interval = frame_interval;
    frame_interval = 0;
    return interval;
}

static void flip_pace(void)
{
    static int env_hz = -1;
    int hz;
    static LARGE_INTEGER freq, next;
    LARGE_INTEGER now;
    LONGLONG period;

    if (env_hz < 0) {
        const char *e = getenv("RECOMP_FLIP_HZ");
        env_hz = e && *e ? atoi(e) : 60;
        QueryPerformanceFrequency(&freq);
    }
    hz = env_hz;
    if (hz > 0 && s_flip_hz_override)
        hz = (int)s_flip_hz_override;
    if (hz <= 0)
        return;
    period = freq.QuadPart / hz;
    QueryPerformanceCounter(&now);
    if (next.QuadPart && now.QuadPart < next.QuadPart) {
        LONGLONG left_ms = (next.QuadPart - now.QuadPart) * 1000 / freq.QuadPart;
#if defined(_WIN32)
        if (left_ms > 2)
            Sleep((DWORD)(left_ms - 1));
#else
        /* Sleep to within 0.3 ms of the deadline and spin only for that: the old 1 to 2 ms of
         * spinning was a core at full tilt for a tenth of every frame, on a chip whose
         * power the GPU shares. */
        if (left_ms >= 1) {
            LONGLONG left_ns = (next.QuadPart - now.QuadPart) * 1000000000LL / freq.QuadPart - 300000;
            if (left_ns > 0) {
                struct timespec ts = { (time_t)(left_ns / 1000000000LL), (long)(left_ns % 1000000000LL) };
                nanosleep(&ts, NULL);
            }
        }
#endif
        do {
            QueryPerformanceCounter(&now);
        } while (now.QuadPart < next.QuadPart);
    }
    /* From the later of the deadline and now: a late frame does not buy the
     * next ones a burst to catch up. */
    next.QuadPart = (now.QuadPart > next.QuadPart + period ? now.QuadPart : next.QuadPart) + period;
}

static int pb_exec_verbose(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("RECOMP_PB_EXEC_VERBOSE") != NULL;
    return on;
}

/* Only nv2a_pb_exec_report consumes the position sample. Match the explicit
 * probes in nv2a_trace_requested even when normal progress logging is quiet. */
static int vertex_report_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0) {
        enabled = pb_exec_verbose() || !runtime_quiet_enabled() ||
            getenv("RECOMP_NV2A_TRACE") || getenv("RECOMP_PB_SCAN") ||
            getenv("RECOMP_PB_REPORT_MS") || getenv("RECOMP_PEEK") ||
            getenv("RECOMP_PEEK_CHAIN") || getenv("RECOMP_FIND_NAN") ||
            getenv("RECOMP_FIND_QUAD") || getenv("RECOMP_TEX_STATE") ||
            getenv("RECOMP_PB_UNHANDLED_ALL");
    }
    return enabled;
}

static uint32_t s_dump_requested;
/* SET_POINT_SIZE (0x043C), in pixels: the register is 6.3 fixed point. */
static float s_point_size = 1.0f;
/* The batch being collected came by DRAW_ARRAYS (for the batch dump). */
static int s_draw_arrays;

static int batch_dump_flip(uint32_t flip)
{
    static uint32_t flips[16];
    static int n = -1;
    int i;
    if (n < 0) {
        const char *s = getenv("RECOMP_PB_BATCH_DUMP");
        n = 0;
        while (s && *s && n < 16) {
            char *end;
            flips[n++] = (uint32_t)strtoul(s, &end, 0);
            s = (*end == ',') ? end + 1 : "";
        }
    }
    for (i = 0; i < n; i++)
        if (flips[i] == flip)
            return 1;
    return s_dump_requested && flip == s_dump_requested;
}

/* RECOMP_PB_BATCH_DUMP=shot: dump the frame after each back-buffer capture
 * (the host calls this when it takes one), so a capture aimed by time has its
 * batches beside it even though frame numbers differ from run to run. */
void nv2a_pb_request_dump_next(void)
{
    static int on = -1;
    if (on < 0) {
        const char *s = getenv("RECOMP_PB_BATCH_DUMP");
        on = s && !strcmp(s, "shot");
    }
    if (on) {
        s_dump_requested = s_gpu.flips + 1;
        fprintf(stderr, "  [BATCH] dumping flip %u (after a capture)\n", s_dump_requested);
    }
}

/* Bounded command-state history for a post-Present diagnostic. Own work:
 * djultra64. No vertex execution, GPU readback or printing while recording. */
#define PB_HISTORY_CAPACITY 2048u
enum { PB_HISTORY_TARGET=1,PB_HISTORY_CLEAR,PB_HISTORY_DRAW,PB_HISTORY_PRESENT };
typedef struct {
    uint64_t sequence;
    uint32_t kind,flip,draw,method,param,routed;
    uint32_t color,zeta,format,pitch,zeta_pitch,clip_x,clip_y,clip_w,clip_h;
    uint32_t primitive,indices,transform,clear,zclear;
    uint32_t clear_rect_h,clear_rect_v,clear_rect_known;
    uint32_t fog_enable,fog_mode,fog_color,fog_gen;float fog_param[2];
    uint32_t blend,src,dst,equation,mask,depth,zfunc,zwrite,stencil,sfunc,atest,afunc,aref;
    Texture textures[4];
    uint32_t texture_control[4],cull,cull_face,front_face;
    /* Diagnostic snapshot belongs to this draw, not the later dump. djultra64. */
    uint32_t vsh_hash, vsh_constant_version;
    float viewport_scale[4], viewport_offset[4];
    Nv2aCombiner combiner;
} PbHistoryRecord;
static PbHistoryRecord *s_history;
static uint64_t s_history_sequence,s_history_frame_start;
static int history_on(void)
{
    static int enabled=-1;
    if(enabled<0) {
        const char*e=getenv("RECOMP_PB_HISTORY");
        enabled=e && *e && strcmp(e,"0");
        if(enabled) {
            s_history=calloc(PB_HISTORY_CAPACITY,sizeof *s_history);
            if(!s_history) {enabled=0;fputs("[PB-HISTORY] allocation failed; disabled\n",stderr);}
        }
    }
    return enabled;
}
static void history_record(uint32_t kind,uint32_t method,uint32_t param,int routed)
{
    if(!history_on())return;
    uint64_t seq=s_history_sequence++;
    PbHistoryRecord*r=&s_history[seq%PB_HISTORY_CAPACITY];
    r->sequence=seq;r->kind=kind;r->flip=s_gpu.flips;r->draw=s_gpu.draws+((kind==PB_HISTORY_DRAW && routed)?1u:0u);
    r->method=method;r->param=param;r->routed=(uint32_t)routed;
    r->color=dma_resolve(s_gpu.color_offset);r->zeta=dma_resolve(s_gpu.zeta_offset);
    r->format=s_gpu.format;r->pitch=s_gpu.pitch;r->zeta_pitch=s_gpu.zeta_pitch;
    r->clip_x=s_gpu.clip_x;r->clip_y=s_gpu.clip_y;r->clip_w=s_gpu.clip_w;r->clip_h=s_gpu.clip_h;
    r->primitive=s_gpu.prim;r->indices=s_gpu.idx_count;r->transform=s_gpu.xf_mode;
    r->clear=s_gpu.clear_color;r->zclear=s_gpu.zstencil_clear;
    r->clear_rect_h=s_gpu.clear_rect_h;r->clear_rect_v=s_gpu.clear_rect_v;r->clear_rect_known=s_gpu.clear_rect_known;
    r->fog_enable=s_gpu.fog_enable;r->fog_mode=s_gpu.fog_mode;r->fog_color=s_gpu.fog_color;r->fog_gen=s_gpu.fog_gen;memcpy(r->fog_param,s_gpu.fog_param,sizeof r->fog_param);
    r->blend=s_gpu.blend_enable;r->src=s_gpu.blend_sfactor;r->dst=s_gpu.blend_dfactor;
    r->equation=s_gpu.blend_equation;r->mask=s_gpu.color_mask;
    r->depth=s_gpu.depth_test;r->zfunc=s_gpu.depth_func;r->zwrite=s_gpu.depth_mask;
    r->stencil=RS(0x32C);r->sfunc=RS(0x364);r->atest=s_gpu.alpha_test;
    r->afunc=s_gpu.alpha_func;r->aref=s_gpu.alpha_ref;
    memcpy(r->textures,s_gpu.texs,sizeof r->textures);
    memcpy(r->texture_control,s_gpu.texture_control,sizeof r->texture_control);
    r->cull=RS(0x308);r->cull_face=RS(0x39C);r->front_face=RS(0x3A0);
    r->combiner=s_gpu.rc;
    if(kind==PB_HISTORY_DRAW) {
        const float *constants=nv2a_vsh_constants(&r->vsh_constant_version);
        r->vsh_hash=mesh_program_hash();
        memcpy(r->viewport_scale,constants+58*4,sizeof r->viewport_scale);
        memcpy(r->viewport_offset,constants+59*4,sizeof r->viewport_offset);
    }
}
/* Call synchronously inside the host's post-Present callback. The frame's
 * boundary advances only AFTER that callback returns, so this includes the
 * commands of the image just observed, not the following GPU frame. */
void nv2a_pb_dump_present_history(uint64_t host_frame,uint64_t elapsed_ns)
{
    if(!history_on())return;
    uint64_t end=s_history_sequence;
    uint64_t earliest=end>PB_HISTORY_CAPACITY?end-PB_HISTORY_CAPACITY:0;
    uint64_t begin=s_history_frame_start>earliest?s_history_frame_start:earliest;
    uint64_t lost=begin-s_history_frame_start;
    fprintf(stderr,"[PB-HISTORY] begin host_frame=%llu elapsed_ns=%llu gpu_flip=%u sequence=%llu..%llu capacity=%u record_bytes=%zu lost=%llu\n",
        (unsigned long long)host_frame,(unsigned long long)elapsed_ns,s_gpu.flips,
        (unsigned long long)begin,(unsigned long long)end,PB_HISTORY_CAPACITY,sizeof *s_history,(unsigned long long)lost);
    static const char*names[]={"INVALID","TARGET","CLEAR","DRAW","PRESENT"};
    for(uint64_t seq=begin;seq<end;seq++) {
        const PbHistoryRecord*r=&s_history[seq%PB_HISTORY_CAPACITY];
        fprintf(stderr,"[PB-HISTORY] seq=%llu gpu_flip=%u draw=%u kind=%s method=%04X param=%08X routed=%u color=%08X zeta=%08X format=%08X pitch=%u/%u clip=%ux%u+%u+%u prim=%u n=%u xf=%u clear=%08X zclear=%08X\n",
            (unsigned long long)r->sequence,r->flip,r->draw,names[r->kind],r->method,r->param,r->routed,
            r->color,r->zeta,r->format,r->pitch,r->zeta_pitch,r->clip_w,r->clip_h,r->clip_x,r->clip_y,
            r->primitive,r->indices,r->transform,r->clear,r->zclear);
        if(r->kind==PB_HISTORY_CLEAR)
            fprintf(stderr,"[PB-HISTORY] clearrect seq=%llu horizontal=%08X vertical=%08X known=%u\n",
                (unsigned long long)seq,r->clear_rect_h,r->clear_rect_v,r->clear_rect_known);
        if(r->kind!=PB_HISTORY_DRAW)continue;
        fprintf(stderr,"[PB-HISTORY] fog seq=%llu enable=%u mode=%X color_abgr=%08X params=%a,%a gen=%u\n",(unsigned long long)seq,r->fog_enable,r->fog_mode,r->fog_color,(double)r->fog_param[0],(double)r->fog_param[1],r->fog_gen);
        fprintf(stderr,"[PB-HISTORY] viewport seq=%llu vsh_hash=%08X constant_version=%u c58=%a,%a,%a,%a c59=%a,%a,%a,%a\n",
            (unsigned long long)seq,r->vsh_hash,r->vsh_constant_version,
            (double)r->viewport_scale[0],(double)r->viewport_scale[1],(double)r->viewport_scale[2],(double)r->viewport_scale[3],
            (double)r->viewport_offset[0],(double)r->viewport_offset[1],(double)r->viewport_offset[2],(double)r->viewport_offset[3]);
        const Nv2aCombiner*c=&r->combiner;
        fprintf(stderr,"[PB-HISTORY] state seq=%llu blend=%u %X/%X eq=%X mask=%08X depth=%u func=%X write=%u stencil=%u func=%X atest=%u func=%X ref=%X combiner=%08X stages=%05X final=%08X/%08X constants=%08X/%08X cull=%u face=%X front=%X\n",
            (unsigned long long)seq,r->blend,r->src,r->dst,r->equation,r->mask,r->depth,r->zfunc,r->zwrite,
            r->stencil,r->sfunc,r->atest,r->afunc,r->aref,c->control,c->stage_program,c->final0,c->final1,c->final_c0,c->final_c1,r->cull,r->cull_face,r->front_face);
        for(unsigned st=0;st<4;st++) {
            const Texture*t=&r->textures[st];
            fprintf(stderr,"[PB-HISTORY] tex seq=%llu stage=%u addr=%08X format=%02X size=%ux%u pitch=%u valid=%u disabled=%d levels=%u filter=%08X control=%08X min_lod=%u max_lod=%u address=%X/%X cube=%d\n",
                (unsigned long long)seq,st,t->offset,t->color,t->width,t->height,t->pitch,t->valid,t->disabled,t->levels,t->filter,r->texture_control[st],(r->texture_control[st]>>18)&0xfffu,(r->texture_control[st]>>6)&0xfffu,t->addr_u,t->addr_v,t->cube);
        }
        for(unsigned st=0;st<(c->control&255u)&&st<8;st++)
            fprintf(stderr,"[PB-HISTORY] cmb seq=%llu stage=%u icw=%08X/%08X ocw=%08X/%08X c=%08X/%08X\n",
                (unsigned long long)seq,st,c->color_icw[st],c->alpha_icw[st],c->color_ocw[st],c->alpha_ocw[st],c->factor0[st],c->factor1[st]);
    }
    fprintf(stderr,"[PB-HISTORY] end host_frame=%llu gpu_flip=%u lost=%llu\n",
        (unsigned long long)host_frame,s_gpu.flips,(unsigned long long)lost);
}
static void history_present_complete(void)
{
    if(history_on())s_history_frame_start=s_history_sequence;
}

static int fetch_attr(const VertexAttr *a, uint32_t index, float out[4])
{
    const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
    const uint8_t *p;

    out[0] = out[1] = out[2] = 0.0f;
    out[3] = 1.0f;
    if (!a->size || !a->stride)
        return 0;
    if (s_gpu.inline_active) {
        /* The batch arrived as INLINE_ARRAY, so `offset` is a byte offset into
         * the buffered payload rather than a guest address -- and 0 is a legal
         * one there, which is why the offset test is on the other side of this
         * branch. */
        size_t at = (size_t)a->offset + (size_t)index * a->stride;
        size_t bytes = pc_vertex_bytes(a);
        size_t available = (size_t)s_gpu.inline_count * 4;
        if (!bytes || at > available || bytes > available - at)
            return 0;
        p = (const uint8_t *)s_gpu.inline_buf + at;
    } else {
        /* The low window or the contiguous one, nothing else. The attribute
         * pointer is the title's, taken from a push buffer, and one stale
         * pointer (seen once, 0xBD104F57, a minute after START on Def Jam's
         * title) otherwise takes the whole process down from the GPU thread.
         * A vertex that cannot be read is absent, like one with no array. */
        uint64_t va = (uint64_t)a->offset + (uint64_t)index * a->stride;
        if (!a->offset
         || !((va >= 0x1000u && va + 16 <= 0x04000000u)
           || (va >= 0x80000000u && va + 16 <= 0x84000000u))) {
            static int warned;
            if (a->offset && !warned) {
                warned = 1;
                fprintf(stderr, "  [GPU] vertex attribute outside guest memory: offset "
                                "0x%08X index %u stride %u; reading it as absent\n",
                        a->offset, index, a->stride);
            }
            return 0;
        }
        p = mem + va;
    }

    return pc_vertex_element(a->type, a->size < 4 ? a->size : 4, p, out);
}

/* One texel, in the title's own format.
 *
 * The codes are the NV097 colour field, which is the Xbox D3DFMT_ enum --
 * src/d3d/d3d8_xbox.h is the table, and it is the table to check against
 * rather than recollection: 0x1E is LIN_X8R8G8B8 and not, as this first read
 * it, a byte-reversed BGRA. Getting that one wrong turned an opaque black
 * render target into a screen of pure blue, which is the kind of wrong that
 * looks like content.
 *
 * Only the linear (LIN_) formats are read. A swizzled texture stores its
 * texels in Morton order rather than in rows, so reading one as if it had a
 * pitch does not give a slightly wrong colour, it gives a different image --
 * and inventing that image is exactly what this is not for. An unsupported
 * format samples nothing and the caller keeps the vertex colour, which is
 * visibly wrong rather than quietly wrong.
 *
 * ponytail: nearest texel, no filtering, whatever SET_TEXTURE_FILTER asked
 * for. Bilinear when a title's output actually depends on it.
 */
/* Off the edge of the texture, the way the title asked for.
 *
 * Refusing to sample instead is not neutral: it hands the caller back the
 * vertex colour, so a pass whose coordinates reach the last texel by half a
 * texel gets a bright line down the edge of the screen. The dashboard's
 * resolve does exactly that -- its last column and last row, 1119 pixels of
 * white on a black frame, from a rounding step at the boundary.
 */
static uint32_t wrap_coord(uint32_t c, uint32_t size, uint32_t mode)
{
    /* Coordinates are signed: a bilinear tap one texel left of or above
     * texel 0 is -1, which must wrap to the far edge or clamp to 0 -- as an
     * unsigned value it clamped to the far edge instead. */
    int32_t sc = (int32_t)c, n = (int32_t)size;
    if (!size)
        return 0;
    if (mode == 1)                         /* wrap */
        return (uint32_t)(((sc % n) + n) % n);
    return sc < 0 ? 0u : (sc >= n ? size - 1 : c);   /* clamp, and the rest */
}

static uint32_t expand(uint32_t v, uint32_t bits)
{
    return d3d8_expand_channel(v, bits);
}

/* The linear format that decodes the same texels as a swizzled one.
 *
 * Swizzling changes where a texel lives, not what it says: A8R8G8B8 (0x06) and
 * LIN_A8R8G8B8 (0x12) are the same four bytes in the same order. So the whole
 * difference is the address calculation, and one of those lets every format
 * below serve both. Pairs read off the table in d3d8_xbox.h rather than
 * recalled -- the comment above this one is about getting exactly that wrong. */
static uint32_t linear_twin(uint32_t fmt)
{
    switch (fmt) {
    case 0x00: return 0x13;                /* L8        -> LIN_L8        */
    case 0x02: return 0x10;                /* A1R5G5B5  -> LIN_A1R5G5B5  */
    case 0x03: return 0x1C;                /* X1R5G5B5  -> LIN_X1R5G5B5  */
    case 0x04: return 0x1D;                /* A4R4G4B4  -> LIN_A4R4G4B4  */
    case 0x05: return 0x11;                /* R5G6B5    -> LIN_R5G6B5    */
    case 0x06: return 0x12;                /* A8R8G8B8  -> LIN_A8R8G8B8  */
    case 0x07: return 0x1E;                /* X8R8G8B8  -> LIN_X8R8G8B8  */
    case 0x19: return 0x1F;                /* A8        -> LIN_A8        */
    default:   return fmt;                 /* already linear, or unhandled */
    }
}

/* Sample texel (u, v) of stage texture `t`; `face` offsets a cube map. */
static int sample_tex(const Texture *t, uint32_t face_offset,
                      uint32_t u, uint32_t v, uint32_t *argb)
{
    const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
    const uint8_t *p;
    uint32_t fmt, base = t->offset + face_offset;

    if (!t->valid)
        return 0;
    u = wrap_coord(u, t->width,  t->addr_u);
    v = wrap_coord(v, t->height, t->addr_v);

    fmt = t->color;
    if (d3d8_format_dxt_block_bytes(fmt)) {
        /* Decoded blocks, direct-mapped by address. Every texel of a DXT
         * texture decodes its whole 4x4 block, and bilinear reads four
         * neighbours that nearly always share one -- this was a tenth of
         * the executor's time. Keyed on the block's bytes as well as its
         * address, so a texture rewritten in place (a render target reused,
         * a streamed mip) never returns stale texels.
         * ponytail: single-threaded executor, so a plain static table. */
        static NV_TLS struct { uintptr_t key; uint32_t fmt; uint64_t raw[2];
                        uint32_t px[16]; } cache[4096];
        uint32_t bb = d3d8_format_dxt_block_bytes(fmt);
        uint32_t bx = u >> 2, by = v >> 2, bw = (t->width + 3) >> 2;
        const uint8_t *blk = mem + base + ((size_t)by * bw + bx) * bb;
        uintptr_t key = (uintptr_t)blk;
        size_t slot = ((key / bb) ^ (key >> 16)) & 4095;
        uint64_t raw[2] = {0, 0};
        memcpy(raw, blk, bb);
        if (cache[slot].key != key || cache[slot].fmt != fmt
            || cache[slot].raw[0] != raw[0] || cache[slot].raw[1] != raw[1]) {
            uint32_t i;
            for (i = 0; i < 16; i++)
                d3d8_dxt_decode_texel(mem + base, fmt, bx * 4 + (i & 3),
                                      by * 4 + (i >> 2), t->width,
                                      &cache[slot].px[i]);
            cache[slot].key = key;
            cache[slot].fmt = fmt;
            cache[slot].raw[0] = raw[0];
            cache[slot].raw[1] = raw[1];
        }
        *argb = cache[slot].px[(v & 3) * 4 + (u & 3)];
        return 1;
    }
    if (d3d8_format_is_swizzled(fmt)) {
        /* Morton order: a texel's index is interleaved from x and y instead of
         * v*pitch + u, so index from the base of the image. The switch below
         * casts to each format's own width, which makes that index a texel
         * index for every one of them. */
        fmt = linear_twin(fmt);
        p = mem + base;
        u = swizzle_offset(u, v, t->width, t->height);
    } else {
        p = mem + base + (size_t)v * t->pitch;
    }

    switch (fmt) {

    /* 32-bit, alpha-red-green-blue in the dword. */
    case 0x12:                                      /* LIN_A8R8G8B8 */
        *argb = ((const uint32_t *)p)[u];
        return 1;
    case 0x1E:                                      /* LIN_X8R8G8B8 */
        *argb = ((const uint32_t *)p)[u] | 0xFF000000u;
        return 1;

    /* 8-bit palette index, swizzled. Burnout 3 draws its logo and frontend
     * header art this way; without a case every such quad came out as the
     * unsupported-format fill, a white box where the logo should be. */
    case 0x0B:                                      /* SZ_I8_A8R8G8B8 */
        if (!t->palette)
            return 0;
        *argb = ((const uint32_t *)(mem + t->palette))[p[u]];
        return 1;

    /* 32-bit, other channel orders. The name gives the byte order from the
     * top of the dword down, so each is a permutation of the same four. */
    case 0x3F: {                                    /* LIN_A8B8G8R8 */
        uint32_t t = ((const uint32_t *)p)[u];
        *argb = (t & 0xFF00FF00u) | ((t & 0xFF) << 16) | ((t >> 16) & 0xFF);
        return 1;
    }
    case 0x40: {                                    /* LIN_B8G8R8A8 */
        uint32_t t = ((const uint32_t *)p)[u];
        *argb = ((t & 0xFFu) << 24)                 /* A, from the bottom */
              | (((t >>  8) & 0xFFu) << 16)         /* R */
              | (((t >> 16) & 0xFFu) <<  8)         /* G */
              |  ((t >> 24) & 0xFFu);               /* B, from the top */
        return 1;
    }
    case 0x41: {                                    /* LIN_R8G8B8A8 */
        uint32_t t = ((const uint32_t *)p)[u];
        *argb = ((t & 0xFFu) << 24) | (t >> 8);
        return 1;
    }

    /* 16-bit. */
    case 0x10: {                                    /* LIN_A1R5G5B5 */
        uint32_t t = ((const uint16_t *)p)[u];
        *argb = ((t & 0x8000u) ? 0xFF000000u : 0u)
              | (expand((t >> 10) & 0x1F, 5) << 16)
              | (expand((t >>  5) & 0x1F, 5) <<  8)
              |  expand( t        & 0x1F, 5);
        return 1;
    }
    case 0x1C: {                                    /* LIN_X1R5G5B5 */
        uint32_t t = ((const uint16_t *)p)[u];
        *argb = 0xFF000000u
              | (expand((t >> 10) & 0x1F, 5) << 16)
              | (expand((t >>  5) & 0x1F, 5) <<  8)
              |  expand( t        & 0x1F, 5);
        return 1;
    }
    case 0x11: {                                    /* LIN_R5G6B5 */
        uint32_t t = ((const uint16_t *)p)[u];
        *argb = 0xFF000000u
              | (expand((t >> 11) & 0x1F, 5) << 16)
              | (expand((t >>  5) & 0x3F, 6) <<  8)
              |  expand( t        & 0x1F, 5);
        return 1;
    }
    case 0x1D: {                                    /* LIN_A4R4G4B4 */
        uint32_t t = ((const uint16_t *)p)[u];
        *argb = (expand((t >> 12) & 0x0F, 4) << 24)
              | (expand((t >>  8) & 0x0F, 4) << 16)
              | (expand((t >>  4) & 0x0F, 4) <<  8)
              |  expand( t        & 0x0F, 4);
        return 1;
    }

    /* 8-bit. */
    case 0x13: {                                    /* LIN_L8 */
        uint32_t t = p[u];
        *argb = 0xFF000000u | (t << 16) | (t << 8) | t;
        return 1;
    }
    case 0x1F:                                      /* LIN_A8 */
        *argb = ((uint32_t)p[u] << 24) | 0x00FFFFFFu;
        return 1;

    /* 4:2:2 packed YUV, two texels per four bytes.
     *
     * This is how a title hands over a decoded video frame, and without it
     * the frame falls through to `default` -- which returns 0, so the caller
     * paints the quad's vertex colour and the movie is a flat rectangle.
     *
     * The chroma pair is shared between an even texel and the one after it,
     * so the group is found by masking the bottom bit of the index. BT.601,
     * the same coefficients the D3D8 upload path converts with, so the two
     * paths agree rather than each having its own idea of the colour. */
    case 0x24:                                      /* LC_CR8YB8CB8YA8, YUY2 */
    case 0x25: {                                    /* LC_YB8CR8YA8CB8, UYVY */
        uint32_t yoff = (fmt == 0x24) ? 0u : 1u;
        const uint8_t *g = p + (size_t)(u & ~1u) * 2;
        int c  = (int)g[(u & 1u) ? 2 + yoff : yoff] - 16;
        int cu = (int)g[1 - yoff] - 128;
        int cv = (int)g[3 - yoff] - 128;
        int r = (298 * c + 409 * cv + 128) >> 8;
        int gg = (298 * c - 100 * cu - 208 * cv + 128) >> 8;
        int b = (298 * c + 516 * cu + 128) >> 8;
        if (r < 0) r = 0;
        if (r > 255) r = 255;
        if (gg < 0) gg = 0;
        if (gg > 255) gg = 255;
        if (b < 0) b = 0;
        if (b > 255) b = 255;
        *argb = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)gg << 8)
              | (uint32_t)b;
        return 1;
    }

    default:
        return 0;
    }
}

/* Attribute 3 is diffuse colour in every NV2A layout that sets one. Absent it,
 * white -- a visible wrong colour beats an invisible correct one during
 * bring-up. */
/* Which attribute carries the colour.
 *
 * Slot 3 is diffuse by convention and titles that follow it are read straight
 * from there. Half-Life 2 does not: its vertex is position, colour, texcoord
 * at stride 24, and the colour arrives in slot 5. So fall back to the format
 * rather than the slot number -- D3DCOLOR is the one attribute type that is
 * only ever a colour, which makes it a stronger signal than the convention. */
static const VertexAttr *color_attr(void)
{
    uint32_t a;

    if (s_gpu.attr[3].offset && s_gpu.attr[3].stride)
        return &s_gpu.attr[3];
    for (a = 0; a < NV_VERTEX_ATTRS; a++)
        if (s_gpu.attr[a].type == 0 && s_gpu.attr[a].size == 4
                && s_gpu.attr[a].offset && s_gpu.attr[a].stride)
            return &s_gpu.attr[a];
    return &s_gpu.attr[3];
}

/* Prefer the declared stage 0 UV slot. Packed vertex streams can keep a
 * single pair of floats in a different attribute alongside position and colour. */
static const VertexAttr *texcoord_attr(void)
{
    uint32_t a;

    if (s_gpu.attr[9].offset && s_gpu.attr[9].stride)
        return &s_gpu.attr[9];
    for (a = 0; a < NV_VERTEX_ATTRS; a++)
        if (s_gpu.attr[a].type == 2 && s_gpu.attr[a].size == 2
                && s_gpu.attr[a].offset && s_gpu.attr[a].stride)
            return &s_gpu.attr[a];
    return &s_gpu.attr[9];
}

/* Texel coordinates, whichever convention the title used.
 *
 * The two are not interchangeable and the format decides which is in force: a
 * swizzled texture is addressed in [0,1], a linear one in texels. Both are
 * scaled to texels here so that everything downstream -- the barycentric
 * interpolation and the sampler -- works in one unit.
 *
 * This mattered the moment swizzled formats became samplable. Normalised
 * coordinates truncated to a texel index land on texel 0 for any coordinate
 * below 1.0, so a whole quad sampled a single texel and came out flat: the
 * background painted one near-black colour, which looks like a texture that
 * decoded wrong rather than one that was never indexed. */
static int fetch_texcoord(uint32_t index, float out[2])
{
    float t[4];

    if (!fetch_attr(texcoord_attr(), index, t))
        return 0;
    out[0] = t[0];
    out[1] = t[1];
    if (tex_size_from_format(s_gpu.texs[0].color)) {
        out[0] *= (float)s_gpu.texs[0].width;
        out[1] *= (float)s_gpu.texs[0].height;
    }
    return 1;
}

static uint32_t vertex_color(uint32_t index)
{
    float c[4];

    if (!fetch_attr(color_attr(), index, c))
        return 0xFFFFFFFFu;
    return ((uint32_t)(c[3] * 255.0f) << 24)
         | ((uint32_t)(c[0] * 255.0f) << 16)
         | ((uint32_t)(c[1] * 255.0f) <<  8)
         |  (uint32_t)(c[2] * 255.0f);
}

static int s_ftrace;            /* frame trace: 0 idle, 2 tracing, 3 done */
/* Bytes one texel of a (non-DXT) format takes, for cube-face strides. */
static uint32_t tex_texel_bytes(uint32_t fmt)
{
    switch (fmt) {
    case 0x00: case 0x01: case 0x0B: case 0x13: case 0x19: case 0x1F:
        return 1;
    case 0x02: case 0x03: case 0x04: case 0x05: case 0x10: case 0x11:
    case 0x1C: case 0x1D:
        return 2;
    default:
        return 4;
    }
}

/* Bytes between cube faces: one face with all its mip levels, rounded up to
 * the NV2A's 128-byte face alignment (xemu texture.c). */
static uint32_t tex_face_stride(const Texture *t)
{
    uint32_t w = t->width, h = t->height, lv, total = 0;
    uint32_t block = d3d8_format_dxt_block_bytes(t->color);
    uint32_t levels = t->levels ? t->levels : 1;

    if (!tex_size_from_format(t->color))
        return (t->pitch * t->height + 127u) & ~127u;
    for (lv = 0; lv < levels; lv++) {
        uint32_t lw = (w >> lv) ? (w >> lv) : 1, lh = (h >> lv) ? (h >> lv) : 1;
        total += block ? ((lw + 3) / 4) * ((lh + 3) / 4) * block
                       : lw * lh * tex_texel_bytes(t->color);
    }
    return (total + 127u) & ~127u;
}

/* RECOMP_FRAME_TRACE=<flag file>: once the file exists, log every batch of
 * the next whole frame (flip to flip) -- where it drew, with what texture,
 * blend and depth state, and how many pixels it actually wrote. "The frame
 * is black" has many causes and this is what tells them apart. */

static void frame_trace_flip(void)
{
    static const char *flag = (const char *)-1;
    if (flag == (const char *)-1)
        flag = getenv("RECOMP_FRAME_TRACE");
    if (!flag)
        return;
    if (s_ftrace == 3) {
        /* Deleting the flag file re-arms the trace for the next time it
         * appears, so one run can trace several moments. */
        FILE *f = fopen(flag, "rb");
        if (f)
            fclose(f);
        else
            s_ftrace = 0;
        return;
    }
    if (s_ftrace == 2) {
        s_ftrace = 3;
        fprintf(stderr, "[FTRACE] end of frame\n");
        return;
    }
    if (s_ftrace == 0) {
        FILE *f = fopen(flag, "rb");
        if (!f)
            return;
        fclose(f);
        s_ftrace = 2;
        fprintf(stderr, "[FTRACE] frame begins (flip %u)\n", s_gpu.flips);
    }
}

/* Every level read by the PC sampler must fit in the same mapped memory
 * window. This includes a linear row's padding and both inputs of a P8 draw. */
static int ready_source_span(uint32_t base,uint64_t bytes)
{
    if (!bytes) return 0;
    if (base>=0x10000u && base<0x04000000u) return bytes<=0x04000000u-base;
    if (base>=0x80000000u && base<0x84000000u) return bytes<=0x84000000u-base;
    return 0;
}

/* RECOMP_PB_SURFACE_TRACE records offscreen targets and later reads. */
static uint32_t s_surf_addr[32];
static unsigned s_surf_draws[32], s_surf_n;
static int surf_trace_on(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("RECOMP_PB_SURFACE_TRACE") != NULL;
    return on;
}
static void surf_note_target(uint32_t addr)
{
    unsigned i;
    for (i = 0; i < s_surf_n; i++)
        if (s_surf_addr[i] == addr) {
            unsigned draws = ++s_surf_draws[i];
            if ((draws & (draws - 1)) == 0 && draws >= 64
                    && surf_trace_on())
                fprintf(stderr, "  [SURF] colour surface 0x%08X selected %u times%c",
                        addr, draws, 10);
            return;
        }
    if (s_surf_n < 32) {
        s_surf_addr[s_surf_n] = addr;
        s_surf_draws[s_surf_n++] = 1;
        if (surf_trace_on())
            fprintf(stderr, "  [SURF] new colour surface 0x%08X (pitch %u, clip %ux%u, format 0x%X)%c",
                addr, s_gpu.pitch, s_gpu.clip_w, s_gpu.clip_h, s_gpu.format, 10);
    }
}
/* Keep dynamic render targets out of static texture replacement. */
static int surf_holds_texture(uint32_t tex_addr)
{
    unsigned i;
    for (i = 0; i < s_surf_n; i++) {
        uint32_t a = s_surf_addr[i] & 0x0FFFFFFFu, t = tex_addr & 0x0FFFFFFFu;
        if (t >= a && t < a + 0x200000u && s_surf_draws[i] > 1)
            return 1;
    }
    return 0;
}

static void surf_note_texture(uint32_t tex_addr, uint32_t w, uint32_t h, uint32_t fmt)
{
    static uint32_t told[32];
    static unsigned told_n;
    unsigned i, k;
    for (i = 0; i < s_surf_n; i++) {
        uint32_t a = s_surf_addr[i] & 0x0FFFFFFFu, t = tex_addr & 0x0FFFFFFFu;
        if (t < a || t >= a + 0x200000u)
            continue;
        for (k = 0; k < told_n; k++)
            if (told[k] == tex_addr)
                return;
        if (told_n < 32)
            told[told_n++] = tex_addr;
        fprintf(stderr, "  [SURF] texture 0x%08X (%ux%u, format 0x%X) lies in colour surface 0x%08X%c",
                tex_addr, w, h, fmt, s_surf_addr[i], 10);
        return;
    }
}

static int pack_sample(void *user, uint32_t x, uint32_t y, uint32_t *argb)
{
    return sample_tex((const Texture *)user, 0, x, y, argb);
}

static int try_texture_pack(const Texture *t, const uint8_t *mem)
{
    RecompTextureSource source={0};
    uint32_t block=d3d8_format_dxt_block_bytes(t->color), bpp=d3d8_format_bpp(t->color)/8;
    uint64_t bytes;
    if (!texture_pack_active() || !t->valid || t->cube || surf_holds_texture(t->offset) ||
        !t->width || !t->height || t->width>4096 || t->height>4096) return 0;
    /* Static colour formats only. Video/YUV and depth formats retain their live path. */
    if (!block && t->color!=0x06 && t->color!=0x07 && t->color!=0x0b && t->color!=0x12 && t->color!=0x1e) return 0;
    source.address=t->offset; source.format=t->color; source.width=t->width; source.height=t->height;
    source.row_texels=linear_row_texels(t); source.data=mem+t->offset;
    if (block) bytes=(uint64_t)((t->width+3)/4)*((t->height+3)/4)*block;
    else if (tex_size_from_format(t->color)) bytes=(uint64_t)t->width*t->height*bpp;
    else {
        source.stride=t->pitch; source.row_bytes=t->width*bpp; source.rows=t->height;
        if (source.stride<source.row_bytes) return 0;
        bytes=(uint64_t)(t->height-1)*t->pitch+source.row_bytes;
    }
    if (!ready_source_span(t->offset,bytes)) return 0;
    source.bytes=(uint32_t)bytes;
    if (t->color==0x0b) {
        source.palette=mem+t->palette; source.palette_entries=t->palette_len;
        if (!t->palette || !t->palette_len || t->palette_len>256) return 0;
    }
    return pgraph_d3d11_try_texture_pack(&source,pack_sample,(void *)t);
}

static int s_texture_alias_failed;
static int s_capture_stage0_alias; /* confirmed dimensions before diagnostic readback */
/* Retain only the original, addressable chain. Live render-target aliases
 * and texture packs are resolved before this helper is used. Cube/P8/linear
 * layouts keep their existing paths. Own compatibility work: djultra64. */
static uint32_t ready_texture_levels(const Texture *t)
{
    uint32_t block=d3d8_format_dxt_block_bytes(t->color);
    if(!t->width||!t->height||t->width>4096||t->height>4096)return 0;
    if(t->color==NV097_TEXFMT_SZ_I8_A8R8G8B8)
        return ready_source_span(t->offset,(uint64_t)t->width*t->height);
    uint32_t bpp=d3d8_format_bpp(t->color)/8;
    if(!block&&!d3d8_format_is_swizzled(t->color))
        return ready_source_span(t->offset,(uint64_t)linear_row_texels(t)*t->height*bpp);
    if(!block&&!bpp)return 1;
    uint32_t largest=t->width>t->height?t->width:t->height,max_levels=1;
    while(largest>1){largest>>=1;max_levels++;}
    uint32_t levels=t->levels?t->levels:1;
    if(levels>max_levels)levels=max_levels;
    /* MAX_LOD_CLAMP is the integer field in NV097_TEXTURE_CONTROL0[17:6]. */
    unsigned stage=(unsigned)(t-s_gpu.texs);
    uint32_t max_lod=(s_gpu.texture_control[stage]>>6)&0xfffu;
    if(levels>max_lod+1)levels=max_lod+1;
    uint64_t total=0;
    for(uint32_t level=0;level<levels;level++){
        uint32_t w=t->width>>level,h=t->height>>level;
        if(!w)w=1;if(!h)h=1;
        uint64_t bytes=block?(uint64_t)((w+3)/4)*((h+3)/4)*block:(uint64_t)w*h*bpp;
        if(!ready_source_span(t->offset,total+bytes))return level;
        total+=bytes;
    }
    return levels;
}
/* The decoder owns this counter. Never infer content stability from an
 * address alone. Limit sharing to original block-compressed assets in one
 * command run. Direct CPU uploads, movies, palette expansion and render
 * targets have separate producers and always take their normal paths. */
static uint64_t texture_epoch = 1;
void nv2a_pb_texture_boundary(void)
{
    ++pgraph_replay_counters()->count[PB_EPOCHS];
    if (texture_epoch) ++texture_epoch; /* wrap permanently disables reuse */
}

static uint64_t guest_texture_epoch(const Texture *t)
{
    static int enabled = -1;
    if (enabled < 0) {
        const char *option = getenv("RECOMP_TEXTURE_EPOCH");
        const char *submit = getenv("TOPSPIN_NATIVE_SUBMIT");
        enabled = (!option || strcmp(option,"0")) && (!submit || *submit != '0') &&
                  !getenv("RECOMP_FENCE_ON_SUBMIT") && !getenv("RECOMP_PB_NO_STALL");
    }
    if (!enabled || !d3d8_format_dxt_block_bytes(t->color)) return 0;

    /* A release can also become visible later, at any 256-header pump
     * (nv2a_pb_segment.inc), at GET publication, or on the way into a
     * software stall/flip. Split even when a pump had no pending work. */
    extern volatile uint32_t g_pb_words;
    static uint32_t pump, ticket;
    static uint64_t progress;
    const uint32_t batch = g_pb_words >> 8, published = pc_commands_ticket();
    if (!published) return 0; /* no native notifications yet, or ticket wrap */
    const uint64_t acknowledged = xbox_Nv2aProgressEpoch();
    if (batch != pump || ticket != published || progress != acknowledged) {
        nv2a_pb_texture_boundary();
        pump = batch;
        ticket = published;
        progress = acknowledged;
    }
    return texture_epoch;
}

static void bind_texture_ready(const Texture *t)
{
    const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
    uint32_t w = t->width, h = t->height;
    uint32_t *argb=NULL;

    /* A packed Z24S8 alias requires the original single-level pitch, and
     * the host attachment only models fixed point depth. */
    uint32_t alias_pitch=t->levels<=1 && !(s_gpu.control0&NV097_SET_CONTROL0_Z_FORMAT)?t->pitch:0;
    PcAliasProbe probe={0};
    int alias=t->cube?0:pgraph_probe_texture(t->offset,w,h,t->color,alias_pitch,&probe);
    if(t==&s_gpu.texs[0])s_capture_stage0_alias=alias==1;
    if(alias) { if(alias<0)s_texture_alias_failed=1; return; }
    if(t->cube){
        /* Never replace six directional faces by a2D alias or first face.
         * Face stride uses original FORMAT levels, before sample LOD clamp. */
        uint32_t levels=ready_texture_levels(t),stride=tex_face_stride(t);
        uint64_t end=(uint64_t)t->offset+(uint64_t)stride*6;
        if(!levels||w!=h||!w||(w&(w-1))||t->color==NV097_TEXFMT_SZ_I8_A8R8G8B8
           ||(!d3d8_format_dxt_block_bytes(t->color)&&!d3d8_format_is_swizzled(t->color))
           ||!((t->offset>=0x10000u&&end<=0x04000000ull)
                ||(t->offset>=0x80000000u&&end<=0x84000000ull))
           ||!pgraph_d3d11_set_cube_texture_ready(t->offset,mem+t->offset,w,t->color,levels,stride))
            pgraph_d3d11_set_texture_ready(0,NULL,0,0,0);
        return;
    }
    if (t->color==NV097_TEXFMT_SZ_I8_A8R8G8B8 &&
        (!ready_source_span(t->offset,(uint64_t)w*h) ||
         (t->palette && (!t->palette_len || t->palette_len>256 ||
                         !ready_source_span(t->palette,(uint64_t)t->palette_len*4))))) {
        pgraph_d3d11_set_texture_ready(0,NULL,0,0,0);
        return;
    }
    if (try_texture_pack(t,mem)) return;

    if (surf_trace_on())
        surf_note_texture(t->offset, w, h, t->color);
    {
        /* RECOMP_TEX_FORMATS=1: the first texture of each format, once. */
        static int on = -1;
        static uint8_t seen_fmt[256];
        if (on < 0)
            on = getenv("RECOMP_TEX_FORMATS") != NULL;
        if (on && !seen_fmt[t->color & 0xFF]) {
            seen_fmt[t->color & 0xFF] = 1;
            fprintf(stderr, "  [TEXFMT] format 0x%02X first at 0x%08X, %ux%u, pitch %u, palette 0x%08X (%u)%c",
                    t->color, t->offset, w, h, t->pitch, t->palette,
                    t->palette_len, 10);
        }
        /* And every distinct linear texture (first 64), with its pitch: a
         * linear texture's rows are pitch bytes apart, not width * bpp. */
        if (on && !tex_size_from_format(t->color)) {
            static uint32_t lin_seen[64];
            static int lin_n;
            int k;
            for (k = 0; k < lin_n && lin_seen[k] != t->offset; k++)
                ;
            if (k == lin_n && lin_n < 64) {
                lin_seen[lin_n++] = t->offset;
                fprintf(stderr, "  [TEXFMT] linear 0x%02X at 0x%08X, %ux%u, pitch %u, row texels %u%c",
                        t->color, t->offset, w, h, t->pitch,
                        linear_row_texels(t), 10);
            }
        }
    }
    if (t->color != NV097_TEXFMT_SZ_I8_A8R8G8B8 || !t->palette
            || !w || !h || w > 4096 || h > 4096) {
        uint32_t levels=ready_texture_levels(t);
        if(!levels){pgraph_d3d11_set_texture_ready(0,NULL,0,0,0);return;}
        /* Only original DXT sources can have a nonzero command epoch.
         * Changing row width, pitch, routing or allocation forces a recheck. */
        pgraph_bind_probed_texture(t->offset,mem+t->offset,linear_row_texels(t),
                                   h,t->color,levels,guest_texture_epoch(t),&probe);
        return;
    }

    if (!pgraph_d3d11_set_indexed_texture_ready(t->offset,mem+t->offset,w,h,
            t->palette,mem+t->palette,t->palette_len,&argb) || !argb) return;
    {
        /* RECOMP_PAL_DUMP=<texture address>[~<mask>],<file>: the ARGB this path
         * made of that palettised texture, as a BMP -- what is uploaded,
         * rewritten each time it is expanded again, so the file is its latest
         * state. With a mask, every texture whose address matches under it
         * goes to <file>-<address>.bmp. */
        static int configured = -1, done;
        static char path[600];
        static uint32_t want, mask;
        if (configured < 0) {
            const char *e = getenv("RECOMP_PAL_DUMP");
            const char *comma = e ? strchr(e, ',') : NULL;
            configured = comma != NULL && strlen(comma + 1) < sizeof path;
            if (configured) {
                char *end;
                want = (uint32_t)strtoul(e, &end, 0);
                mask = *end == '~' ? (uint32_t)strtoul(end + 1, NULL, 0) : 0xFFFFFFFFu;
                snprintf(path, sizeof path, "%s", comma + 1);
            }
        }
        if (configured && (t->offset & mask) == (want & mask)) {
            char name[sizeof path + sizeof "-00000000.bmp" - 1];
            FILE *f;
            if (mask == 0xFFFFFFFFu)
                snprintf(name, sizeof name, "%s", path);
            else
                snprintf(name, sizeof name, "%s-%08X.bmp", path, t->offset);
            f = fopen(name, "wb");
            if (f) {
                uint8_t hdr[54];
                uint32_t filesz = 54 + w * h * 4, x, y;
                memset(hdr, 0, sizeof hdr);
                hdr[0] = 'B'; hdr[1] = 'M';
                memcpy(hdr + 2, &filesz, 4);
                hdr[10] = 54; hdr[14] = 40;
                memcpy(hdr + 18, &w, 4);
                memcpy(hdr + 22, &h, 4);
                hdr[26] = 1; hdr[28] = 32;
                fwrite(hdr, 1, sizeof hdr, f);
                for (y = h; y-- > 0;)
                    for (x = 0; x < w; x++)
                        fwrite(&argb[y * w + x], 4, 1, f);
                fclose(f);
                if (done++ < 8)
                    fprintf(stderr, "  [PAL] wrote 0x%08X (%ux%u, palette 0x%08X) to %s%c",
                            t->offset, w, h, t->palette, name, 10);
            }
        }
    }
    free(argb);
    {
        static uint32_t expanded;
        if (++expanded % 1000 == 0 && !runtime_quiet_enabled())
            fprintf(stderr, "  [GPU] palettised textures expanded: %u\n", expanded);
    }
    {
        static int shown;
        if (shown++ < 8)
            fprintf(stderr, "  [GPU] palettised texture 0x%08X %ux%u expanded "
                            "through palette 0x%08X (%u entries)\n",
                    t->offset, w, h, t->palette, t->palette_len);
    }
}

/* Bind the canonical stages without mutating another stage's state. */
static void bind_extra_stages(int with_coords)
{
    int st;
    for (st = 1; st < 4; st++) {
        const Texture *t = &s_gpu.texs[st];
        if (with_coords && s_tex_set[st * 16 + 3] && t->valid) {
            pgraph_d3d11_bind_stage(st);
            bind_texture_ready(t);
            pgraph_d3d11_set_texture_address(t->addr_u, t->addr_v);
            pgraph_d3d11_set_texture_filter(t->filter);
            pgraph_d3d11_bind_stage(0);
        } else {
            pgraph_d3d11_unbind_stage(st);
        }
    }
}

/* Top Spin's fixed UI sends object-space float3 vertices and programs the
 * NV097 composite matrix with its viewport already folded in. Keep this
 * separate from program constants and from mode 1's pretransformed vertices. */
static int fixed_transform_method(uint32_t method, uint32_t param)
{
    if(method>=0x480&&method<0x4c0&&!(method&3)) {
        unsigned i=(method-0x480)/4;memcpy(&s_gpu.fog_modelview[i],&param,4);s_gpu.fog_modelview_written|=(uint16_t)(1u<<i);return 1;
    }
    if(method>=0x9d0&&method<0x9e0&&!(method&3)) {
        memcpy(&s_gpu.fog_plane[(method-0x9d0)/4],&param,4);return 1;
    }
    if (method < 0x680 || method >= 0x6C0 || (method & 3))
        return 0;
    unsigned i = (method - 0x680) / 4;
    memcpy(&s_gpu.fixed_composite[i], &param, sizeof param);
    s_gpu.fixed_composite_written |= (uint16_t)(1u << i);
    return 1;
}

static float fixed_fog_factor(uint32_t index,const float position[4]) {
    if(!s_gpu.fog_enable)return 1.f;
    float attr[4],distance=0,eye[3];
    for(unsigned row=0;row<3;row++) {
        eye[row]=position[row];
        if(s_gpu.fog_modelview_written==0xffffu) {
            const float*m=s_gpu.fog_modelview+row*4;
            eye[row]=m[0]*position[0]+m[1]*position[1]+m[2]*position[2]+m[3]*position[3];
        }
    }
    switch(s_gpu.fog_gen) {
    case 0: if(!fetch_attr(&s_gpu.attr[4],index,attr))nv2a_vsh_current(4,attr);distance=fmaxf(0,fminf(1,attr[3]));break;
    case 1:distance=sqrtf(eye[0]*eye[0]+eye[1]*eye[1]+eye[2]*eye[2]);break;
    case 2:case 3:distance=s_gpu.fog_plane[0]*eye[0]+s_gpu.fog_plane[1]*eye[1]+s_gpu.fog_plane[2]*eye[2]+s_gpu.fog_plane[3];if(s_gpu.fog_gen==3)distance=fabsf(distance);break;
    case 6:if(!fetch_attr(&s_gpu.attr[5],index,attr))nv2a_vsh_current(5,attr);distance=attr[0];break;
    }
    return d3d8_nv_fog_factor(distance,1,s_gpu.fog_mode,s_gpu.fog_param[0],s_gpu.fog_param[1]);
}

static void fixed_position_ready(const float pos[4], PgraphReadyVertex *out)
{
    float transformed[4];
    out->x = pos[0]; out->y = pos[1]; out->z = pos[2]; out->w = 1.0f;
    /* A title that supplied no complete composite retains the old screen
     * path. Program mode and passthrough mode must never consume stale fixed
     * state, even when the matrix remains programmed across mode switches. */
    if ((s_gpu.xf_mode & 3u) != 0 || s_gpu.fixed_composite_written != 0xFFFFu)
        return;
    for (unsigned row = 0; row < 4; row++) {
        const float *m = &s_gpu.fixed_composite[row * 4];
        transformed[row] = m[0] * pos[0] + m[1] * pos[1]
                         + m[2] * pos[2] + m[3] * pos[3];
    }
    /* Ready vertices carry post-divide screen positions plus clip W. The
     * receiving path handles clipping and depth normalization. */
    float inv_w = fabsf(transformed[3]) > 1e-20f ? 1.0f / transformed[3] : 1.0f;
    out->x = transformed[0] * inv_w;
    out->y = transformed[1] * inv_w;
    out->z = transformed[2] * inv_w;
    out->w = transformed[3];
}

/* One-shot title material evidence. Default off; no guest texture mutation.
 * The host readback flushes queued producer writes; diagnostic timing only.
 * Own investigation: djultra64. */
static size_t s_crowd_capture_bytes;
static int crowd_capture_file(const char *base,const char *suffix,const void *data,size_t bytes)
{
    char name[768];FILE*f;int ok;
    if(bytes>600u*1024u-s_crowd_capture_bytes)return 0;
    s_crowd_capture_bytes+=bytes;
    if(snprintf(name,sizeof name,"%s-%s",base,suffix)>=(int)sizeof name)return 0;
    f=fopen(name,"wb");if(!f)return 0;
    ok=fwrite(data,1,bytes,f)==bytes; if(fclose(f))ok=0;return ok;
}
static void crowd_capture_payload(const float *vertices,uint32_t nverts,uint32_t used,
                                  const uint16_t *indices,uint32_t nindices)
{
    static int initialized,enabled;static const char *prefix;
    static unsigned limit=1,count;static uint32_t min_flip=400,seen[4];
    const Texture*t=&s_gpu.texs[0],*lookup=&s_gpu.texs[2];
    uint32_t per=0,start,revision,version;size_t vertex_bytes;
    const Nv2aVshInstruction *program;const float *constants;
    Nv2aVshOutput *oracle=NULL;uint8_t *rgba=NULL;char *hlsl=NULL;
    char base[640],metadata[8192];size_t meta_used=0;int meta_ok=1,ok=1,readback,cpu_ok=1;
    if(!initialized){
        const char*e;char*end;unsigned long v;
        initialized=1;prefix=getenv("RECOMP_CROWD_CAPTURE_PREFIX");enabled=prefix&&*prefix;
        e=getenv("RECOMP_CROWD_CAPTURE_MAX");if(e&&*e){v=strtoul(e,&end,10);if(!*end&&v>=1&&v<=4)limit=(unsigned)v;}
        e=getenv("RECOMP_CROWD_CAPTURE_MIN_FLIP");if(e&&*e){v=strtoul(e,&end,10);if(!*end&&v<=UINT32_MAX)min_flip=(uint32_t)v;}
    }
    if(!enabled||count>=limit||s_gpu.flips<min_flip||s_gpu.rc.stage_program!=0x02621
       ||!t->valid||t->color!=0x05||t->width!=64||t->height!=128
       ||!lookup->valid||lookup->color!=0x05||lookup->width!=64||lookup->height!=16
       ||!nverts||nverts>1024||!nindices||nindices>6144)return;
    /* The existing readback ABI has no destination height argument. Only
     * read the exact resource whose 64x128 alias was validated immediately
     * before this hook, preventing a resized allocation from overrunning it. */
    if(!s_capture_stage0_alias){
        static int warned;if(!warned++){fprintf(stderr,"[CROWD-CAPTURE] no validated 64x128 GPU producer alias; capture deferred\n");}
        return;
    }
    for(unsigned i=0;i<count;i++)if(seen[i]==t->offset)return;
    seen[count]=t->offset;
    if(snprintf(base,sizeof base,"%s-%u",prefix,count)>=(int)sizeof base){count=limit;return;}
    count++;s_crowd_capture_bytes=0;
    for(unsigned i=0;i<16;i++)per+=(used>>i)&1u;if(!per)per=1;
    vertex_bytes=(size_t)nverts*per*4*sizeof(float);
    rgba=(uint8_t*)malloc(64*128*4);oracle=(Nv2aVshOutput*)calloc(nverts,sizeof *oracle);hlsl=(char*)malloc(96*1024);
    if(!rgba||!oracle||!hlsl){fprintf(stderr,"[CROWD-CAPTURE] allocation failed %s\n",base);goto done;}
    readback=pgraph_d3d11_diagnostic_readback(t->offset,rgba,64*4);
    if(readback==1)ok&=crowd_capture_file(base,"producer.rgba",rgba,64*128*4);else ok=0;
    program=nv2a_vsh_program_data(&revision,&start);constants=nv2a_vsh_constants(&version);
    ok&=crowd_capture_file(base,"program.u32",program,NV2A_VSH_SLOTS*sizeof *program);
    ok&=crowd_capture_file(base,"constants.f32",constants,NV2A_VSH_CONSTANTS*4*sizeof(float));
    ok&=crowd_capture_file(base,"vertices.f32",vertices,vertex_bytes);
    ok&=crowd_capture_file(base,"indices.u16",indices,(size_t)nindices*sizeof *indices);
    ok&=crowd_capture_file(base,"lookup.rgb565",(const uint8_t*)xbox_GetMemoryOffset()+lookup->offset,64*16*2);
    ok&=crowd_capture_file(base,"combiner.bin",&s_gpu.rc,sizeof s_gpu.rc);
    ok&=crowd_capture_file(base,"render-state.u32",s_rs,sizeof s_rs);
    ok&=crowd_capture_file(base,"texture-registers.u32",s_tex_reg,sizeof s_tex_reg);
    ok&=crowd_capture_file(base,"texture-registers-known.u8",s_tex_set,sizeof s_tex_set);
    for(uint32_t i=0;i<nverts;i++){
        float in[16][4]={{0}};unsigned o=0;
        for(unsigned a=0;a<16;a++){
            in[a][3]=1;
            if((used>>a)&1u){memcpy(in[a],vertices+(size_t)i*per*4+o,4*sizeof(float));o+=4;}
        }
        if(!(pc_vk_match_stats(NULL)?pc_match_vertex_full:nv2a_vsh_run)((const float(*)[4])in,&oracle[i]))cpu_ok=0;
    }
    ok&=crowd_capture_file(base,"cpu-outputs.f32",oracle,(size_t)nverts*sizeof *oracle);
    {uint32_t emitted_used=0;int bytes=(pc_vk_match_stats(NULL)?pc_match_vertex_shader:nv2a_vsh_emit_hlsl)(hlsl,96*1024,&emitted_used);
     if(bytes>0&&emitted_used==used)ok&=crowd_capture_file(base,"vertex.hlsl",hlsl,(size_t)bytes);else ok=0;}
#define CROWD_META(...) do { if(meta_ok) { int written=snprintf(metadata+meta_used,sizeof metadata-meta_used,__VA_ARGS__); if(written<0 || (size_t)written>=sizeof metadata-meta_used)meta_ok=0; else meta_used+=(size_t)written; } } while(0)
    {
        CROWD_META("crowd_capture_version=1\nauthor=djultra64\nflip=%u\ndraw=%u\nused=%08X\nnverts=%u\nnindices=%u\nvertex_stride_floats=%u\nprogram_hash=%08X\nprogram_start=%u\nprogram_revision=%u\nconstant_revision=%u\nproducer_readback=%d\ncpu_oracle_ok=%d\n",
          s_gpu.flips,s_gpu.draws,used,nverts,nindices,per*4,mesh_program_hash(),start,revision,version,readback,cpu_ok);
        CROWD_META("surface=%08X zeta=%08X format=%08X pitch=%u/%u clip=%u,%u,%u,%u\nxf_mode=%08X\ncombiner_control=%08X stage_program=%08X final=%08X/%08X\ndot_mapping=%08X other_stage_input=%08X control_words_known=%04X\n",
          s_gpu.color_offset,s_gpu.zeta_offset,s_gpu.format,s_gpu.pitch,s_gpu.zeta_pitch,s_gpu.clip_x,s_gpu.clip_y,s_gpu.clip_w,s_gpu.clip_h,s_gpu.xf_mode,
          s_gpu.rc.control,s_gpu.rc.stage_program,s_gpu.rc.final0,s_gpu.rc.final1,s_cmb_c[13],s_cmb_c[14],s_cmb_c_known);
        CROWD_META("alpha=%u func=%X ref=%u blend=%u func=%X/%X eq=%X constant=%08X color_mask=%08X depth=%u func=%X write=%u fog=%u mode=%X color=%08X params=%a,%a\n",
          s_gpu.alpha_test,s_gpu.alpha_func,s_gpu.alpha_ref,s_gpu.blend_enable,s_gpu.blend_sfactor,s_gpu.blend_dfactor,s_gpu.blend_equation,s_gpu.blend_color,s_gpu.color_mask,s_gpu.depth_test,s_gpu.depth_func,s_gpu.depth_mask,s_gpu.fog_enable,s_gpu.fog_mode,s_gpu.fog_color,(double)s_gpu.fog_param[0],(double)s_gpu.fog_param[1]);
        for(unsigned a=0;a<4;a++){const Texture*q=&s_gpu.texs[a];CROWD_META("texture%u=%08X size=%ux%u pitch=%u format=%02X filter=%08X address=%X/%X cube=%d levels=%u valid=%d control=%08X key=%08X key_known=%u\n",a,q->offset,q->width,q->height,q->pitch,q->color,q->filter,q->addr_u,q->addr_v,q->cube,q->levels,q->valid,s_gpu.texture_control[a],s_gpu.texture_key[a],s_gpu.texture_key_known[a]);}
        for(unsigned a=0;a<8;a++)CROWD_META("combiner%u=%08X/%08X outputs=%08X/%08X constants=%08X/%08X\n",a,s_gpu.rc.color_icw[a],s_gpu.rc.alpha_icw[a],s_gpu.rc.color_ocw[a],s_gpu.rc.alpha_ocw[a],s_gpu.rc.factor0[a],s_gpu.rc.factor1[a]);
        CROWD_META("files_ok=%d\nraw_lookup_layout=guest_swizzled_rgb565\nproducer_layout=rgba8_top_left\n",ok);if(meta_ok)ok&=crowd_capture_file(base,"state.txt",metadata,meta_used);else ok=0;
    }
#undef CROWD_META
    fprintf(stderr,"[CROWD-CAPTURE] %s flip=%u draw=%u producer=%08X lookup=%08X vertices=%u indices=%u GPUreadback=%d files=%s oracle=%d\n",base,s_gpu.flips,s_gpu.draws,t->offset,lookup->offset,nverts,nindices,readback,ok?"ok":"FAILED",cpu_ok);
done:
    free(hlsl);free(oracle);free(rgba);
}

/* Directed native720 stadium evidence. Default off; CPU oracle only, never
 * changes the draw or substitutes its outputs. Own investigation: djultra64. */
static size_t s_stadium_capture_bytes;
static size_t s_stadium_capture_budget=2u*1024u*1024u;
static int stadium_capture_file(const char *base,const char *suffix,const void *data,size_t bytes)
{
    char name[768];FILE*f;int ok;
    if(bytes>s_stadium_capture_budget-s_stadium_capture_bytes)return 0;
    s_stadium_capture_bytes+=bytes;
    if(snprintf(name,sizeof name,"%s-%s",base,suffix)>=(int)sizeof name)return 0;
    f=fopen(name,"wb");if(!f)return 0;
    ok=fwrite(data,1,bytes,f)==bytes;if(fclose(f))ok=0;return ok;
}
static void stadium_capture_payload(const float *vertices,uint32_t nverts,uint32_t used,
                                  const uint16_t *indices,uint32_t nindices)
{
    static int initialized,enabled,point_mode;static const char *prefix;
    static unsigned limit=4,count;static uint32_t min_flip=500,seen[8],capture_flip=UINT32_MAX;static float point_x=310,point_y=40;
    const Texture*t=&s_gpu.texs[0];
    uint32_t per=0,start,revision,version,point_hits=0,first_triangle=UINT32_MAX;size_t vertex_bytes;
    const Nv2aVshInstruction *program;const float *constants;
    Nv2aVshOutput *oracle=NULL;char *hlsl=NULL;
    char base[640],metadata[8192];size_t meta_used=0;int meta_ok=1,ok=1,cpu_ok=1;
    if(!initialized){
        const char*e;char*end;unsigned long v;
        initialized=1;prefix=getenv("RECOMP_STADIUM_CAPTURE_PREFIX");enabled=prefix&&*prefix;
        e=getenv("RECOMP_STADIUM_CAPTURE_MODE");point_mode=e&&!strcmp(e,"point");
        if(point_mode){limit=8;s_stadium_capture_budget=8u*1024u*1024u;point_x=490;point_y=70;}
        e=getenv("RECOMP_STADIUM_CAPTURE_POINT");if(e){float x,y;char tail;if(sscanf(e,"%f,%f%c",&x,&y,&tail)==2&&isfinite(x)&&isfinite(y)){point_x=x;point_y=y;}}
        e=getenv("RECOMP_STADIUM_CAPTURE_MIN_FLIP");if(e&&*e){v=strtoul(e,&end,10);if(!*end&&v<=UINT32_MAX)min_flip=(uint32_t)v;}
    }
    if(!enabled||count>=limit||s_gpu.flips<min_flip||(!point_mode&&s_gpu.rc.stage_program!=0x0461)
       ||(capture_flip!=UINT32_MAX&&s_gpu.flips!=capture_flip)
       ||(!point_mode&&!t->valid)||!nverts||nverts>1024||!nindices||nindices>6144)return;
    if(!point_mode&&t->offset!=0x80F96000u&&t->offset!=0x80FA9700u
       &&t->offset!=0x81029600u&&t->offset!=0x8137C880u)return;
    if(!point_mode)for(unsigned i=0;i<count;i++)if(seen[i]==t->offset)return;
    if(point_mode&&(!s_gpu.color_offset||((s_gpu.format&0xffu)!=0x28u)
       ||point_x+.5<s_gpu.clip_x||point_y+.5<s_gpu.clip_y
       ||point_x+.5>=s_gpu.clip_x+s_gpu.clip_w
       ||point_y+.5>=s_gpu.clip_y+s_gpu.clip_h))return;
    {int writes=0;if(pc_vk_match_stats(NULL))pc_match_vertex_info(NULL,&writes);else nv2a_vsh_inputs_used(&writes);if(writes)return;}
    capture_flip=s_gpu.flips;
    if(snprintf(base,sizeof base,"%s-%u",prefix,count)>=(int)sizeof base){count=limit;return;}
    for(unsigned i=0;i<16;i++)per+=(used>>i)&1u;if(!per)per=1;
    vertex_bytes=(size_t)nverts*per*4*sizeof(float);
    oracle=(Nv2aVshOutput*)calloc(nverts,sizeof *oracle);hlsl=(char*)malloc(96*1024);
    if(!oracle||!hlsl){fprintf(stderr,"[STADIUM-CAPTURE] allocation failed %s\n",base);goto done;}
    program=nv2a_vsh_program_data(&revision,&start);constants=nv2a_vsh_constants(&version);
    for(uint32_t i=0;i<nverts;i++){
        float in[16][4]={{0}};unsigned o=0;
        for(unsigned a=0;a<16;a++){
            in[a][3]=1;
            if((used>>a)&1u){memcpy(in[a],vertices+(size_t)i*per*4+o,4*sizeof(float));o+=4;}
        }
        if(!(pc_vk_match_stats(NULL)?pc_match_vertex_full:nv2a_vsh_run)((const float(*)[4])in,&oracle[i]))cpu_ok=0;
    }
    if(point_mode){
        /* Screen-space sample center. Excludes W-crossing triangles rather
         * than pretending finite projected bounds prove actual clipping. */
        const double px=(double)point_x+.5,py=(double)point_y+.5;
        const double zmax=((s_gpu.format>>4)&15u)==1u?65535.:16777215.;
        for(uint32_t i=0;i+2<nindices;i+=3){
            const float *p[3];int valid=1;
            for(unsigned j=0;j<3;j++){
                if(indices[i+j]>=nverts){valid=0;break;}
                p[j]=oracle[indices[i+j]].pos;
                for(unsigned k=0;k<4;k++)if(!isfinite(p[j][k]))valid=0;
                if(p[j][3]<=0)valid=0;
            }
            if(!valid)continue;
            double den=((double)p[1][1]-p[2][1])*((double)p[0][0]-p[2][0])
                      +((double)p[2][0]-p[1][0])*((double)p[0][1]-p[2][1]);
            if(fabs(den)<1e-12)continue;
            if(RS(0x308)){
                int front=RS(0x3A0)==0x900?den>0:den<0;
                if(RS(0x39C)==0x408||(RS(0x39C)==0x405&&!front)
                   ||(RS(0x39C)==0x404&&front))continue;
            }
            double a=(((double)p[1][1]-p[2][1])*(px-p[2][0])
                     +((double)p[2][0]-p[1][0])*(py-p[2][1]))/den;
            double b=(((double)p[2][1]-p[0][1])*(px-p[2][0])
                     +((double)p[0][0]-p[2][0])*(py-p[2][1]))/den;
            double c=1.-a-b,z=a*p[0][2]+b*p[1][2]+c*p[2][2];
            if(a<0||b<0||c<0||z<0||z>zmax)continue;
            if(first_triangle==UINT32_MAX)first_triangle=i/3;
            point_hits++;
        }
        if(!cpu_ok||!point_hits)goto done;
    }else{
    {float x0=oracle[0].pos[0],x1=x0,y0=oracle[0].pos[1],y1=y0;
     for(uint32_t i=0;i<nverts;i++){
         float x=oracle[i].pos[0],y=oracle[i].pos[1];
         if(!isfinite(x)||!isfinite(y))goto done;
         if(x<x0)x0=x;if(x>x1)x1=x;if(y<y0)y0=y;if(y>y1)y1=y;
     }
     if(!cpu_ok||point_x<x0||point_x>x1||point_y<y0||point_y>y1
        ||x1-x0>2500||y1-y0>800)goto done;
    }
    }
    capture_flip=s_gpu.flips;seen[count++]=t->offset;
    ok&=stadium_capture_file(base,"program.u32",program,NV2A_VSH_SLOTS*sizeof *program);
    ok&=stadium_capture_file(base,"constants.f32",constants,NV2A_VSH_CONSTANTS*4*sizeof(float));
    ok&=stadium_capture_file(base,"vertices.f32",vertices,vertex_bytes);
    ok&=stadium_capture_file(base,"indices.u16",indices,(size_t)nindices*sizeof *indices);
    ok&=stadium_capture_file(base,"combiner.bin",&s_gpu.rc,sizeof s_gpu.rc);
    ok&=stadium_capture_file(base,"render-state.u32",s_rs,sizeof s_rs);
    ok&=stadium_capture_file(base,"texture-registers.u32",s_tex_reg,sizeof s_tex_reg);
    ok&=stadium_capture_file(base,"texture-registers-known.u8",s_tex_set,sizeof s_tex_set);
    ok&=stadium_capture_file(base,"cpu-outputs.f32",oracle,(size_t)nverts*sizeof *oracle);
    {uint32_t emitted_used=0;int bytes=(pc_vk_match_stats(NULL)?pc_match_vertex_shader:nv2a_vsh_emit_hlsl)(hlsl,96*1024,&emitted_used);
     if(bytes>0&&emitted_used==used)ok&=stadium_capture_file(base,"vertex.hlsl",hlsl,(size_t)bytes);else ok=0;}
#define STADIUM_META(...) do { if(meta_ok) { int written=snprintf(metadata+meta_used,sizeof metadata-meta_used,__VA_ARGS__); if(written<0 || (size_t)written>=sizeof metadata-meta_used)meta_ok=0; else meta_used+=(size_t)written; } } while(0)
    {
        STADIUM_META("stadium_capture_version=1\nauthor=djultra64\nflip=%u\ndraw=%u\nused=%08X\nnverts=%u\nnindices=%u\nvertex_stride_floats=%u\nprogram_hash=%08X\nprogram_start=%u\nprogram_revision=%u\nconstant_revision=%u\ncpu_oracle_ok=%d\n",
          s_gpu.flips,s_gpu.draws,used,nverts,nindices,per*4,mesh_program_hash(),start,revision,version,cpu_ok);
        STADIUM_META("surface=%08X zeta=%08X format=%08X pitch=%u/%u clip=%u,%u,%u,%u\nxf_mode=%08X\ncombiner_control=%08X stage_program=%08X final=%08X/%08X\ndot_mapping=%08X other_stage_input=%08X control_words_known=%04X\n",
          s_gpu.color_offset,s_gpu.zeta_offset,s_gpu.format,s_gpu.pitch,s_gpu.zeta_pitch,s_gpu.clip_x,s_gpu.clip_y,s_gpu.clip_w,s_gpu.clip_h,s_gpu.xf_mode,
          s_gpu.rc.control,s_gpu.rc.stage_program,s_gpu.rc.final0,s_gpu.rc.final1,s_cmb_c[13],s_cmb_c[14],s_cmb_c_known);
        STADIUM_META("alpha=%u func=%X ref=%u blend=%u func=%X/%X eq=%X constant=%08X color_mask=%08X depth=%u func=%X write=%u fog=%u mode=%X color=%08X params=%a,%a\n",
          s_gpu.alpha_test,s_gpu.alpha_func,s_gpu.alpha_ref,s_gpu.blend_enable,s_gpu.blend_sfactor,s_gpu.blend_dfactor,s_gpu.blend_equation,s_gpu.blend_color,s_gpu.color_mask,s_gpu.depth_test,s_gpu.depth_func,s_gpu.depth_mask,s_gpu.fog_enable,s_gpu.fog_mode,s_gpu.fog_color,(double)s_gpu.fog_param[0],(double)s_gpu.fog_param[1]);
        STADIUM_META("point_mode=%d point_hits=%u first_triangle=%u sample_center=%g,%g\n",point_mode,point_hits,first_triangle,(double)point_x+(point_mode?.5:0),(double)point_y+(point_mode?.5:0));
        STADIUM_META("cull=%u face=%X front=%X primitive=%u raw_indices=%u point=%g,%g\n",RS(0x308),RS(0x39C),RS(0x3A0),s_gpu.prim,s_gpu.idx_count,(double)point_x,(double)point_y);
        for(unsigned a=0;a<4;a++){const Texture*q=&s_gpu.texs[a];
            uint32_t mode=(s_gpu.rc.stage_program>>(a*5))&31u;
            uint32_t stride=q->valid&&mode?tex_face_stride(q):0;
            uint64_t bytes=(uint64_t)stride*(q->cube?6u:1u);
            if(q->valid&&bytes){
                char suffix[32];snprintf(suffix,sizeof suffix,"texture%u.raw",a);
                if(q->offset<0x80000000u||bytes>s_stadium_capture_budget
                   ||(uint64_t)q->offset+bytes>0x84000000ull)ok=0;
                else ok&=stadium_capture_file(base,suffix,(const uint8_t*)xbox_GetMemoryOffset()+q->offset,(size_t)bytes);
            }
            STADIUM_META("texture%u_raw_bytes=%llu face_stride=%u layout=guest_native_including_mips\n",a,(unsigned long long)bytes,stride);
            STADIUM_META("texture%u=%08X size=%ux%u pitch=%u format=%02X filter=%08X address=%X/%X cube=%d levels=%u valid=%d control=%08X key=%08X key_known=%u\n",a,q->offset,q->width,q->height,q->pitch,q->color,q->filter,q->addr_u,q->addr_v,q->cube,q->levels,q->valid,s_gpu.texture_control[a],s_gpu.texture_key[a],s_gpu.texture_key_known[a]);}
        for(unsigned a=0;a<8;a++)STADIUM_META("combiner%u=%08X/%08X outputs=%08X/%08X constants=%08X/%08X\n",a,s_gpu.rc.color_icw[a],s_gpu.rc.alpha_icw[a],s_gpu.rc.color_ocw[a],s_gpu.rc.alpha_ocw[a],s_gpu.rc.factor0[a],s_gpu.rc.factor1[a]);
        STADIUM_META("files_ok=%d\npayload_budget_global=%zu\n",ok,s_stadium_capture_budget);if(meta_ok)ok&=stadium_capture_file(base,"state.txt",metadata,meta_used);else ok=0;
    }
#undef STADIUM_META
    fprintf(stderr,"[STADIUM-CAPTURE] %s flip=%u draw=%u texture=%08X vertices=%u indices=%u files=%s oracle=%d\n",base,s_gpu.flips,s_gpu.draws,t->offset,nverts,nindices,ok?"ok":"FAILED",cpu_ok);
done:
    free(hlsl);free(oracle);
}

/* One-flip late-effect capture. Read-only; no rasterizer substitution.
 * Own work: djultra64. Off unless RECOMP_POINT_CAPTURE_PREFIX is set. */
typedef struct {
    int initialized,enabled,done,active;const char*prefix;
    uint32_t min_flip,flip;double x,y;
    uint64_t draws,hits,manifest_dropped,unresolved[8],payload_failed;
    unsigned manifest_count;char manifest[PB_POINT_CAPTURE_MANIFEST_LIMIT][768];
    PbPointCaptureRing ring;
    uint64_t budget_dropped;
} PbDrawCapture;
static PbDrawCapture s_point_capture,s_hair_capture;
static PbHairSchedule s_hair_schedule;
static size_t s_hair_total_bytes;
static uint32_t s_hair_completed_flip;
static int s_hair_completed_pending;
static int point_capture_on(void)
{
    if(!s_point_capture.initialized){
        const char*e;char*end;unsigned long v;
        s_point_capture.initialized=1;s_point_capture.ring.limit_bytes=6u*1024u*1024u;s_point_capture.min_flip=1000;s_point_capture.x=615;s_point_capture.y=50;
        s_point_capture.prefix=getenv("RECOMP_POINT_CAPTURE_PREFIX");
        s_point_capture.enabled=s_point_capture.prefix&&*s_point_capture.prefix;
        if(!s_point_capture.enabled)return 0;
        e=getenv("RECOMP_POINT_CAPTURE_MIN_FLIP");if(e&&*e){v=strtoul(e,&end,10);if(!*end&&v<=UINT32_MAX)s_point_capture.min_flip=(uint32_t)v;}
        e=getenv("RECOMP_POINT_CAPTURE_POINT");if(e){double x,y;char tail;if(sscanf(e,"%lf,%lf%c",&x,&y,&tail)==2&&isfinite(x)&&isfinite(y)&&x>=0&&y>=0&&x<16384&&y<16384){s_point_capture.x=x;s_point_capture.y=y;}}
    }
    return s_point_capture.enabled&&!s_point_capture.done;
}
static void draw_capture_finish(PbDrawCapture *capture,int hair)
{
    if(!capture->active)return;
    char frame_prefix[1024];const char*prefix=capture->prefix;
    if(hair){int n=snprintf(frame_prefix,sizeof frame_prefix,"%s-frame%u",prefix,capture->flip);if(n<0||(size_t)n>=sizeof frame_prefix){pb_point_ring_clear(&capture->ring);capture->active=0;capture->done=1;return;}prefix=frame_prefix;}
    char path[1024];FILE*f;unsigned files=0,errors=0;
    for(unsigned i=0;i<capture->ring.count;i++){
        const PbPointCaptureSlot*slot=pb_point_ring_at(&capture->ring,i);
        size_t at=0,bytes;const char*name;const unsigned char*data;
        while(pb_point_file_next(slot->data,slot->bytes,&at,&name,&data,&bytes)){
            if(snprintf(path,sizeof path,"%s-%u-%s",prefix,i,name)>=(int)sizeof path){errors++;continue;}
            f=fopen(path,"wb");if(!f){errors++;continue;}
            int ok=fwrite(data,1,bytes,f)==bytes;if(fclose(f))ok=0;
            if(ok)files++;else errors++;
        }
        if(at!=slot->bytes)errors++;
    }
    if(snprintf(path,sizeof path,"%s-manifest.txt",prefix)<(int)sizeof path&&(f=fopen(path,"wb"))){
        fprintf(f,"author=djultra64 flip=%u sample_center=%g,%g draws=%llu hits=%llu manifest_dropped=%llu payload_failed=%llu retained=%u retained_bytes=%zu evicted=%llu oversize=%llu allocation_failed=%llu invalid=%llu files=%u errors=%u budget_dropped=%llu total_payload_bytes=%zu capture_kind=%s\n",
            capture->flip,capture->x+.5,capture->y+.5,(unsigned long long)capture->draws,(unsigned long long)capture->hits,
            (unsigned long long)capture->manifest_dropped,(unsigned long long)capture->payload_failed,capture->ring.count,capture->ring.bytes,
            (unsigned long long)capture->ring.evicted,(unsigned long long)capture->ring.oversize,(unsigned long long)capture->ring.allocation_failed,(unsigned long long)capture->ring.invalid,files,errors,(unsigned long long)capture->budget_dropped,s_hair_total_bytes,hair?"hair":"point");
        static const char*reason[8]={"geometry_limit","allocation","oracle_unavailable","primitive","index","nonfinite_or_W_crossing","guest_texture_range","reserved"};
        for(unsigned i=0;i<8;i++)fprintf(f,"unresolved_%s=%llu\n",reason[i],(unsigned long long)capture->unresolved[i]);
        for(unsigned i=0;i<capture->manifest_count;i++)fprintf(f,"%s\n",capture->manifest[i]);
        for(unsigned i=0;i<capture->ring.count;i++){const PbPointCaptureSlot*slot=pb_point_ring_at(&capture->ring,i);fprintf(f,"retained_slot=%u hit=%llu bytes=%zu\n",i,(unsigned long long)slot->sequence,slot->bytes);}
        if(ferror(f))errors++;if(fclose(f))errors++;
    }else errors++;
    fprintf(stderr,"[%s-CAPTURE] prefix=%s flip=%u hits=%llu retained=%u overwritten=%llu manifest_dropped=%llu errors=%u\n",hair?"HAIR":"POINT",prefix,capture->flip,(unsigned long long)capture->hits,capture->ring.count,(unsigned long long)capture->ring.evicted,(unsigned long long)capture->manifest_dropped,errors);
    if(hair){
        s_hair_completed_flip=capture->flip;
        s_hair_completed_pending=capture->ring.count>0 && errors==0;
        pb_hair_schedule_complete(&s_hair_schedule);
    }
    pb_point_ring_clear(&capture->ring);
    if(hair){const char*saved=capture->prefix;memset(capture,0,sizeof *capture);capture->initialized=1;capture->enabled=1;capture->prefix=saved;capture->ring.limit_bytes=PB_HAIR_CAPTURE_FRAME_BYTES;capture->done=s_hair_schedule.completed>=PB_HAIR_CAPTURE_FRAMES;}
    else capture->done=1;
}
static void draw_capture_payload(PbDrawCapture*capture,int hair,const float*vertices,uint32_t nverts,uint32_t used,
                                  const uint16_t*indices,uint32_t nindices,
                                  const PgraphReadyVertex*ready,uint32_t count,int program_mode,int rhw_rebase_exponent)
{
    if(!hair&&(!point_capture_on()||s_gpu.flips<capture->min_flip))return;
    int gpu=vertices!=NULL;const char*path=gpu?"gpu":program_mode?"cpu_vsh":"fixed";
    if(!s_gpu.color_offset||(s_gpu.format&255u)!=0x28u)return;
    if(!capture->active){capture->active=1;capture->flip=s_gpu.flips;}
    if(s_gpu.flips!=capture->flip)return;
    capture->draws++;
    if(hair&&capture->ring.count>=PB_HAIR_CAPTURE_DRAWS){capture->budget_dropped++;return;}
    const uint32_t vertex_limit=hair?8192u:4096u,index_limit=hair?24576u:12288u;
    if((gpu&&(!nverts||nverts>vertex_limit||!nindices||nindices>index_limit))||(!gpu&&(!count||count>vertex_limit))){capture->unresolved[0]++;return;}
    PbPointCaptureState state={s_gpu.clip_x,s_gpu.clip_y,s_gpu.clip_w,s_gpu.clip_h,
        ((s_gpu.format>>4)&15u)==1u?65535.:16777215.,RS(0x308),RS(0x3A0),RS(0x39C)};
    double px=capture->x+.5,py=capture->y+.5;
    if(!hair&&(px<state.clip_x||py<state.clip_y||px>=state.clip_x+state.clip_width||py>=state.clip_y+state.clip_height))return;
    uint32_t nv=gpu?nverts:count,ni=gpu?nindices:0,per=0,first=UINT32_MAX,hits=0;
    uint16_t *tri=NULL;Nv2aVshOutput*oracle=NULL;float(*positions)[4]=NULL;
    float(*raw)[16][4]=NULL;char metadata[8192];size_t meta_bytes=0;uint32_t revision=0,start=0,version=0;
    const Nv2aVshInstruction*program=NULL;const float*constants=NULL;
    for(unsigned a=0;a<16;a++)per+=(used>>a)&1u;if(!per)per=1;
    positions=malloc((size_t)nv*sizeof *positions);if(!positions){capture->unresolved[1]++;goto done;}
    if(program_mode){program=nv2a_vsh_program_data(&revision,&start);constants=nv2a_vsh_constants(&version);}
    if(gpu){
        int writes=0;if(pc_vk_match_stats(NULL))pc_match_vertex_info(NULL,&writes);else nv2a_vsh_inputs_used(&writes);if(writes){capture->unresolved[2]++;goto done;}
        oracle=calloc(nv,sizeof *oracle);if(!oracle){capture->unresolved[1]++;goto done;}
        program=nv2a_vsh_program_data(&revision,&start);constants=nv2a_vsh_constants(&version);
        for(uint32_t i=0;i<nv;i++){
            float in[16][4]={{0}};unsigned off=0;
            for(unsigned a=0;a<16;a++){in[a][3]=1;if((used>>a)&1u){memcpy(in[a],vertices+(size_t)i*per*4+off,16);off+=4;}}
            if(!(pc_vk_match_stats(NULL)?pc_match_vertex_full:nv2a_vsh_run)((const float(*)[4])in,&oracle[i])){capture->unresolved[2]++;goto done;}
            memcpy(positions[i],oracle[i].pos,16);
        }
    }else{
        for(uint32_t i=0;i<nv;i++){positions[i][0]=ready[i].x;positions[i][1]=ready[i].y;positions[i][2]=ready[i].z;positions[i][3]=ready[i].w;}
        tri=malloc((size_t)nv*3*sizeof *tri);if(!tri){capture->unresolved[1]++;goto done;}
#define POINT_TRI(a,b,c) do{tri[ni++]=(uint16_t)(a);tri[ni++]=(uint16_t)(b);tri[ni++]=(uint16_t)(c);}while(0)
        switch(s_gpu.prim){
        case 5:for(uint32_t i=0;i+2<nv;i+=3)POINT_TRI(i,i+1,i+2);break;
        case 6:for(uint32_t i=0;i+2<nv;i++)POINT_TRI(i,i+1+(i&1u),i+2-(i&1u));break;
        case 7:case 10:for(uint32_t i=1;i+1<nv;i++)POINT_TRI(0,i,i+1);break;
        case 8:for(uint32_t i=0;i+3<nv;i+=4){POINT_TRI(i,i+1,i+2);POINT_TRI(i,i+2,i+3);}break;
        case 9:for(uint32_t i=0;i+3<nv;i+=2){POINT_TRI(i,i+1,i+3);POINT_TRI(i,i+3,i+2);}break;
        default:capture->unresolved[3]++;goto done;
        }
#undef POINT_TRI
        indices=tri;
    }
    double bbox[4]={1e30,-1e30,1e30,-1e30},first_z=0;
    for(uint32_t i=0;i<nv;i++){if(isfinite(positions[i][0])){if(positions[i][0]<bbox[0])bbox[0]=positions[i][0];if(positions[i][0]>bbox[1])bbox[1]=positions[i][0];}if(isfinite(positions[i][1])){if(positions[i][1]<bbox[2])bbox[2]=positions[i][1];if(positions[i][1]>bbox[3])bbox[3]=positions[i][1];}}
    if(!hair)for(uint32_t i=0;i+2<ni;i+=3){
        float p[3][4];int valid=1;for(unsigned j=0;j<3;j++){if(indices[i+j]>=nv){valid=0;break;}memcpy(p[j],positions[indices[i+j]],16);}
        if(!valid){capture->unresolved[4]++;continue;}
        /* draw_ready clamps vertex depth before interpolation; mirror that
         * coverage contract without changing the captured raw positions. */
        if(!gpu)for(unsigned j=0;j<3;j++)if(isfinite(p[j][2]))p[j][2]=p[j][2]<0?0:p[j][2]>state.zmax?(float)state.zmax:p[j][2];
        double z;PbPointCaptureResult result=pb_point_triangle((const float(*)[4])p,px,py,&state,&z);
        if(result==PB_POINT_W_CROSSING||result==PB_POINT_NONFINITE)capture->unresolved[5]++;
        if(result==PB_POINT_HIT){if(first==UINT32_MAX){first=i/3;first_z=z;}hits++;}
    }
    if(hair){hits=1;first=UINT32_MAX;}
    if(!hits)goto done;
    uint64_t hit=++capture->hits;
    char*line=capture->manifest_count<PB_POINT_CAPTURE_MANIFEST_LIMIT?capture->manifest[capture->manifest_count++]:NULL;
    if(line)snprintf(line,768,"hit=%llu draw=%u history_sequence=%llu path=%s primitive=%u vertices=%u indices=%u triangles_at_sample=%u first_triangle=%u surface=%08X format=%08X shader=%05X t0=%08X blend=%u/%X/%X depth=%u/%X/%u cull=%u/%X/%X bbox=%g,%g,%g,%g sample_z=%g",
        (unsigned long long)hit,s_gpu.draws,(unsigned long long)s_history_sequence,path,s_gpu.prim,nv,ni,hits,first,s_gpu.color_offset,s_gpu.format,s_gpu.rc.stage_program,s_gpu.texs[0].offset,s_gpu.blend_enable,s_gpu.blend_sfactor,s_gpu.blend_dfactor,s_gpu.depth_test,s_gpu.depth_func,s_gpu.depth_mask,RS(0x308),RS(0x39C),RS(0x3A0),bbox[0],bbox[1],bbox[2],bbox[3],first_z);
    else capture->manifest_dropped++;
    if(!gpu){raw=calloc(nv,sizeof *raw);if(!raw){capture->payload_failed++;goto done;}}
    if(!gpu)for(uint32_t i=0;i<nv;i++)for(unsigned a=0;a<16;a++){
        if(!fetch_attr(&s_gpu.attr[a],s_gpu.idx[i],raw[i][a]))nv2a_vsh_current((int)a,raw[i][a]);
    }
    int written=snprintf(metadata,sizeof metadata,"point_capture_version=2\nready_stride_bytes=32\nauthor=djultra64\nhit=%llu\nflip=%u\ndraw=%u\npath=%s\nprimitive=%u\nnverts=%u\nnindices=%u\nused=%08X\nvertex_stride_floats=%u\npoint_hits=%u first_triangle=%u sample_center=%g,%g\nsurface=%08X zeta=%08X format=%08X pitches=%u/%u clip=%u,%u,%u,%u\nxf_mode=%08X fixed_written=%04X\nprogram_hash=%08X program_start=%u program_revision=%u constant_revision=%u\ntexture_bytes_source=guest_CPU_not_live_GPU\npacked_rhw_rebase_exponent=%d\n",
        (unsigned long long)hit,s_gpu.flips,s_gpu.draws,path,s_gpu.prim,nv,ni,used,per*4,hits,first,px,py,s_gpu.color_offset,s_gpu.zeta_offset,s_gpu.format,s_gpu.pitch,s_gpu.zeta_pitch,s_gpu.clip_x,s_gpu.clip_y,s_gpu.clip_w,s_gpu.clip_h,s_gpu.xf_mode,s_gpu.fixed_composite_written,program_mode?mesh_program_hash():0,start,revision,version,rhw_rebase_exponent);
    if(written<0||(size_t)written>=sizeof metadata){capture->payload_failed++;goto done;}meta_bytes=(size_t)written;
    written=snprintf(metadata+meta_bytes,sizeof metadata-meta_bytes,"fog_enable=%u fog_mode=%X fog_color_abgr=%08X fog_bias=%a fog_multiplier=%a fog_gen=%u fog_plane=%a,%a,%a,%a\n",s_gpu.fog_enable,s_gpu.fog_mode,s_gpu.fog_color,(double)s_gpu.fog_param[0],(double)s_gpu.fog_param[1],s_gpu.fog_gen,(double)s_gpu.fog_plane[0],(double)s_gpu.fog_plane[1],(double)s_gpu.fog_plane[2],(double)s_gpu.fog_plane[3]);
    if(written<0||(size_t)written>=sizeof metadata-meta_bytes){capture->payload_failed++;goto done;}meta_bytes+=(size_t)written;
    if(line){size_t len=strlen(line);snprintf(line+len,768-len," fog=%u/%X/%08X/%a/%a/gen%u",s_gpu.fog_enable,s_gpu.fog_mode,s_gpu.fog_color,(double)s_gpu.fog_param[0],(double)s_gpu.fog_param[1],s_gpu.fog_gen);}
    written=snprintf(metadata+meta_bytes,sizeof metadata-meta_bytes,"capture_kind=%s point_coverage_evaluated=%u\nalpha_test=%u func=%X ref=%u blend=%u factors=%X/%X eq=%X depth=%u func=%X write=%u stencil=%u func=%X cull=%u face=%X front=%X\n",hair?"hair_draw":"point",!hair,s_gpu.alpha_test,s_gpu.alpha_func,s_gpu.alpha_ref,s_gpu.blend_enable,s_gpu.blend_sfactor,s_gpu.blend_dfactor,s_gpu.blend_equation,s_gpu.depth_test,s_gpu.depth_func,s_gpu.depth_mask,RS(0x32C),RS(0x364),RS(0x308),RS(0x39C),RS(0x3A0));
    if(written<0||(size_t)written>=sizeof metadata-meta_bytes){capture->payload_failed++;goto done;}meta_bytes+=(size_t)written;
    for(unsigned a=0;a<4;a++){const Texture*t=&s_gpu.texs[a];uint32_t ctl=s_gpu.texture_control[a];
        written=snprintf(metadata+meta_bytes,sizeof metadata-meta_bytes,"texture%u=%08X size=%ux%u format=%02X levels=%u filter=%08X control=%08X min_lod=%u max_lod=%u valid=%d disabled=%d address=%X/%X cube=%d raw_bytes=%llu\n",a,t->offset,t->width,t->height,t->color,t->levels,t->filter,ctl,(ctl>>18)&0xfffu,(ctl>>6)&0xfffu,t->valid,t->disabled,t->addr_u,t->addr_v,t->cube,(unsigned long long)(t->valid?(uint64_t)tex_face_stride(t)*(t->cube?6:1):0));
        if(written<0||(size_t)written>=sizeof metadata-meta_bytes){capture->payload_failed++;goto done;}meta_bytes+=(size_t)written;
    }
    struct PointFile{const char*name;const void*data;size_t bytes;} files[24];unsigned nf=0;
#define POINT_FILE(n,p,b) do{files[nf++]=(struct PointFile){n,p,b};}while(0)
    POINT_FILE("state.txt",metadata,meta_bytes);POINT_FILE("indices.u16",indices,(size_t)ni*2);
    POINT_FILE("positions.f32",positions,(size_t)nv*sizeof *positions);
    POINT_FILE("combiner.bin",&s_gpu.rc,sizeof s_gpu.rc);POINT_FILE("render-state.u32",s_rs,sizeof s_rs);
    POINT_FILE("texture-registers.u32",s_tex_reg,sizeof s_tex_reg);POINT_FILE("texture-registers-known.u8",s_tex_set,sizeof s_tex_set);
    POINT_FILE("textures.bin",s_gpu.texs,sizeof s_gpu.texs);POINT_FILE("attributes.bin",s_gpu.attr,sizeof s_gpu.attr);
    POINT_FILE("texture-control.u32",s_gpu.texture_control,sizeof s_gpu.texture_control);
    POINT_FILE("texture-key.u32",s_gpu.texture_key,sizeof s_gpu.texture_key);
    POINT_FILE("texture-key-known.u8",s_gpu.texture_key_known,sizeof s_gpu.texture_key_known);
    POINT_FILE("combiner-control.u32",s_cmb_c,sizeof s_cmb_c);
    POINT_FILE("fixed-composite.f32",s_gpu.fixed_composite,sizeof s_gpu.fixed_composite);
    if(program_mode){POINT_FILE("program.u32",program,NV2A_VSH_SLOTS*sizeof *program);POINT_FILE("constants.f32",constants,NV2A_VSH_CONSTANTS*16);}
    if(gpu){POINT_FILE("vertices.f32",vertices,(size_t)nv*per*16);POINT_FILE("cpu-outputs.f32",oracle,(size_t)nv*sizeof *oracle);}
    else{POINT_FILE("ready.bin",ready,(size_t)nv*sizeof *ready);POINT_FILE("raw-attributes.f32",raw,(size_t)nv*sizeof *raw);}
    char suffix[4][32];
    for(unsigned a=0;a<4;a++){
        const Texture*t=&s_gpu.texs[a];uint64_t bytes=t->valid?(uint64_t)tex_face_stride(t)*(t->cube?6:1):0;
        if(!bytes)continue;
        if(bytes>PB_POINT_CAPTURE_BUDGET||!((t->offset>=0x10000u&&(uint64_t)t->offset+bytes<=0x4000000ull)||(t->offset>=0x80000000u&&(uint64_t)t->offset+bytes<=0x84000000ull))){capture->unresolved[6]++;continue;}
        snprintf(suffix[a],sizeof suffix[a],"texture%u.raw",a);POINT_FILE(suffix[a],(const unsigned char*)xbox_GetMemoryOffset()+t->offset,(size_t)bytes);
    }
#undef POINT_FILE
    size_t total=0;for(unsigned i=0;i<nf;i++){size_t n=pb_point_file_size(files[i].name,files[i].bytes);if(!n||n>PB_POINT_CAPTURE_BUDGET-total){total=PB_POINT_CAPTURE_BUDGET+1u;break;}total+=n;}
    if(hair&&!pb_hair_payload_fits(capture->ring.bytes,capture->ring.count,total,s_hair_total_bytes)){capture->budget_dropped++;goto done;}
    unsigned char*blob=pb_point_ring_begin(&capture->ring,total);
    if(!blob){capture->payload_failed++;goto done;}
    size_t at=0;int ok=1;for(unsigned i=0;i<nf;i++)if(!pb_point_file_append(blob,total,&at,files[i].name,files[i].data,files[i].bytes))ok=0;
    if(!ok||at!=total){pb_point_ring_cancel(&capture->ring);capture->payload_failed++;}else {pb_point_ring_commit(&capture->ring,hit);if(hair)s_hair_total_bytes+=total;}
done:
    free(raw);free(positions);free(oracle);free(tri);
}

static int hair_capture_on(void)
{
    PbDrawCapture*c=&s_hair_capture;
    if(!c->initialized){
        c->initialized=1;c->prefix=getenv("RECOMP_HAIR_CAPTURE_PREFIX");
        c->enabled=c->prefix&&*c->prefix;c->ring.limit_bytes=PB_HAIR_CAPTURE_FRAME_BYTES;
        s_hair_schedule.min_flip=1000;
        if(c->enabled){const char*e=getenv("RECOMP_HAIR_CAPTURE_MIN_FLIP");char*end;unsigned long n;
            if(e&&*e){n=strtoul(e,&end,10);if(!*end&&n<=UINT32_MAX)s_hair_schedule.min_flip=(uint32_t)n;}}
    }
    return c->enabled&&!c->done;
}
/* Pure metadata query in the synchronous post-Present callback. The executor
 * may increment FLIP_WRITE before STALL; return the payload flip explicitly,
 * without assuming it equals the host's frame number. */
int nv2a_pb_hair_capture_completed_frame(uint32_t *gpu_flip)
{
    if(!s_hair_completed_pending)return 0;
    if(gpu_flip)*gpu_flip=s_hair_completed_flip;
    return 1;
}
static void hair_capture_payload(const float*vertices,uint32_t nverts,uint32_t used,
    const uint16_t*indices,uint32_t nindices,const PgraphReadyVertex*ready,
    uint32_t count,int program_mode,int rhw_rebase_exponent)
{
    if(!hair_capture_on()||!program_mode)return;
    const Texture*t=&s_gpu.texs[0];
    PbHairDrawState d={mesh_program_hash(),s_gpu.color_offset,s_gpu.format,s_gpu.pitch,
        s_gpu.clip_x,s_gpu.clip_y,s_gpu.clip_w,s_gpu.clip_h,s_gpu.alpha_test,s_gpu.alpha_func,s_gpu.alpha_ref,
        (uint32_t)(t->valid&&!t->disabled),t->color,t->width,t->height};
    if(!pb_hair_draw_match(&d))return;
    if(!s_hair_capture.active&&!pb_hair_schedule_due(&s_hair_schedule,s_gpu.flips))return;
    draw_capture_payload(&s_hair_capture,1,vertices,nverts,used,indices,nindices,ready,count,program_mode,rhw_rebase_exponent);
}

/* Collect the vertices once in first-reference order. Vulkan input locations
 * follow ascending active attribute numbers. Only independent programs use
 * this path, so changing the order of reads cannot change shader state.
 * Own work: djultra64. */
static PcSceneVertices *scene_vertices;
static void upload_vertex_stream(float *dst, const uint32_t *source, uint32_t count,
                                 uint32_t maximum, uint32_t mask, unsigned pitch)
{
    static int enabled = -1;
    if (enabled < 0) {
        const char *mode = getenv("TOPSPIN_NATIVE_VERTEX_UPLOAD");
        enabled = !(mode && !strcmp(mode, "0"));
    }
    unsigned column = 0;
    PcSceneVertices *span=s_gpu.inline_active || !enabled ? NULL : scene_vertices;
    static uint32_t local_indices[NV_MAX_INDICES];
    if (span) {
        /* A change in any active binding invalidates the whole snapshot.
         * Never splice a new stream into an older interleaved buffer. */
        for (unsigned a=0;a<NV_VERTEX_ATTRS;++a) {
            const VertexAttr *v=s_gpu.attr+a;
            if (!(mask&(1u<<a)) || !v->size || !v->stride) continue;
            const uint32_t width=pc_vertex_bytes(v);
            if (v->stride!=span->stride || !width || width>span->stride ||
                v->offset<span->origin || v->offset-span->origin>span->stride-width) {
                span=NULL;
                break;
            }
        }
        if (span) for (uint32_t i=0;i<count;++i) {
            local_indices[i]=source[i]-span->first;
            if (local_indices[i]>=span->vertices) { span=NULL; break; }
        }
    }
    const uint8_t *base = s_gpu.inline_active ? (const uint8_t *)s_gpu.inline_buf
                                             : (const uint8_t *)xbox_GetMemoryOffset();
    for (unsigned a = 0; a < NV_VERTEX_ATTRS; ++a) {
        if (!(mask & (1u << a)))
            continue;
        const VertexAttr *attr = &s_gpu.attr[a];
        float *out = dst + column * 4;
        if (span && attr->size && attr->stride) {
            VertexAttr column_attr=*attr;
            column_attr.offset-=span->origin;
            pc_vertex_gather(&column_attr,span->bytes,local_indices,count,out,pitch,s_gpu.imm_attr[a]);
            span->used=1;
        } else if (enabled && pc_vertex_span(attr, maximum, s_gpu.inline_active,
                                      (size_t)s_gpu.inline_count * 4)) {
            pc_vertex_gather(attr, base, source, count, out, pitch, s_gpu.imm_attr[a]);
        } else {
            for (uint32_t i = 0; i < count; ++i)
                if (!fetch_attr(attr, source[i], out + i * pitch))
                    nv2a_vsh_current((int)a, out + i * pitch);
        }
        ++column;
    }
    if (!column) {
        for (uint32_t i = 0; i < count; ++i) {
            float *v = dst + i * pitch;
            v[0] = v[1] = v[2] = 0.0f;
            v[3] = 1.0f;
        }
    }
}

/* Scene export, visual replay and optional probes consume canonical triangle
 * lists. Keep that wire format while feeding PC draws compact index streams. */
static int compact_program_indices(void)
{
    static int direct=-1;
    if(direct<0){
        const char *crowd=getenv("RECOMP_CROWD_CAPTURE_PREFIX");
        const char *stadium=getenv("RECOMP_STADIUM_CAPTURE_PREFIX");
        direct=pgraph_d3d11_native_topologies() && !(crowd&&*crowd) && !(stadium&&*stadium)
            && !point_capture_on() && !hair_capture_on();
    }
#ifdef XBOXRECOMP_VISUAL_EXPORT
    if(vsj_backend_enabled() || pb_visual_interested(mesh_program_hash())) return 0;
#endif
    return direct;
}

/* Keep a depth-only shadow pass away from the main depth attachment. Surface
 * selection occurs after register decoding and before clears AND draws.
 * The AA0 linear RGBA copy surface is supported; AA1 main rendering keeps
 * the existing baseline path unless the separate AA1 experiment is enabled.
 * Own integration: djultra64. */
static int route_guest_surface(void)
{
#ifdef XBOXRECOMP_VISUAL_EXPORT
    vsj_backend_boundary(VSJ_SCENE_ENTER,s_gpu.flips,0);
#endif
    static int enabled=-1,rgba_enabled=-1,aa1_enabled=-1;
    if(enabled<0) enabled=getenv("RECOMP_GUEST_TARGETS")!=NULL;
    if(rgba_enabled<0) {
        const char*e=getenv("RECOMP_RGBA_TARGETS");
        rgba_enabled=e && !strcmp(e,"1");
    }
    if(aa1_enabled<0) {
        const char*e=getenv("RECOMP_GUEST_AA1");
        aa1_enabled=e && !strcmp(e,"1");
    }
#ifdef XBOXRECOMP_VISUAL_EXPORT
    if (pc_vk_match_stats(NULL) && pc_vk_ready() && !vsj_backend_enabled()) {
        /* Resolve the current allocation on every use. A DMA base can
         * change independently of the surface descriptor. */
        PcAttachment target={
            .color=s_gpu.color_offset?dma_resolve(s_gpu.color_offset):0,
            .zeta=s_gpu.zeta_offset?dma_resolve(s_gpu.zeta_offset):0,
            .width=s_gpu.clip_x+s_gpu.clip_w, .height=s_gpu.clip_y+s_gpu.clip_h,
            .color_pitch=s_gpu.pitch, .zeta_pitch=s_gpu.zeta_pitch,
            .clip_x=s_gpu.clip_x, .clip_y=s_gpu.clip_y,
            .clip_width=s_gpu.clip_w, .clip_height=s_gpu.clip_h, .extent_is_minimum=1
        };
        int isolated=pc_import_target(&target,s_gpu.format) &&
            (target.color || target.format==PC_TARGET_DEPTH);
        return pc_vk_select_attachment(isolated ? &target : NULL)==1;
    }
#endif
    if(!enabled) return 1;
    PgraphRenderSurface surface;
    const PgraphRenderSurface *selected=NULL;
    /* XDK clears RGB565 in pitched view (0113), then renders the same
     * allocation in swizzled view (0213). Both must select its attachments;
     * 0113/color=0 remains the independent shadow-depth destination. */
    if(((s_gpu.format&0xffffu)==0x0113u)
       || ((s_gpu.format&0xffffu)==0x0213u && s_gpu.color_offset)
       || (rgba_enabled && s_gpu.color_offset
           && ((s_gpu.format&0xffffu)==0x0128u
               || (s_gpu.format&0xffffu)==0x0228u
               || (aa1_enabled && (s_gpu.format&0xffffu)==0x1128u)))) {
        surface=(PgraphRenderSurface){s_gpu.color_offset?dma_resolve(s_gpu.color_offset):0,
            s_gpu.zeta_offset?dma_resolve(s_gpu.zeta_offset):0,
            s_gpu.clip_x+s_gpu.clip_w,s_gpu.clip_y+s_gpu.clip_h,
            s_gpu.pitch,s_gpu.zeta_pitch,s_gpu.format,
            s_gpu.clip_x,s_gpu.clip_y,s_gpu.clip_w,s_gpu.clip_h,1};
        selected=&surface;
    }
    int result=pgraph_d3d11_select_surface(selected);
    if(result!=1) {
        static unsigned reported;
        if(reported++<8)
            fprintf(stderr,"[SURFACE] selection failed (%d) fmt=%08X color=%08X zeta=%08X clip=%ux%u+%u+%u pitch=%u/%u resolved=%08X/%08X; refusing main fallback\n",
                result,s_gpu.format,s_gpu.color_offset,s_gpu.zeta_offset,
                s_gpu.clip_w,s_gpu.clip_h,s_gpu.clip_x,s_gpu.clip_y,s_gpu.pitch,s_gpu.zeta_pitch,
                s_gpu.color_offset?dma_resolve(s_gpu.color_offset):0,
                s_gpu.zeta_offset?dma_resolve(s_gpu.zeta_offset):0);
        return 0;
    }
    if(selected) {
        static uint32_t seen[32];static unsigned count;
        unsigned i;uint32_t key=surface.color?surface.color:surface.zeta;
        for(i=0;i<count && seen[i]!=key;i++);
        if(i==count && count<32) {
            seen[count++]=key;
            fprintf(stderr,"[SURFACE] isolated %s color=%08X zeta=%08X %ux%u pitch=%u/%u fmt=%08X\n",
                !surface.color?"shadow":((surface.format&15u)==8?"RGBA":"RGB565"),surface.color,surface.zeta,surface.width,surface.height,
                surface.color_pitch,surface.zeta_pitch,surface.format);
        }
    }
    return 1;
}

/* Opt-in movie clipping diagnostic. No guest reads, allocations or renderer
 * mutations. Deduplicate shapes/state (not double-buffer addresses) so intro
 * frames cannot consume the entire preview budget. Own work: djultra64. */
#define TOPSPIN_MOVIE_TRACE_DIAGNOSTIC 1
static void movie_trace_ready(const PgraphReadyVertex *v, uint32_t n)
{
    static int enabled=-1;
    typedef struct {uint32_t shape[16],rs[64];float bounds[8],matrix[16];} Tuple;
    static Tuple seen[16];static unsigned shown;
    Tuple t;unsigned i,j;const Texture *tex=&s_gpu.texs[0];
    if(enabled<0){const char*e=getenv("TOPSPIN_MOVIE_TRACE");enabled=e&&!strcmp(e,"1");}
    if(!enabled||shown==16||!n||!v||!tex->valid||(tex->color!=0x24&&tex->color!=0x25))return;
    memset(&t,0,sizeof t);
    uint32_t shape[16]={s_gpu.clip_x,s_gpu.clip_y,s_gpu.clip_w,s_gpu.clip_h,s_gpu.format,s_gpu.pitch,s_gpu.zeta_pitch,
        tex->color,tex->width,tex->height,tex->pitch,tex->addr_u,tex->addr_v,s_gpu.xf_mode,s_gpu.prim,n};
    memcpy(t.shape,shape,sizeof shape);memcpy(t.rs,s_rs,sizeof t.rs);memcpy(t.matrix,s_gpu.fixed_composite,sizeof t.matrix);
    unsigned finite=0;
    for(i=0;i<n;i++){
        const float a[4]={v[i].x,v[i].y,v[i].u,v[i].v};
        if(!isfinite(a[0])||!isfinite(a[1])||!isfinite(a[2])||!isfinite(a[3]))continue;
        for(j=0;j<4;j++){if(!finite||a[j]<t.bounds[j])t.bounds[j]=a[j];if(!finite||a[j]>t.bounds[j+4])t.bounds[j+4]=a[j];}finite++;
    }
    for(i=0;i<shown;i++)if(!memcmp(&seen[i],&t,sizeof t))return;
    seen[shown++]=t;
    const float *scale=nv2a_vsh_constant(58),*offset=nv2a_vsh_constant(59);
    fprintf(stderr,"[MOVIE-PB] tuple=%u flip=%u draw=%u prim=%u vertices=%u finite=%u rt=%08X zeta=%08X fmt=%08X pitch=%u/%u clip=%ux%u+%u+%u bbox=%g,%g..%g,%g uv=%g,%g..%g,%g tex=%08X fmt=%02X size=%ux%u pitch=%u row=%u addr=%u/%u xf=%u matrixKnown=%04X shader=%08X control=%08X key=%08X\n",
        shown,s_gpu.flips,s_gpu.draws,s_gpu.prim,n,finite,s_gpu.color_offset,s_gpu.zeta_offset,s_gpu.format,s_gpu.pitch,s_gpu.zeta_pitch,
        s_gpu.clip_w,s_gpu.clip_h,s_gpu.clip_x,s_gpu.clip_y,t.bounds[0],t.bounds[1],t.bounds[4],t.bounds[5],t.bounds[2],t.bounds[3],t.bounds[6],t.bounds[7],
        tex->offset,tex->color,tex->width,tex->height,tex->pitch,linear_row_texels(tex),tex->addr_u,tex->addr_v,s_gpu.xf_mode,s_gpu.fixed_composite_written,
        s_gpu.rc.stage_program,s_gpu.texture_control[0],s_gpu.texture_key[0]);
    fprintf(stderr,"  movie-pb viewport scale=%g,%g,%g,%g offset=%g,%g,%g,%g rs300..3fc=",scale[0],scale[1],scale[2],scale[3],offset[0],offset[1],offset[2],offset[3]);
    for(i=0;i<64;i++)fprintf(stderr,"%s%08X",i?",":"",t.rs[i]);
    fprintf(stderr," matrix=");for(i=0;i<16;i++)fprintf(stderr,"%s%g",i?",":"",t.matrix[i]);
    fprintf(stderr,"\n");
    for(i=0;i<n&&i<4;i++)fprintf(stderr,"  movie-pb v%u xyzw=%g,%g,%g,%g uv=%g,%g rawUVderived=%g,%g color=%08X\n",i,v[i].x,v[i].y,v[i].z,v[i].w,v[i].u,v[i].v,
        v[i].u*linear_row_texels(tex),v[i].v*tex->height,v[i].color);
}

static void draw_primitive(void)
{
    float v[4];
    uint32_t i;

    if (!s_gpu.prim || !s_gpu.idx_count)
        return;
    attempted_vertices = s_gpu.idx_count;
    pgraph_replay_counters()->count[PB_VERTICES] += s_gpu.idx_count;
    rejected_reason = PB_SHORT_BATCH;
    int history_routed=route_guest_surface();
    history_record(PB_HISTORY_DRAW,NV097_SET_BEGIN_END,s_gpu.prim,history_routed);
    if (!history_routed) {
        rejected_reason = PB_ROUTE;
        return;
    }
    /* Texture color keys precede dependent texture stages, independently of
     * alpha testing and blending. Never invent an unobserved key value. */
    for(unsigned stage=0;stage<4;stage++)
        pgraph_d3d11_set_texture_control_state(stage,s_gpu.texture_control[stage],
            s_gpu.texture_key[stage],(int)s_gpu.texture_key_known[stage]);
    /* Forward the title's raw NV097 bias in its zeta units. The host chooses
     * its depth representation after target selection and converts units. */
    float polygon_factor,polygon_units;
    uint32_t factor_bits=RS(0x384),unit_bits=RS(0x388);
    memcpy(&polygon_factor,&factor_bits,sizeof polygon_factor);
    memcpy(&polygon_units,&unit_bits,sizeof polygon_units);
    pgraph_d3d11_set_polygon_offset_state(RS(0x338)!=0,polygon_factor,polygon_units);
    pgraph_d3d11_set_fog(s_gpu.fog_enable,s_gpu.fog_mode,s_gpu.fog_color,s_gpu.fog_param[0],s_gpu.fog_param[1]);
    s_texture_alias_failed=0;
    s_gpu.draws++;
    if ((s_gpu.draws % 200) == 0 && !runtime_quiet_enabled())
        fprintf(stderr, "  [GPU] draw #%u\n", s_gpu.draws);
    s_gpu.verts += s_gpu.idx_count;

    /* How many batches carry coordinates at all, and what range they span.
     * A pipeline that decodes perfectly and draws nothing is indistinguishable
     * from one that never ran, unless the vertices themselves are measured. */
    if (vertex_report_enabled()) {
        float p[4];
        if (fetch_attr(&s_gpu.attr[0], s_gpu.idx[0], p)) {
            if (p[0] != 0.0f || p[1] != 0.0f || p[2] != 0.0f) {
                s_gpu.nonzero_draws++;
                if (p[0] < s_gpu.min_x) s_gpu.min_x = p[0];
                if (p[0] > s_gpu.max_x) s_gpu.max_x = p[0];
                if (p[1] < s_gpu.min_y) s_gpu.min_y = p[1];
                if (p[1] > s_gpu.max_y) s_gpu.max_y = p[1];
            }
        }
    }

    {
        if (s_ftrace == 2) {
            fprintf(stderr, "[FTRACE] %s prim %u n %u surf %08X %ux%u+%u+%u"
                    " pitch %u | tex %s %08X %ux%u fmt %02X | blend %u %X/%X"
                    " eq %X | z test %u func %X mask %u\n",
                    (s_gpu.xf_mode & 3) == 2 ? "PRG" : "FIX", s_gpu.prim,
                    s_gpu.idx_count, s_gpu.color_offset, s_gpu.clip_w,
                    s_gpu.clip_h, s_gpu.clip_x, s_gpu.clip_y, s_gpu.pitch,
                    s_gpu.texs[0].valid ? "on" : "off", s_gpu.texs[0].offset,
                    s_gpu.texs[0].width, s_gpu.texs[0].height, s_gpu.texs[0].color,
                    s_gpu.blend_enable, s_gpu.blend_sfactor,
                    s_gpu.blend_dfactor, s_gpu.blend_equation,
                    s_gpu.depth_test, s_gpu.depth_func, s_gpu.depth_mask);
            if (s_gpu.rc_seen) {
                int st;
                fprintf(stderr, "[FTRACE]     rc stages %u ctl %08X prog %05X fin %08X %08X",
                        s_gpu.rc.control & 0xFF, s_gpu.rc.control,
                        s_gpu.rc.stage_program, s_gpu.rc.final0, s_gpu.rc.final1);
                for (st = 0; st < 4; st++)
                    if ((s_gpu.rc.stage_program >> (st * 5)) & 0x1F)
                        fprintf(stderr, " | t%d %08X %ux%u fmt %02X%s", st,
                                s_gpu.texs[st].offset, s_gpu.texs[st].width,
                                s_gpu.texs[st].height, s_gpu.texs[st].color,
                                s_gpu.texs[st].valid ? "" : " (invalid)");
                fputc(10, stderr);
                for (st = 0; st < (int)(s_gpu.rc.control & 0xFF) && st < 8; st++)
                    fprintf(stderr, "[FTRACE]       s%d icw %08X %08X ocw %08X %08X c %08X %08X%c",
                            st, s_gpu.rc.color_icw[st], s_gpu.rc.alpha_icw[st],
                            s_gpu.rc.color_ocw[st], s_gpu.rc.alpha_ocw[st],
                            s_gpu.rc.factor0[st], s_gpu.rc.factor1[st], 10);
            }
            if ((s_gpu.xf_mode & 3) == 2) {
                uint32_t r;
                for (r = 112; r < 116; r++) {
                    const float *c = nv2a_vsh_constant(r);
                    fprintf(stderr, "[FTRACE]     c[%u] %g %g %g %g%c", r,
                            c[0], c[1], c[2], c[3], 10);
                }
            }
        }
    }

    /* Submit the batch with the state captured before the next command. */
    {
        const uint32_t minimum=pgraph_primitive_minimum(s_gpu.prim);
        if (s_gpu.idx_count >= minimum
                && s_gpu.attr[0].size && s_gpu.attr[0].stride) {
            static PgraphReadyVertex ready[NV_MAX_INDICES];
            uint32_t n = 0, i;
            const int vsh = nv2a_vsh_active();
            /* The guest already folds viewport transforms into oPos. Its
             * surface clip constrains both vertex paths without shrinking
             * the allocation or host viewport. Own integration: djultra64. */
            pgraph_d3d11_set_surface_clip(s_gpu.clip_x, s_gpu.clip_y, s_gpu.clip_w, s_gpu.clip_h);
            {
                /* The batch dump's frame: trace this batch's first vertex
                 * through the program and name its attribute streams. */
                if (batch_dump_flip(s_gpu.flips)) {
                    uint32_t a;
                    fprintf(stderr, "  [BATCH] attrs:");
                    for (a = 0; a < NV_VERTEX_ATTRS; a++)
                        if (s_gpu.attr[a].size)
                            fprintf(stderr, " v%u t%u s%u st%u", a, s_gpu.attr[a].type,
                                    s_gpu.attr[a].size, s_gpu.attr[a].stride);
                    fprintf(stderr, " vsh %d\n", vsh);
                    if (vsh)
                        nv2a_vsh_trace(1);
                }
            }
            /* Repeated vertices can share their result only when the
             * program has no writes visible to the next invocation. */
            enum { VC_SIZE = 1024 };
            static uint32_t vc_tag[VC_SIZE], vc_gen[VC_SIZE], vc_cur;
            static PgraphReadyVertex vc_val[VC_SIZE];
            static int no_reuse = -1;
            uint32_t used = 0;
            int writes_constants = 0;
#ifdef XBOXRECOMP_VISUAL_EXPORT
            const int match_program = pc_vk_match_stats(NULL);
#else
            const int match_program = 0;
#endif
            if (vsh)
                used = match_program ? pc_match_vertex_info(NULL,&writes_constants)
                                     : nv2a_vsh_inputs_used(&writes_constants);
            const int independent = vsh && !writes_constants && !batch_dump_flip(s_gpu.flips);
            if (no_reuse < 0)
                no_reuse = getenv("RECOMP_VSH_NO_REUSE") != NULL;
            const int reuse = independent && !no_reuse;
            /* Only prepare the independent vertex streams read by the
             * shader. Sequential constant updates still use the compatibility
             * interpreter before Vulkan submits screen-space geometry. */
            static float    gv[NV_MAX_INDICES * 16 * 4];
            static uint16_t triangles[NV_MAX_INDICES * 3];
            uint16_t *gtri=triangles;
            uint32_t primitive=s_gpu.prim==1?1u:5u;
            uint32_t gnv = 0, gnt = 0;
            float gsu = 1.0f, gsv = 1.0f;
            const int compact = independent && compact_program_indices();
            int gpu = independent &&
                      (compact || (s_gpu.prim >= 5 && s_gpu.prim <= 10) || s_gpu.prim == 1) &&
                      pgraph_d3d11_program_usable(used, s_gpu.prim == 1);
            if (gpu) {
                static uint32_t gather_serial;
                int sample = (++gather_serial & 31u) == 0;
                uint64_t begin = sample ? pc_commands_now() : 0;
                static uint32_t gm_tag[VC_SIZE], gm_gen[VC_SIZE], gm_cur;
                static uint16_t gm_val[VC_SIZE];
                static uint32_t source[NV_MAX_INDICES];
                uint32_t maximum = 0;
                static uint16_t lidx[NV_MAX_INDICES];
                uint32_t k, cnt = s_gpu.idx_count < NV_MAX_INDICES ? s_gpu.idx_count : NV_MAX_INDICES;
                /* Input layout is constant for this draw. Write the upload's
                 * packed stride directly, avoiding a second full-vertex copy. */
                uint32_t per = 0;
                for (k = 0; k < 16; k++)
                    per += (used >> k) & 1;
                if (!per)
                    per = 1;
                if (++gm_cur == 0) {
                    memset(gm_gen, 0, sizeof(gm_gen));
                    gm_cur = 1;
                }
                for (k = 0; k < cnt; k++) {
                    uint32_t vi = s_gpu.idx[k], slot = vi & (VC_SIZE - 1);
                    if (gm_gen[slot] == gm_cur && gm_tag[slot] == vi) {
                        lidx[k] = gm_val[slot];
                        continue;
                    }
                    source[gnv] = vi;
                    if (vi > maximum)
                        maximum = vi;
                    gm_tag[slot] = vi;
                    gm_gen[slot] = gm_cur;
                    gm_val[slot] = (uint16_t)gnv;
                    lidx[k] = (uint16_t)gnv++;
                }
                upload_vertex_stream(gv, source, gnv, maximum, used, per * 4);
                PcReplay *r = pgraph_replay_counters();
                r->count[PB_GATHER_VERTICES] += gnv;
                r->count[PB_GATHER_BYTES] += (uint64_t)gnv * per * 16;
                if (sample) {
                    uint64_t end = pc_commands_now();
                    if (end != PC_FRAME_NS_UNKNOWN && end >= begin) {
                        ++r->count[PB_GATHER_SAMPLES];
                        r->count[PB_GATHER_NS] += end - begin;
                    }
                }
                if(compact && s_gpu.prim!=8 && s_gpu.prim!=9){
                    primitive=s_gpu.prim;
                    gtri=lidx;
                    gnt=cnt;
                    if(primitive==2) gnt-=gnt%2u;
                    if(primitive==5) gnt-=gnt%3u;
                }else switch (s_gpu.prim) {
                case 1:                     /* points: one index each (point sprites) */
                    for (k = 0; k < cnt; k++)
                        gtri[gnt++] = lidx[k];
                    break;
                case 5:
                    for (k = 0; k + 2 < cnt; k += 3) {
                        gtri[gnt++] = lidx[k]; gtri[gnt++] = lidx[k + 1]; gtri[gnt++] = lidx[k + 2];
                    }
                    break;
                case 6:
                    for (k = 0; k + 2 < cnt; k++) {
                        gtri[gnt++] = lidx[k];
                        gtri[gnt++] = lidx[k + 1 + (k & 1u)];
                        gtri[gnt++] = lidx[k + 2 - (k & 1u)];
                    }
                    break;
                case 7: case 10:
                    for (k = 1; k + 1 < cnt; k++) {
                        gtri[gnt++] = lidx[0]; gtri[gnt++] = lidx[k]; gtri[gnt++] = lidx[k + 1];
                    }
                    break;
                case 8:
                    for (k = 0; k + 3 < cnt; k += 4) {
                        gtri[gnt++] = lidx[k]; gtri[gnt++] = lidx[k + 1]; gtri[gnt++] = lidx[k + 2];
                        gtri[gnt++] = lidx[k]; gtri[gnt++] = lidx[k + 2]; gtri[gnt++] = lidx[k + 3];
                    }
                    break;
                case 9:
                    for (k = 0; k + 3 < cnt; k += 2) {
                        gtri[gnt++] = lidx[k]; gtri[gnt++] = lidx[k + 1]; gtri[gnt++] = lidx[k + 3];
                        gtri[gnt++] = lidx[k]; gtri[gnt++] = lidx[k + 3]; gtri[gnt++] = lidx[k + 2];
                    }
                    break;
                default:
                    break;
                }
                if (s_gpu.texs[0].valid && !tex_size_from_format(s_gpu.texs[0].color)
                        && s_gpu.texs[0].width && s_gpu.texs[0].height) {
                    gsu = 1.0f / (float)linear_row_texels(&s_gpu.texs[0]);
                    gsv = 1.0f / (float)s_gpu.texs[0].height;
                }
                /* Programmable draws already have their packed indices. */
                n = gnt ? minimum : 0;
            }
prepare_screen_vertices:
            if (!gpu && reuse && ++vc_cur == 0) {
                memset(vc_gen, 0, sizeof(vc_gen));
                vc_cur = 1;
            }
            for (i = 0; !gpu && i < s_gpu.idx_count && n < NV_MAX_INDICES; i++) {
                uint32_t vi = s_gpu.idx[i];
                float pos[4], uv[4];
                if (vsh) {
                    float in[16][4];
                    NvVshOutput o;
                    uint32_t a, slot = vi & (VC_SIZE - 1);
                    if (reuse && vc_gen[slot] == vc_cur && vc_tag[slot] == vi) {
                        ready[n++] = vc_val[slot];
                        continue;
                    }
                    for (a = 0; a < 16; a++) {
                        if (!((used >> a) & 1)) {
                            in[a][0] = in[a][1] = in[a][2] = 0.0f;
                            in[a][3] = 1.0f;
                        } else if (!fetch_attr(&s_gpu.attr[a], vi, in[a])) {
                            nv2a_vsh_current((int)a, in[a]);
                        }
                    }
                    if (!mesh_vertex_run((const float (*)[4])in,&o))
                        break;
                    uv[0] = o.t0[0];
                    uv[1] = o.t0[1];
                    if (s_gpu.texs[0].valid && !tex_size_from_format(s_gpu.texs[0].color)
                            && s_gpu.texs[0].width && s_gpu.texs[0].height) {
                        uv[0] /= (float)linear_row_texels(&s_gpu.texs[0]);
                        uv[1] /= (float)s_gpu.texs[0].height;
                    }
                    ready[n].x = o.pos[0];
                    ready[n].y = o.pos[1];
                    ready[n].z = o.pos[2];
                    ready[n].w = o.pos[3];
                    ready[n].fog = d3d8_nv_fog_factor(o.fog,s_gpu.fog_enable,s_gpu.fog_mode,s_gpu.fog_param[0],s_gpu.fog_param[1]);
                    ready[n].u = uv[0];
                    ready[n].v = uv[1];
                    {
                        float c[4];
                        int k;
                        for (k = 0; k < 4; k++)
                            c[k] = o.d0[k] < 0.0f ? 0.0f : o.d0[k] > 1.0f ? 1.0f : o.d0[k];
                        ready[n].color = ((uint32_t)(c[3] * 255.0f) << 24)
                                       | ((uint32_t)(c[0] * 255.0f) << 16)
                                       | ((uint32_t)(c[1] * 255.0f) <<  8)
                                       |  (uint32_t)(c[2] * 255.0f);
                    }
                    if (reuse) {
                        vc_tag[slot] = vi;
                        vc_gen[slot] = vc_cur;
                        vc_val[slot] = ready[n];
                    }
                    n++;
                    continue;
                }
                if (!fetch_attr(&s_gpu.attr[0], vi, pos))
                    break;
                /* texcoord_attr(), not slot 9: this title puts position,
                 * texture coordinates and colour in slots 0, 1 and 2 rather
                 * than the NV2A convention, and that helper already falls back
                 * to the format, where a float2 is a texture coordinate and
                 * nothing else. Reading slot 9 found nothing and every quad
                 * drew untextured. */
                if (!fetch_attr(texcoord_attr(), vi, uv))
                    uv[0] = uv[1] = 0.0f;
                /* A linear texture is addressed in texels and Direct3D 11
                 * wants [0,1] (fetch_texcoord has the same rule the other way
                 * round). Passed through as they were, a 640x480 movie frame's
                 * coordinates all clamped to its edge and the whole screen was
                 * one texel's colour. */
                if (s_gpu.texs[0].valid && !tex_size_from_format(s_gpu.texs[0].color)
                        && s_gpu.texs[0].width && s_gpu.texs[0].height) {
                    uv[0] /= (float)linear_row_texels(&s_gpu.texs[0]);
                    uv[1] /= (float)s_gpu.texs[0].height;
                }
                fixed_position_ready(pos, &ready[n]);
                ready[n].fog = fixed_fog_factor(vi,pos);
                ready[n].u     = uv[0];
                ready[n].v     = uv[1];
                ready[n].color = vertex_color(vi);
                n++;
            }
            if (n >= minimum) {
                /* Bind whatever texture this batch was programmed with before
                 * drawing it. The address is already resolved through the DMA
                 * object, so what goes across is a host pointer the translator
                 * can copy from. */
                bind_extra_stages(gpu);
                pgraph_d3d11_set_combiner_state(&s_gpu.rc);
                if (s_gpu.texs[0].valid) {
                    bind_texture_ready(&s_gpu.texs[0]);
                    pgraph_d3d11_set_texture_address(s_gpu.texs[0].addr_u, s_gpu.texs[0].addr_v);
                    pgraph_d3d11_set_texture_filter(s_tex_set[5] ? s_tex_reg[5] : 0);
                } else {
                    pgraph_d3d11_set_texture_ready(0, NULL, 0, 0, 0);
                }
                /* RECOMP_PB_BATCH_DUMP=<flip>: one line per batch of that
                 * frame -- what it samples and the extent of what it sends.
                 * The verbose print shows the first six batches of the run,
                 * which says nothing about a screen minutes in. */
                {
                    static long dump = -2;
                    if (dump == -2) {
                        dump = 0;
                    }
                    if (batch_dump_flip(s_gpu.flips)) {
                        float x0 = ready[0].x, x1 = x0, y0 = ready[0].y, y1 = y0;
                        float u0 = ready[0].u, u1 = u0, v0 = ready[0].v, v1 = v0;
                        float z0 = ready[0].z, z1 = z0;
                        uint32_t k;
                        for (k = 1; k < n; k++) {
                            if (ready[k].z < z0) z0 = ready[k].z;
                            if (ready[k].z > z1) z1 = ready[k].z;
                            if (ready[k].x < x0) x0 = ready[k].x;
                            if (ready[k].x > x1) x1 = ready[k].x;
                            if (ready[k].y < y0) y0 = ready[k].y;
                            if (ready[k].y > y1) y1 = ready[k].y;
                            if (ready[k].u < u0) u0 = ready[k].u;
                            if (ready[k].u > u1) u1 = ready[k].u;
                            if (ready[k].v < v0) v0 = ready[k].v;
                            if (ready[k].v > v1) v1 = ready[k].v;
                        }
                        fprintf(stderr, "  [BATCH] f%u prim %u n %u tex %08X %ux%u p%u fmt %02X v%d"
                                        " x %.1f..%.1f y %.1f..%.1f u %.3f..%.3f v %.3f..%.3f"
                                        " col %08X\n",
                                s_gpu.flips, s_gpu.prim, n, s_gpu.texs[0].offset,
                                s_gpu.texs[0].width, s_gpu.texs[0].height, s_gpu.texs[0].pitch,
                                s_gpu.texs[0].color, s_gpu.texs[0].valid, x0, x1, y0, y1,
                                u0, u1, v0, v1, ready[0].color);
                        fprintf(stderr, "  [BATCH]   z %g..%g surface fmt %08X\n",
                                z0, z1, s_gpu.format);
                        {
                            /* RECOMP_PB_PROBE=x,y[;x,y...]: every triangle of this
                             * batch that covers one of those pixels (up to 8),
                             * with its depth there -- the layers at a point, in
                             * draw order. Triangles with a vertex behind the
                             * camera are left out (their screen positions mean
                             * nothing). */
                            static int probes = -1;
                            static float px[8], py[8];
                            int q;
                            if (probes < 0) {
                                const char *e = getenv("RECOMP_PB_PROBE");
                                probes = 0;
                                while (e && probes < 8 && sscanf(e, "%f,%f", &px[probes], &py[probes]) == 2) {
                                    probes++;
                                    e = strchr(e, ';');
                                    if (e) e++;
                                }
                            }
                            if (probes && n >= 3 && s_gpu.prim >= 5 && s_gpu.prim <= 8) {
                                uint32_t step = (s_gpu.prim == 5) ? 3 : (s_gpu.prim == 8) ? 4 : 1;
                                for (k = 0; k + 2 < n; k += step) {
                                    uint32_t t, nt = (s_gpu.prim == 8 && k + 3 < n) ? 2 : 1;
                                    for (t = 0; t < nt; t++) {
                                        const PgraphReadyVertex *a = &ready[s_gpu.prim == 7 ? 0 : k];
                                        const PgraphReadyVertex *b = &ready[k + 1 + t];
                                        const PgraphReadyVertex *c = &ready[k + 2 + t];
                                        float d = (b->y - c->y) * (a->x - c->x) + (c->x - b->x) * (a->y - c->y);
                                        if (a->w <= 0 || b->w <= 0 || c->w <= 0 || d == 0)
                                            continue;
                                        for (q = 0; q < probes; q++) {
                                            float l0 = ((b->y - c->y) * (px[q] - c->x) + (c->x - b->x) * (py[q] - c->y)) / d;
                                            float l1 = ((c->y - a->y) * (px[q] - c->x) + (a->x - c->x) * (py[q] - c->y)) / d;
                                            float l2 = 1.0f - l0 - l1;
                                            if (l0 < 0 || l1 < 0 || l2 < 0)
                                                continue;
                                            fprintf(stderr, "  [PROBE] f%u at %.0f,%.0f tex %08X tri %u z %.2f"
                                                            " (w %.3f %.3f %.3f) zw %u blend %u stencil %u\n",
                                                    s_gpu.flips, px[q], py[q], s_gpu.texs[0].offset, k,
                                                    (double)(l0 * a->z + l1 * b->z + l2 * c->z),
                                                    a->w, b->w, c->w, RS(0x35C), RS(0x304), RS(0x32C));
                                        }
                                    }
                                }
                            }
                        }
                        fprintf(stderr, "  [BATCH]   cmb ctl %08X stage %08X/%08X f0 %08X %08X f1 %08X %08X"
                                        " cicw %08X %08X cocw %08X %08X aicw %08X %08X aocw %08X %08X"
                                        " spfog %08X %08X%c",
                                s_cmb_c[8], s_cmb_c[12], s_cmb_c[14],
                                s_gpu.rc.factor0[0], s_gpu.rc.factor0[1],
                                s_gpu.rc.factor1[0], s_gpu.rc.factor1[1],
                                s_gpu.rc.color_icw[0], s_gpu.rc.color_icw[1],
                                s_cmb_c[0], s_cmb_c[1],
                                s_gpu.rc.alpha_icw[0], s_gpu.rc.alpha_icw[1],
                                s_gpu.rc.alpha_ocw[0], s_gpu.rc.alpha_ocw[1],
                                s_gpu.rc.final0, s_gpu.rc.final1, 10);
                        {
                            int st;
                            for (st = 1; st < 4; st++) {
                                uint32_t k = (uint32_t)st * 16;
                                if (s_tex_set[k] && s_tex_set[k + 3] && (s_tex_reg[k + 3] & (1u << 30)))
                                    fprintf(stderr, "  [BATCH]   stage %d tex %08X format %08X address %08X"
                                                    " ctl0 %08X ctl1 %08X rect %08X palette %08X (%s)\n",
                                            st, dma_resolve(s_tex_reg[k]), s_tex_reg[k + 1],
                                            s_tex_reg[k + 2], s_tex_reg[k + 3], s_tex_reg[k + 4],
                                            s_tex_reg[k + 7], s_tex_reg[k + 8],
                                            s_tex_set[k + 8] ? "set" : "never set");
                            }
                        }
                        fprintf(stderr, "  [BATCH]   rs atest %u %X/%02X blend %u %X/%X eq %X"
                                        " cmask %08X depth %u %X zw %u stencil %u func %X"
                                        " ref %X rmask %X wmask %X ops %X/%X/%X"
                                        " cull %u %X front %X offset %u %08X %08X"
                                        " blendcolor %08X%s\n",
                                RS(0x300), RS(0x33C), RS(0x340), RS(0x304), RS(0x344),
                                RS(0x348), RS(0x350), RS(0x358), RS(0x30C), RS(0x354),
                                RS(0x35C), RS(0x32C), RS(0x364), RS(0x368), RS(0x36C),
                                RS(0x360), RS(0x370), RS(0x374), RS(0x378),
                                RS(0x308), RS(0x39C), RS(0x3A0),
                                RS(0x338), RS(0x384), RS(0x388), RS(0x34C),
                                s_draw_arrays ? " arrays" : "");
                    }
                }
                /* RECOMP_SKIP_RT_SAMPLE=1: leave out a batch that samples a
                 * surface the title rendered into (surf_holds_texture). Its
                 * contents are already in the back buffer here, where every
                 * surface is drawn; the copy would paint them over black. */
                {
                    static int skip_rt = -1;
                    if (skip_rt < 0)
                        skip_rt = getenv("RECOMP_SKIP_RT_SAMPLE") != NULL;
                    if (skip_rt && s_gpu.texs[0].valid && surf_holds_texture(s_gpu.texs[0].offset)) {
                        static unsigned skipped;
                        ++skipped;
                        if ((skipped & (skipped - 1)) == 0)
                            fprintf(stderr, "  [SURF] skipped a batch sampling render target 0x%08X"
                                            " (#%u)%c", s_gpu.texs[0].offset, skipped, 10);
                        n = 0;
                    }
                }
                /* RECOMP_PB_SKIP_TEX=0xA,0xB: leave out batches that sample
                 * those textures -- to find which pass spoils a picture. */
                {
                    static uint32_t skip_tex[8];
                    static int skip_n = -1;
                    int k;
                    if (skip_n < 0) {
                        const char *e = getenv("RECOMP_PB_SKIP_TEX");
                        skip_n = 0;
                        while (e && *e && skip_n < 8) {
                            char *end;
                            skip_tex[skip_n++] = (uint32_t)strtoul(e, &end, 0);
                            e = (*end == ',') ? end + 1 : "";
                        }
                    }
                    for (k = 0; k < skip_n; k++)
                        if (s_gpu.texs[0].valid && s_gpu.texs[0].offset == skip_tex[k])
                            n = 0;
                }
                {
                    /* RECOMP_TEX_ONLY=1 (experiment): white diffuse, so a batch
                     * shows its texture alone. */
                    static int tex_only = -1;
                    uint32_t k;
                    if (tex_only < 0)
                        tex_only = getenv("RECOMP_TEX_ONLY") != NULL;
                    if (tex_only)
                        for (k = 0; k < n; k++)
                            ready[k].color |= 0x00FFFFFFu;
                }
                if(s_texture_alias_failed) {
                    rejected_reason = PB_ALIAS_DROP;
                    return;
                }
                if (n >= minimum) rejected_reason = PB_BACKEND;
                if (n >= minimum && gpu) {
                    if (probe.open) probe_take_mesh(gv, gnv, used, gtri, gnt);
                    if (between_on) between_draw(gv, gnv, used, primitive, gtri, gnt);
                    /* Uniform pre-RCP homogeneous rebasing only on the
                     * owned packed copy. Capture that same GPU input truth. */
                    int rhw_rebase_exponent = 0;
                    if (s_gpu.prim != 1)
                        nv2a_vsh_rebase_rhw_batch(gv, gnv, used,
                            ((s_gpu.format >> 4) & 15u) == 1u
                                ? 1.0f / 65535.0f : 1.0f / 16777215.0f,
                            &rhw_rebase_exponent);
                    pgraph_d3d11_set_point_mode(s_gpu.prim == 1, s_point_size);
#ifdef XBOXRECOMP_VISUAL_EXPORT
                    uint64_t visual_ticket = 0;
                    if(pb_visual_interested(mesh_program_hash()))
                        visual_ticket=pb_visual_before(mesh_program_hash());
#endif
                    int drawn = pgraph_d3d11_draw_program(primitive,gv,gnv,used,gtri,gnt,gsu,gsv);
                    if (drawn <= 0) {
                        pgraph_d3d11_set_point_mode(0, 0.0f);
                        if (drawn == 0) return;
                        ++pgraph_replay_counters()->count[PB_CPU_FALLBACK];
                        /* No draw was recorded. Transform the original input
                         * stream once and submit the screen-space batch.
                         * Only the packed GPU copy has been rebased. */
                        gpu = 0;
                        n = 0;
                        pgraph_d3d11_set_surface_clip(s_gpu.clip_x, s_gpu.clip_y,
                                                      s_gpu.clip_w, s_gpu.clip_h);
                        goto prepare_screen_vertices;
                    }
                    if(point_capture_on())draw_capture_payload(&s_point_capture,0,gv,gnv,used,gtri,gnt,NULL,0,vsh,rhw_rebase_exponent);
                    hair_capture_payload(gv,gnv,used,gtri,gnt,NULL,0,vsh,rhw_rebase_exponent);
                    crowd_capture_payload(gv, gnv, used, gtri, gnt);
                    stadium_capture_payload(gv, gnv, used, gtri, gnt);
#ifdef XBOXRECOMP_VISUAL_EXPORT
                    if(visual_ticket||vsj_backend_enabled()){
                        uint32_t visual_revision=0,visual_start=0,visual_constants_version=0;
                        const Nv2aVshInstruction*visual_program=nv2a_vsh_program_data(&visual_revision,&visual_start);
                        const float*visual_constants=nv2a_vsh_constants(&visual_constants_version);
                        VfpSource visual_source={0};
                        visual_source.version=VFP_VERSION;visual_source.primitive=s_gpu.prim==1?1u:5u;
                        visual_source.used=used;visual_source.nvertices=gnv;visual_source.nindices=gnt;
                        visual_source.program_start=visual_start;visual_source.program_hash=mesh_program_hash();
                        visual_source.program_revision=visual_revision;visual_source.constant_revision=visual_constants_version;
                        visual_source.original_frame=s_gpu.flips;
                        uint32_t visual_per=0;for(uint32_t a=0;a<16;a++)visual_per+=(used>>a)&1u;
                        if(!visual_per)visual_per=1;
                        visual_source.vertices=gv;visual_source.vertex_bytes=(size_t)gnv*visual_per*4*sizeof(float);
                        visual_source.indices=gtri;visual_source.index_bytes=(size_t)gnt*sizeof(uint16_t);
                        visual_source.program=visual_program?(const uint32_t*)visual_program:NULL;
                        visual_source.program_bytes=136u*4u*sizeof(uint32_t);
                        visual_source.constants=visual_constants;visual_source.constant_bytes=192u*4u*sizeof(float);
                        visual_source.camera.encoding=VFP_CAMERA_BAKED_NV2A;
                        visual_source.camera.viewport[0]=s_gpu.clip_x;visual_source.camera.viewport[1]=s_gpu.clip_y;
                        visual_source.camera.viewport[2]=s_gpu.clip_w;visual_source.camera.viewport[3]=s_gpu.clip_h;
                        memcpy(visual_source.camera.fixed_composite,s_gpu.fixed_composite,sizeof s_gpu.fixed_composite);
                        /* Depth convention and texcoord scale are explicit metadata,
                         * not a fabricated independent camera or simulation tick. */
                        float visual_depth[2]={0.0f,1.0f};
                        memcpy(visual_source.camera.depth_range_bits,visual_depth,sizeof visual_depth);
                        vpli_program_source(&visual_source);
                        if(vsj_backend_enabled())vsj_backend_program_source(&visual_source);
                        if(visual_ticket)pb_visual_record_backend(visual_ticket,&visual_source,gsu,gsv,rhw_rebase_exponent);
                    }
#endif
                    pgraph_d3d11_set_point_mode(0, 0.0f);
                }
                else if (n >= minimum) {
                    if(point_capture_on())draw_capture_payload(&s_point_capture,0,NULL,0,used,NULL,0,ready,n,vsh,0);
                    hair_capture_payload(NULL,0,used,NULL,0,ready,n,vsh,0);
                    if(!vsh)movie_trace_ready(ready,n);
                    if(s_gpu.prim==1) pgraph_d3d11_set_point_mode(1,s_point_size);
                    if (probe.open) probe_screen(ready, n);
                    pgraph_d3d11_draw_ready(s_gpu.prim, ready, n);
                    if(s_gpu.prim==1) pgraph_d3d11_set_point_mode(0,0);
                }
            }
            if (pb_exec_verbose()) {
                /* Which attribute slots the title actually populated. Texture
                 * coordinates read zero out of slot 9, so either they are in
                 * another slot or they never arrive as an array at all, and
                 * the slot map is what separates those two. */
                static int shown;
                if (shown++ < 2) {
                    uint32_t k;
                    for (k = 0; k < NV_VERTEX_ATTRS; k++)
                        if (s_gpu.attr[k].size || s_gpu.attr[k].stride)
                            fprintf(stderr, "  [GPU] attr %2u: off 0x%08X"
                                    " type %u size %u stride %u\n",
                                    k, s_gpu.attr[k].offset, s_gpu.attr[k].type,
                                    s_gpu.attr[k].size, s_gpu.attr[k].stride);
                    fflush(stderr);
                }
            }
        }
    }

    if (pb_exec_verbose()) {
        static int shown;
        if (shown++ < 6) {
            fprintf(stderr, "  [GPU] prim %u, %u indices, pos attr:"
                            " off 0x%08X type %u size %u stride %u\n",
                    s_gpu.prim, s_gpu.idx_count, s_gpu.attr[0].offset,
                    s_gpu.attr[0].type, s_gpu.attr[0].size, s_gpu.attr[0].stride);
            /* The texture stage, for either kind of batch. This used to print
             * only for inline batches, which meant a title drawing through
             * vertex arrays -- Half-Life 2's menu, for one -- showed no
             * texture state at all, and the reason a quad sampled flat was
             * invisible. */
            fprintf(stderr, "  [GPU]   tex: off 0x%08X %ux%u pitch %u"
                            " colour 0x%02X swizzled %d valid %d\n",
                    s_gpu.texs[0].offset, s_gpu.texs[0].width, s_gpu.texs[0].height,
                    s_gpu.texs[0].pitch, s_gpu.texs[0].color,
                    d3d8_format_is_swizzled(s_gpu.texs[0].color), s_gpu.texs[0].valid);
            {
                uint32_t k;
                for (k = 0; k < s_gpu.idx_count && k < 3; k++) {
                    float t[2];
                    if (fetch_texcoord(s_gpu.idx[k], t))
                        fprintf(stderr, "  [GPU]   uv[%u] = %.3f %.3f\n",
                                k, t[0], t[1]);
                }
            }
            /* An inline batch has no guest buffer to go and look at -- the
             * vertices are the payload -- so print the payload too. */
            if (s_gpu.inline_active) {
                uint32_t k;
                fprintf(stderr, "  [GPU]   inline %u dwords:", s_gpu.inline_count);
                for (k = 0; k < s_gpu.inline_count && k < 16; k++)
                    fprintf(stderr, " %08X", s_gpu.inline_buf[k]);
                fprintf(stderr, "\n");
                for (k = 0; k < s_gpu.idx_count && k < 4; k++) {
                    float t[2];
                    if (fetch_texcoord(s_gpu.idx[k], t))
                        fprintf(stderr, "  [GPU]   uv[%u] = %.3f %.3f\n",
                                k, t[0], t[1]);
                }
                fprintf(stderr, "  [GPU]   tex: off 0x%08X %ux%u pitch %u"
                                " colour 0x%02X valid %d\n",
                        s_gpu.texs[0].offset, s_gpu.texs[0].width, s_gpu.texs[0].height,
                        s_gpu.texs[0].pitch, s_gpu.texs[0].color, s_gpu.texs[0].valid);
            }
            {
                /* Every attribute the batch has, not just position. If the
                 * other streams carry data and position does not, the problem
                 * is one buffer rather than the whole vertex path. */
                const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
                uint32_t a, k;
                for (a = 0; a < NV_VERTEX_ATTRS; a++) {
                    const VertexAttr *at = &s_gpu.attr[a];
                    uint32_t nz = 0;
                    if (!at->offset || !at->size)
                        continue;
                    for (k = 0; k < 64; k++)
                        if (mem[at->offset + k]) nz++;
                    fprintf(stderr, "  [GPU]   attr%-2u off 0x%08X type %u"
                                    " size %u stride %-3u  %u/64 bytes set\n",
                            a, at->offset, at->type, at->size, at->stride, nz);
                }
            }
            {
                /* Raw bytes at the array, in case the values read as zero:
                 * that looks the same whether the offset is wrong or the
                 * buffer genuinely has not been filled yet. */
                const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
                uint32_t k;
                fprintf(stderr, "  [GPU]   bytes @0x%08X:", s_gpu.attr[0].offset);
                for (k = 0; k < 32; k++)
                    fprintf(stderr, " %02X", mem[s_gpu.attr[0].offset + k]);
                fprintf(stderr, "\n");
                fprintf(stderr, "  [GPU]   indices:");
                for (k = 0; k < s_gpu.idx_count && k < 8; k++)
                    fprintf(stderr, " %u", s_gpu.idx[k]);
                fprintf(stderr, "\n");
            }
            for (i = 0; i < s_gpu.idx_count && i < 3; i++) {
                if (fetch_attr(&s_gpu.attr[0], s_gpu.idx[i], v))
                    fprintf(stderr, "  [GPU]   v[%u] = %.3f %.3f %.3f %.3f\n",
                            s_gpu.idx[i], v[0], v[1], v[2], v[3]);
            }
        }
    }
}

/* Draw the vertices the title wrote straight into the pushbuffer.
 *
 * INLINE_ARRAY carries no offsets and no indices: the dwords between BEGIN and
 * END *are* the vertex buffer, packed in attribute order using the same
 * SET_VERTEX_DATA_ARRAY_FORMAT registers an ordinary array would use. So the
 * whole batch is describable as a vertex array whose base happens to be that
 * payload, which means synthesising the layout and handing it to the existing
 * path -- rather than a second copy of the topology and rasterisation code.
 *
 * The title's own attribute table is saved and put back: these offsets and
 * strides are ours, and it has not stopped using its.
 *
 * ponytail: each attribute is padded to a whole dword. That is exact for the
 * float and D3DCOLOR formats every inline batch actually uses; a packed
 * sub-dword attribute would need the unpadded layout.
 */
static void draw_inline_array(void)
{
    VertexAttr saved[NV_VERTEX_ATTRS];
    uint32_t off = 0, a, i, vsize, count;

    memcpy(saved, s_gpu.attr, sizeof saved);

    for (a = 0; a < NV_VERTEX_ATTRS; a++) {
        uint32_t bytes;
        if (!s_gpu.attr[a].size)
            continue;
        switch (s_gpu.attr[a].type) {
        case 0:  bytes = 4;                        break;  /* D3DCOLOR   */
        case 2:  bytes = 4 * s_gpu.attr[a].size;   break;  /* float      */
        case 4:  bytes = s_gpu.attr[a].size;       break;  /* ubyte norm */
        case 1:                                            /* short norm */
        case 5:  bytes = 2 * s_gpu.attr[a].size;   break;  /* short      */
        default: bytes = 4 * s_gpu.attr[a].size;   break;
        }
        s_gpu.attr[a].offset = off;
        off += (bytes + 3u) & ~3u;
    }
    vsize = off;
    if (!vsize)
        goto out;

    count = (s_gpu.inline_count * 4) / vsize;
    if (count < pgraph_primitive_minimum(s_gpu.prim) || count > NV_MAX_INDICES)
        goto out;
    for (a = 0; a < NV_VERTEX_ATTRS; a++)
        if (s_gpu.attr[a].size)
            s_gpu.attr[a].stride = vsize;

    for (i = 0; i < count; i++)
        s_gpu.idx[i] = (uint16_t)i;
    s_gpu.idx_count = count;

    s_gpu.inline_active = 1;
    draw_primitive();
    s_gpu.inline_active = 0;

out:
    memcpy(s_gpu.attr, saved, sizeof saved);
    s_gpu.idx_count = 0;
}

/* Submit immediate vertices through the same Vulkan geometry path. The
 * temporary stream holds every attribute as a float4, including standing
 * values. Restore the previous array bindings after the draw. */
static void draw_immediate(void)
{
    VertexAttr saved[NV_VERTEX_ATTRS];
    uint32_t i;

    if (s_gpu.imm_count < pgraph_primitive_minimum(s_gpu.prim))
        return;

    memcpy(saved, s_gpu.attr, sizeof saved);
    memset(s_gpu.attr, 0, sizeof s_gpu.attr);
    /* Offsets are byte offsets into inline_buf here, not guest addresses --
     * fetch_attr reads them that way while inline_active is set, which is
     * also why 0 is a legal offset for position. Every attribute is a float4;
     * the ones the batch never set carry their standing values, as on the
     * GPU. */
    for (i = 0; i < NV_VERTEX_ATTRS; i++) {
        s_gpu.attr[i].type = 2;
        s_gpu.attr[i].size = 4;
        s_gpu.attr[i].offset = i * 16;
        s_gpu.attr[i].stride = IMM_VERTEX_DWORDS * 4;
    }

    for (i = 0; i < s_gpu.imm_count && i < NV_MAX_INDICES; i++)
        s_gpu.idx[i] = (uint16_t)i;
    s_gpu.idx_count = i;

    /* fetch_attr bounds-checks against inline_count dwords. */
    s_gpu.inline_count = s_gpu.imm_count * IMM_VERTEX_DWORDS;
    s_gpu.inline_active = 1;
    draw_primitive();
    s_gpu.inline_active = 0;

    memcpy(s_gpu.attr, saved, sizeof saved);
    s_gpu.idx_count = 0;
    s_gpu.inline_count = 0;
}

/* A vertex is complete: append all 16 attributes in the layout
 * draw_immediate describes. */
static void imm_emit_vertex(void)
{
    uint32_t at = s_gpu.imm_count * IMM_VERTEX_DWORDS;

    if (!s_gpu.prim || at + IMM_VERTEX_DWORDS > NV_MAX_INLINE)
        return;
    memcpy(&s_gpu.inline_buf[at], s_gpu.imm_attr, sizeof s_gpu.imm_attr);
    s_gpu.imm_count++;
}

/* The immediate-mode writes. Returns 1 if `method` was one of them.
 *
 * Split out because it is a range test against five separate bases, and that
 * reads better than five more cases in an already long switch.
 */
/* The immediate-mode attribute methods (xemu pgraph.c SET_VERTEX_DATA*).
 * Each sets an attribute's current value; completing attribute 0 -- the
 * position -- emits a vertex carrying every attribute as it stands. This used
 * to keep position, diffuse and texcoord 0 only, which dropped any quad with
 * a second texture coordinate: Burnout 3 composites its whole 3D scene into
 * the frame with exactly such a quad, and the frame never got the scene. */
static int imm_vertex_method(uint32_t method, uint32_t param)
{
    union { uint32_t u; float f; } v;
    uint32_t attr, c;
    float *a;
    v.u = param;

    if (method >= NV097_SET_VERTEX4F && method < NV097_SET_VERTEX4F + 16) {
        c = (method - NV097_SET_VERTEX4F) / 4;
        s_gpu.imm_attr[0][c] = v.f;
        s_gpu.imm_used |= 1;
        if (c == 3)
            imm_emit_vertex();
        return 1;
    }
    if (method >= NV097_SET_VERTEX3F && method < NV097_SET_VERTEX3F + 12) {
        c = (method - NV097_SET_VERTEX3F) / 4;
        s_gpu.imm_attr[0][c] = v.f;
        s_gpu.imm_used |= 1;
        if (c == 2) {
            s_gpu.imm_attr[0][3] = 1.0f;
            imm_emit_vertex();
        }
        return 1;
    }
    if (method >= NV097_SET_VERTEX_DATA2F_M
            && method < NV097_SET_VERTEX_DATA2F_M + NV_VERTEX_ATTRS * 8) {
        attr = (method - NV097_SET_VERTEX_DATA2F_M) / 8;
        c = ((method - NV097_SET_VERTEX_DATA2F_M) % 8) / 4;
        a = s_gpu.imm_attr[attr];
        a[c] = v.f;
        if (c == 1) {
            a[2] = 0.0f; a[3] = 1.0f;
        }
        s_gpu.imm_used |= (uint16_t)(1u << attr);
        if (attr == 0 && c == 1)
            imm_emit_vertex();
        return 1;
    }
    if (method >= NV097_SET_VERTEX_DATA4F_M
            && method < NV097_SET_VERTEX_DATA4F_M + NV_VERTEX_ATTRS * 16) {
        attr = (method - NV097_SET_VERTEX_DATA4F_M) / 16;
        c = ((method - NV097_SET_VERTEX_DATA4F_M) % 16) / 4;
        s_gpu.imm_attr[attr][c] = v.f;
        s_gpu.imm_used |= (uint16_t)(1u << attr);
        if (attr == 0 && c == 3)
            imm_emit_vertex();
        return 1;
    }
    if (method >= NV097_SET_VERTEX_DATA2S
            && method < NV097_SET_VERTEX_DATA2S + NV_VERTEX_ATTRS * 4) {
        attr = (method - NV097_SET_VERTEX_DATA2S) / 4;
        a = s_gpu.imm_attr[attr];
        a[0] = (float)(int16_t)(param & 0xFFFF);
        a[1] = (float)(int16_t)(param >> 16);
        a[2] = 0.0f; a[3] = 1.0f;
        s_gpu.imm_used |= (uint16_t)(1u << attr);
        if (attr == 0)
            imm_emit_vertex();
        return 1;
    }
    if (method >= NV097_SET_VERTEX_DATA4UB
            && method < NV097_SET_VERTEX_DATA4UB + NV_VERTEX_ATTRS * 4) {
        /* Bytes in register order, x from the low byte (xemu). */
        attr = (method - NV097_SET_VERTEX_DATA4UB) / 4;
        a = s_gpu.imm_attr[attr];
        a[0] = (float)( param        & 0xFF) / 255.0f;
        a[1] = (float)((param >>  8) & 0xFF) / 255.0f;
        a[2] = (float)((param >> 16) & 0xFF) / 255.0f;
        a[3] = (float)( param >> 24        ) / 255.0f;
        s_gpu.imm_used |= (uint16_t)(1u << attr);
        if (attr == 0)
            imm_emit_vertex();
        return 1;
    }
    if (method >= NV097_SET_VERTEX_DATA4S_M
            && method < NV097_SET_VERTEX_DATA4S_M + NV_VERTEX_ATTRS * 8) {
        attr = (method - NV097_SET_VERTEX_DATA4S_M) / 8;
        c = ((method - NV097_SET_VERTEX_DATA4S_M) % 8) / 4;
        a = s_gpu.imm_attr[attr];
        a[c * 2]     = (float)(int16_t)(param & 0xFFFF);
        a[c * 2 + 1] = (float)(int16_t)(param >> 16);
        s_gpu.imm_used |= (uint16_t)(1u << attr);
        if (attr == 0 && c == 1)
            imm_emit_vertex();
        return 1;
    }
    return 0;
}
/* The texture stage registers, all four stages. Stage i's registers are
 * 0x1B00 + 0x40*i onwards; only stage 0 used to be decoded, which was
 * enough for menus drawn one texture at a time and not for a 3D frame that
 * composites its scene through a second stage. */
static void tex_stage_method(uint32_t method, uint32_t param)
{
    uint32_t stage = (method - NV_TEX_FIRST) / 0x40;
    uint32_t reg = NV_TEX_FIRST + ((method - NV_TEX_FIRST) & 0x3F);
    Texture *t = &s_gpu.texs[stage];

    switch (reg) {
    case NV097_SET_TEXTURE_OFFSET:
        /* A DMA-object offset like a surface's: physical, reached through
         * the contiguous window when it names contiguous memory. */
        t->offset = dma_resolve(param);
        break;
    case NV097_SET_TEXTURE_FORMAT:
        t->color = (param >> 8) & 0xFF;
        t->cube = (param >> 2) & 1;
        t->levels = (param >> 16) & 0xF;
        /* A swizzled texture carries its own dimensions here, as log2 in
         * BASE_SIZE_U/V. It has to: IMAGE_RECT describes a linear image, and
         * a title that only uses swizzled textures never sends one. */
        if (tex_size_from_format(t->color)) {
            t->width  = 1u << ((param >> 20) & 0xF);
            t->height = 1u << ((param >> 24) & 0xF);
        }
        break;
    case NV097_SET_TEXTURE_PALETTE:
        /* The low six bits carry the DMA context and the entry count. */
        t->palette = dma_resolve(param & ~0x3Fu);
        t->palette_len = 256u >> ((param >> 2) & 3);
        break;
    case NV097_SET_TEXTURE_ADDRESS:
        /* Four bits per axis. 1 is wrap, 3 clamp-to-edge; mirror and border
         * fall back to clamp, wrong at an edge rather than everywhere. */
        t->addr_u =  param        & 0xF;
        t->addr_v = (param >>  8) & 0xF;
        break;
    case NV097_SET_TEXTURE_CONTROL0:
        s_gpu.texture_control[stage]=param;
        t->disabled = !(param & (1u << 30));
        break;
    case NV097_SET_TEXTURE_CONTROL1:
        t->pitch = param >> 16;          /* linear formats only */
        break;
    case NV097_SET_TEXTURE_IMAGE_RECT:
        t->width  = param >> 16;
        t->height = param & 0xFFFF;
        break;
    case 0x1B14:                                  /* SET_TEXTURE_FILTER */
        t->filter = param;
        break;
    default:
        break;
    }
    tex_update_valid(t);
    record_tex_reg(method, param);
}

/* The PC geometry writer owns the only vertex copy on this route. Format
 * and draw state remain ordered at the original BEGIN and END boundaries. */
static int method_initialized;
int pc_geometry_execute(PcGeometryKind kind,const uint32_t *data,uint32_t words)
{
    if (!method_initialized) return 0;
    if (kind==PC_GEOMETRY_PROGRAM || kind==PC_GEOMETRY_CONSTANTS) {
        int constants=kind==PC_GEOMETRY_CONSTANTS;
        int accepted=constants ? pc_vsh_write_constants(data,words) : pc_vsh_write_program(data,words);
        if (accepted) pgraph_pc_geometry_stats(words,constants);
        return accepted;
    }
    if (!s_gpu.prim) return 0;
    int vertices=kind==PC_GEOMETRY_VERTICES;
    if (!pc_geometry_append(kind,data,words,vertices?s_gpu.inline_buf:s_gpu.idx,
                            vertices?NV_MAX_INLINE:NV_MAX_INDICES,
                            vertices?&s_gpu.inline_count:&s_gpu.idx_count)) return 0;
    if (kind==PC_GEOMETRY_RANGES) s_draw_arrays=1;
    pgraph_pc_geometry_stats(words,vertices);
    return 1;
}

/* Each descriptor is committed once, in submission order. Preserve every
 * supplied field for captures, including the words not yet used for drawing.
 * Partial writes must leave other fields unchanged. In particular a linear
 * FORMAT keeps the previous dimensions until an IMAGE_RECT arrives. */
static int apply_textures(uint32_t first,const uint32_t *data,uint32_t count)
{
    _Static_assert(sizeof s_tex_set == PC_TEXTURE_WORDS, "texture table extent");
    if (!method_initialized || !data || !count ||
        first>=PC_TEXTURE_WORDS || count>PC_TEXTURE_WORDS-first) return 0;
    const uint32_t end=first+count;
    memcpy(s_tex_reg+first,data,count*sizeof(*data));
    memset(s_tex_set+first,1,count);
    while (first<end) {
        const unsigned stage=first/PC_TEXTURE_STRIDE,base=stage*PC_TEXTURE_STRIDE;
        const unsigned lo=first-base,hi=end-base<PC_TEXTURE_STRIDE ? end-base : PC_TEXTURE_STRIDE;
        const uint32_t *binding=s_tex_reg+base;
        PcTextureView *t=&s_gpu.texs[stage];
        if (!lo) t->offset=dma_resolve(binding[0]);
        if (lo<=1 && hi>1) {
            const uint32_t format=binding[1];
            t->color=(format>>8)&255;
            t->cube=(format>>2)&1;
            t->levels=(format>>16)&15;
            if (tex_size_from_format(t->color)) {
                t->width=1u<<((format>>20)&15);
                t->height=1u<<((format>>24)&15);
            }
        }
        if (lo<=2 && hi>2) {
            t->addr_u=binding[2]&15;
            t->addr_v=(binding[2]>>8)&15;
        }
        if (lo<=3 && hi>3) {
            s_gpu.texture_control[stage]=binding[3];
            t->disabled=!(binding[3]&(1u<<30));
        }
        if (lo<=4 && hi>4) t->pitch=binding[4]>>16;
        if (lo<=5 && hi>5) t->filter=binding[5];
        if (lo<=7 && hi>7) {
            t->width=binding[7]>>16;
            t->height=binding[7]&0xffffu;
        }
        if (lo<=8 && hi>8) {
            t->palette=dma_resolve(binding[8]&~0x3fu);
            t->palette_len=256u>>((binding[8]>>2)&3);
        }
        tex_update_valid(t);
        first=base+hi;
    }
    pgraph_pc_geometry_stats(count,1);
    return 1;
}

int pc_textures_execute(uint32_t first,const uint32_t *data,uint32_t count)
{
    return s_ftrace!=2 && apply_textures(first,data,count);
}

/* One material run from the PC command reader, stored where the scalar cases
 * put each word. The draw reads s_gpu.rc; captures and the batch dump also
 * read the 0x1E40.. words from s_cmb_c. */
static int apply_material_state(PcMaterialStateGroup group,uint32_t first,
                              const uint32_t *data,uint32_t count)
{
    if (!method_initialized || !data || !count ||
        (uint32_t)group>=PC_MATERIAL_STATE_GROUPS ||
        first>=pc_material_state_ranges[group].words ||
        count>pc_material_state_ranges[group].words-first) return 0;
    Nv2aCombiner *rc=&s_gpu.rc;
    const uint32_t end=first+count;
    switch (group) {
    case PC_MATERIAL_STATE_ALPHA_INPUTS:
        memcpy(rc->alpha_icw+first,data,count*sizeof(*data));
        break;
    case PC_MATERIAL_STATE_FINAL_INPUTS:
        for (uint32_t i=first;i<end;++i) *(i ? &rc->final1 : &rc->final0)=data[i-first];
        break;
    case PC_MATERIAL_STATE_STAGES: {
        /* Four tables of eight words, in register order. */
        uint32_t *const tables[4]={rc->factor0,rc->factor1,rc->alpha_ocw,rc->color_icw};
        for (uint32_t i=first;i<end;) {
            const uint32_t n=end-i<8u-i%8u ? end-i : 8u-i%8u;
            memcpy(tables[i/8u]+i%8u,data+(i-first),n*sizeof(*data));
            i+=n;
        }
        break;
    }
    case PC_MATERIAL_STATE_FINAL_CONSTANTS:
        for (uint32_t i=first;i<end;++i) *(i ? &rc->final_c1 : &rc->final_c0)=data[i-first];
        break;
    case PC_MATERIAL_STATE_OUTPUTS:
        memcpy(s_cmb_c+first,data,count*sizeof(*data));
        s_cmb_c_known|=(uint16_t)(((1u<<count)-1u)<<first);
        if (first<8u)
            memcpy(rc->color_ocw+first,data,((end<8u ? end : 8u)-first)*sizeof(*data));
        if (end>8u) {                             /* COMBINER_CONTROL */
            rc->control=data[8u-first];
            s_gpu.rc_seen=1;
        }
        break;
    case PC_MATERIAL_STATE_PROGRAM:
        rc->stage_program=data[0];
        s_cmb_c[(0x1E70-0x1E40)/4]=data[0];
        s_cmb_c_known|=(uint16_t)(1u<<((0x1E70-0x1E40)/4));
        break;
    default:
        return 0;
    }
    /* The graphics backend only acknowledges the combiner words from 0x1D60;
     * the lower registers count as ignored, as one call per word would. */
    pgraph_pc_geometry_stats(count,pc_material_state_ranges[group].method>=0x1D60);
    return 1;
}

int pc_material_state_execute(PcMaterialStateGroup group,uint32_t first,
                              const uint32_t *data,uint32_t count)
{
    return s_ftrace!=2 && apply_material_state(group,first,data,count);
}

/* ── 2D copies ─────────────────────────────────────────────────────────
 * Direct3D's CopyRects does not draw. It describes two surfaces to the 2D
 * surface class (NV062, subchannel 3) and starts one copy per rectangle on
 * the blit class (NV09F, subchannel 2). A compressed or swizzled surface is
 * sent as plain runs of bytes, so the copy never needs its texture format.
 *
 * The bytes move here, in command order: a fence behind the copy completes
 * after it, and the title waits for that fence before it reuses either
 * surface. Only memory from the contiguous window is read or written.
 *
 * A source that was drawn on the GPU keeps its pixels in a host image, and
 * guest memory does not have them. Such a copy is left out and counted.
 * RECOMP_PB_BLIT_TRACE=1 lists the copies. Own work: djultra64. */
#define NV062_SET_COLOR_FORMAT                         0x0300
#define     NV062_SET_COLOR_FORMAT_LE_Y8               0x01
#define     NV062_SET_COLOR_FORMAT_LE_R5G6B5           0x04
#define     NV062_SET_COLOR_FORMAT_LE_X8R8G8B8_Z8R8G8B8 0x06
#define     NV062_SET_COLOR_FORMAT_LE_X8R8G8B8         0x07
#define     NV062_SET_COLOR_FORMAT_LE_A8R8G8B8         0x0A
#define     NV062_SET_COLOR_FORMAT_LE_Y32              0x0B
#define NV062_SET_PITCH                                0x0304
#define NV062_SET_OFFSET_SOURCE                        0x0308
#define NV062_SET_OFFSET_DESTIN                        0x030C
#define NV09F_SET_OPERATION                            0x02FC
#define     NV09F_SET_OPERATION_SRCCOPY                3
#define NV09F_CONTROL_POINT_IN                         0x0300
#define NV09F_CONTROL_POINT_OUT                        0x0304
#define NV09F_SIZE                                     0x0308

static struct {
    uint32_t format, pitch, source, target;     /* NV062 */
    uint32_t operation, from, to;               /* NV09F */
    uint32_t done, refused;
} s_blit = { .operation = NV09F_SET_OPERATION_SRCCOPY };

static uint32_t blit_pixel_bytes(uint32_t format)
{
    switch (format) {
    case NV062_SET_COLOR_FORMAT_LE_Y8:     return 1;
    case NV062_SET_COLOR_FORMAT_LE_R5G6B5: return 2;
    case NV062_SET_COLOR_FORMAT_LE_X8R8G8B8_Z8R8G8B8:
    case NV062_SET_COLOR_FORMAT_LE_X8R8G8B8:
    case NV062_SET_COLOR_FORMAT_LE_A8R8G8B8:
    case NV062_SET_COLOR_FORMAT_LE_Y32:    return 4;
    default:                               return 0;
    }
}

/* First byte of a rectangle, or 0 unless all of it is contiguous memory. */
static uint32_t blit_span(uint32_t offset, uint32_t pitch, uint32_t point,
                          uint32_t bytes, uint32_t rows)
{
    uint32_t base = dma_resolve(offset);
    uint64_t first = (uint64_t)base + (uint64_t)(point >> 16) * pitch
                   + (uint64_t)(point & 0xFFFFu) * blit_pixel_bytes(s_blit.format);
    uint64_t end = first + (uint64_t)(rows - 1u) * pitch + bytes;
    if (base < XBOX_CONTIG_BASE ||
        end > (uint64_t)XBOX_CONTIG_BASE + XBOX_CONTIG_SIZE)
        return 0;
    return (uint32_t)first;
}

static void blit_run(uint32_t size)
{
    static int trace = -1;
    const uint32_t width = size & 0xFFFFu, rows = size >> 16;
    const uint32_t bytes = width * blit_pixel_bytes(s_blit.format);
    const uint32_t source_pitch = s_blit.pitch & 0xFFFFu, target_pitch = s_blit.pitch >> 16;
    uint32_t from, to;
    int drawn = 0;

    if (!width || !rows) return;
    from = bytes ? blit_span(s_blit.source, source_pitch, s_blit.from, bytes, rows) : 0;
    to = bytes ? blit_span(s_blit.target, target_pitch, s_blit.to, bytes, rows) : 0;
#ifdef XBOXRECOMP_VISUAL_EXPORT
    drawn = from && d3d8_vk_rt_holds(dma_resolve(s_blit.source));
#endif
    if (trace < 0) trace = getenv("RECOMP_PB_BLIT_TRACE") != NULL;
    if (trace)
        fprintf(stderr, "  [BLIT] %08X -> %08X, %u bytes x %u rows, pitch %u -> %u, "
                "format %u, operation %u, drawn source %d%c",
                from, to, bytes, rows, source_pitch, target_pitch,
                s_blit.format, s_blit.operation, drawn, 10);
    if (!from || !to || drawn || s_blit.operation != NV09F_SET_OPERATION_SRCCOPY) {
        s_blit.refused++;
        return;
    }
    {
        uint8_t *mem = (uint8_t *)xbox_GetMemoryOffset();
        uint32_t row;
        for (row = 0; row < rows; row++)
            memmove(mem + to + (size_t)row * target_pitch,
                    mem + from + (size_t)row * source_pitch, bytes);
    }
    s_blit.done++;
    nv2a_pb_texture_boundary();     /* the target may be a texture seen before */
}

/* 1 when the word belongs to a 2D copy. */
static int blit_method(uint32_t subch, uint32_t method, uint32_t param)
{
    if (subch == 3) switch (method) {
    case NV062_SET_COLOR_FORMAT:  s_blit.format = param; return 1;
    case NV062_SET_PITCH:         s_blit.pitch = param; return 1;
    case NV062_SET_OFFSET_SOURCE: s_blit.source = param; return 1;
    case NV062_SET_OFFSET_DESTIN: s_blit.target = param; return 1;
    } else if (subch == 2) switch (method) {
    case NV09F_SET_OPERATION:     s_blit.operation = param; return 1;
    case NV09F_CONTROL_POINT_IN:  s_blit.from = param; return 1;
    case NV09F_CONTROL_POINT_OUT: s_blit.to = param; return 1;
    case NV09F_SIZE:              blit_run(param); return 1;
    }
    return 0;
}

static void init_command_state(void)
{
    if (!method_initialized) {
        method_initialized = 1;
        s_gpu.color_mask = 0x01010101u;           /* all channels, as reset */
        {
            int i;
            for (i = 0; i < NV_VERTEX_ATTRS; i++)
                s_gpu.imm_attr[i][3] = 1.0f;
            for (i = 0; i < 3; i++)
                s_gpu.imm_attr[3][i] = s_gpu.imm_attr[4][i] = 1.0f;
        }
        s_gpu.min_x = s_gpu.min_y = 1e30f;
        s_gpu.max_x = s_gpu.max_y = -1e30f;
    }
}

static int command_boundary(void)
{
    nv2a_pb_texture_boundary();
#ifdef XBOXRECOMP_VISUAL_EXPORT
    /* RELEASE and PATT_COLOR0 publish the decoder's position. WAIT is
     * ordered by the decoder, GET_REPORT uses the CPU z-pass counter,
     * and software methods and flips have their own acknowledgements.
     * None of these reads back a Vulkan image. */
    if (!pc_vk_guest_complete()) {
        ++pgraph_replay_counters()->count[PB_GUEST_FAILED];
        return 0;
    }
#endif
    return 1;
}

static PcMatchNotify match_notify;
void pc_match_notifications(PcMatchNotify service) { match_notify=service; }

static void notify_owner(uint32_t channel,uint32_t value)
{
    extern void nv2a_pb_stall(void);
    int result=!channel && match_notify ? match_notify(value) : 0;
    if (!result) kernel_nv2a_software_method(channel,0x100,value);
    if (result!=2) nv2a_pb_stall();
}

static PcMatchTimeline match_timeline;
void pc_match_timeline(PcMatchTimeline timeline) { match_timeline=timeline; }

static void sync_marker(unsigned op,uint32_t value)
{
    if (match_timeline) match_timeline(op,value);
    else if (op==PC_SYNC_POSITION) xbox_Nv2aRegWrite(0xfd400b10u,value);
    else xbox_Nv2aSemaphoreRelease(value);
}

static int command_order(uint32_t subch,uint32_t method,uint32_t param)
{
    if ((!subch && (method == 0x1D70 || method == 0x0110 || method == 0x17D0 ||
                    method == NV097_FLIP_INCREMENT_WRITE || method == NV097_FLIP_STALL)) ||
        (subch == 5 && method == 0x0310) || (method == 0x0100 && param)) {
        if (!command_boundary()) return 0;
    }
    if (subch == 0 && method == 0x1D70)
        sync_marker(PC_SYNC_RELEASE,param);
    if (subch == 5 && method == 0x0310)
        sync_marker(PC_SYNC_POSITION,param);

    if (subch == 0 && method == 0x043C)
        s_point_size = (float)(param & 0x1FFu) / 8.0f;

    if (method == 0x0100 && param != 0) {
        if (!subch && (param & 31u) == 1u) {
            frame_interval = (param >> 5) & 7u;
            frame_stage(PC_FRAME_STAGE_REQUESTED, param);
        }
        notify_owner(subch,param);
    }

    return 1;
}

static void submit_primitive(uint32_t param)
{
    if (mid.later) between_later(0);
    if (param) {
        batch_tag = packet;
        batch_indirect = packet_indirect;
        s_gpu.prim = param;
        s_draw_arrays = 0;
        s_gpu.idx_count = 0;
        s_gpu.inline_count = 0;
        s_gpu.imm_count = 0;
    } else {
        PcReplay *r = pgraph_replay_counters();
        uint64_t meshes = r->count[PB_MESH], accepted = meshes + r->count[PB_SCREEN];
        uint64_t masked = r->count[PB_NO_WRITE], alias = r->count[PB_ALIAS_FAILED];
        uint64_t stale = r->count[PB_SHADOW_MISMATCH];
        uint32_t revision;
        nv2a_vsh_constants(&revision);
        tag_draw();
        r->shadow = batch_tag.leg == 3 && batch_tag.phase == PC_TAG_PHASE_REPLAY;
        ++r->count[PB_ATTEMPTS];
        rejected_reason = PB_EMPTY;
        attempted_vertices = 0;
        probe_enter();
        /* Three ways a batch can have arrived, and only one is in use at
         * a time: vertices completed by SET_VERTEX4F, a payload written
         * with INLINE_ARRAY, or indices into the title's own arrays. */
        if (s_gpu.imm_count)
            draw_immediate();
        else if (s_gpu.inline_count)
            draw_inline_array();
        else
            draw_primitive();
        probe_leave(r->count[PB_MESH] + r->count[PB_SCREEN] != accepted);
        observe_batch(r, accepted, meshes, masked, alias, stale, revision);
#ifdef XBOXRECOMP_VISUAL_EXPORT
        if (batch_tag.flags & PC_TAG_MIXED) pc_vk_tag_draws(&packet);
#endif
        s_gpu.prim = 0;
        s_gpu.inline_count = 0;
        s_gpu.imm_count = 0;
    }
}

static void finish_frame(void)
{
    if(point_capture_on())draw_capture_finish(&s_point_capture,0);
    if(hair_capture_on())draw_capture_finish(&s_hair_capture,1);
    s_gpu.completed_color=s_gpu.color_offset?dma_resolve(s_gpu.color_offset):0;
    s_gpu.display_pending=1;
    pgraph_d3d11_stage_surface(s_gpu.completed_color);
    s_gpu.flip_write = s_gpu.flip_modulo
                     ? (s_gpu.flip_write + 1) % s_gpu.flip_modulo
                     : s_gpu.flip_write + 1;
    if(nv2a_flip_enabled()) {
        nv2a_flip_increment_write();
        s_gpu.flip_write=pc_flip_index(1);
    }
    s_gpu.flips++;
    frame_stage(PC_FRAME_STAGE_COMPLETED, 0);
    frame_trace_flip();
    return;
}

static void present_frame(void)
{
    if(point_capture_on())draw_capture_finish(&s_point_capture,0);
    if(hair_capture_on())draw_capture_finish(&s_hair_capture,1);
    if (s_ftrace == 2)
        fprintf(stderr, "[FTRACE] FLIP_STALL presenting %08X (color now %08X)%c",
                s_gpu.display_pending?s_gpu.completed_color:s_gpu.color_offset,
                s_gpu.color_offset, 10);
    /* The stall ends when the buffer being read is the one just finished,
     * which on the console is the next vertical blank: a title presenting
     * with an interval of one runs at 60 frames a second because its GPU
     * does. Ended at once, the executor flipped as fast as it could, and
     * the title's frame clock with it -- an optimised build ran a fight's
     * round clock 1.3 times real time. Paced to RECOMP_FLIP_HZ (60; 0 = no
     * wait) on the host's performance counter. */
    if(nv2a_flip_enabled()) {
        /* The guest's vblank handler advances READ_3D via PGRAPH MMIO.
         * A busy scanout buffer cannot be reused until that ack arrives.
         * Publish releases already read before stopping the executor. */
        xbox_Nv2aReleasePump(1);
        /* Not after the wait: the image is due as soon as it ends. */
        pc_vk_finish_draws();
        frame_stage(PC_FRAME_STAGE_STALLED, 0);
        flip_wait_enter();
        if (between_mode()) between_show(&staged);
        between_later_wait(&staged);
        if (mid.home.id)
            between_return(&staged, requested && completed && s_gpu.display_pending &&
                           !have_draws && !have_indirect_draws && !s_gpu.prim ? s_gpu.completed_color : 0);
        const int waited = nv2a_flip_stalled();
        nv2a_flip_wait();
        if (between_use) between_released(&staged, waited);
        s_gpu.flip_read=pc_flip_index(0);
    } else {
        frame_stage(PC_FRAME_STAGE_STALLED, 0);
        flip_wait_enter();
        flip_pace();
        s_gpu.flip_read = s_gpu.flip_write;
    }
    QueryPerformanceCounter(&flip_left);
    frame_stage(PC_FRAME_STAGE_RELEASED, 0);
    /* And this is a completed swap, which is what a title's own swap
     * counter counts -- see xbox_Nv2aFrameCounterFlip. */
    xbox_Nv2aFrameCounterFlip();

    /* End of frame is where the translator presents what it batched. */
    {
        /* The host owns the swap chain, so it presents. Keep this
         * history available through its synchronous post-Present
         * callback; a black-frame trigger dumps this exact image. */
        const uint32_t offset=s_gpu.color_offset;
        const uint32_t completed_color=s_gpu.display_pending?s_gpu.completed_color:
            (offset?dma_resolve(offset):0);
        s_gpu.display_pending=0;
#ifdef XBOXRECOMP_VISUAL_EXPORT
        vsj_backend_boundary(VSJ_SCENE_COMPLETED_TARGET,s_gpu.flips,completed_color);
#endif
        pgraph_d3d11_present_surface(completed_color);
        history_record(PB_HISTORY_PRESENT,NV097_FLIP_STALL,completed_color,1);
        extern void pgraph_d3d11_frame_end_tagged(void (*before_present)(void));
        pgraph_d3d11_frame_end_tagged(before_host_present);
        if (between_use) between_presented(&staged);
        nv2a_pb_cost_state(PC_EXEC_BUSY);
        staged = (PcFrameTag){0};
        completed = requested = 0;
        history_present_complete();
        s_hair_completed_pending=0;
    }
    if (pb_exec_verbose()) {
        static unsigned n;
        if (n++ < 8) {
            fprintf(stderr, "  [GPU] flip %u: read=%u write=%u\n",
                    s_gpu.flips, s_gpu.flip_read, s_gpu.flip_write);
            fflush(stderr);
        }
    }
    return;
}

static void write_report(uint32_t param)
{
    /* The GPU's answer to a visibility test: 16 bytes at the report
     * DMA offset -- a timestamp, the pixel count, and 0 for "done".
     * Never written, a title polling it (D3D's GetVisibilityTestResult
     * starts the slot at 0xFFFFFFFF) sees every test incomplete. Burnout
     * 3 culls its world with these, so the race's main view drew only
     * the sky while the cube-map passes, which do not test, drew it all.
     * The report DMA object starts at physical 0 here, as D3D sets it. */
    uint8_t *mem = (uint8_t *)xbox_GetMemoryOffset();
    uint32_t at = dma_resolve(param & 0x00FFFFFFu);
    uint64_t stamp = (uint64_t)s_gpu.reports++ * 1000u;
    static int trace_reports = -1;
    if (trace_reports < 0) trace_reports = getenv("RECOMP_REPORT_TRACE") != NULL;
    if (trace_reports) {
        static unsigned shown;
        if (shown++ < 32)
            fprintf(stderr, "  [REPORT] param=%08X resolved=%08X count=%u\n",
                    param, at, s_gpu.zpass_count);
    }
    memcpy(mem + at, &stamp, 8);
    memcpy(mem + at + 8, &s_gpu.zpass_count, 4);
    memset(mem + at + 12, 0, 4);
}

static void scene_color_offset(uint32_t param)
{
    if (s_ftrace == 2)
        fprintf(stderr, "[FTRACE] color offset -> %08X%c", param, 10);
    s_gpu.color_offset = param;
    if(rjp_enabled()){
        extern volatile uint32_t g_pb_live_va;
        uint32_t resolved=param?dma_resolve(param):0,base,size;uint64_t epoch=0;
        if(resolved)(void)xbox_ContiguousEpoch(resolved,1,&base,&size,&epoch);
        (void)rjp_target(g_pb_live_va,resolved,epoch);
    }
    surf_note_target(dma_resolve(param));
    if (batch_dump_flip(s_gpu.flips))
        fprintf(stderr, "  [BATCH] f%u colour surface -> 0x%08X%c", s_gpu.flips,
                dma_resolve(param), 10);
}

static void set_surface(uint32_t method,uint32_t param)
{
    switch (method) {
    case NV097_SET_SURFACE_CLIP_HORIZONTAL:
        s_gpu.clip_x = param & 0xFFFF;
        s_gpu.clip_w = (param >> 16) & 0xFFFF;
        break;
    case NV097_SET_SURFACE_CLIP_VERTICAL:
        s_gpu.clip_y = param & 0xFFFF;
        s_gpu.clip_h = (param >> 16) & 0xFFFF;
        if (batch_dump_flip(s_gpu.flips))
            fprintf(stderr, "  [BATCH] f%u surface clip %ux%u+%u+%u\n", s_gpu.flips,
                    s_gpu.clip_w, s_gpu.clip_h, s_gpu.clip_x, s_gpu.clip_y);
        break;
    case NV097_SET_SURFACE_FORMAT:
        s_gpu.format = param;
        break;
    case NV097_SET_SURFACE_PITCH:
        s_gpu.pitch = param & 0xFFFF;      /* colour pitch; zeta is the top half */
        s_gpu.zeta_pitch = param >> 16;
        break;
    case NV097_SET_SURFACE_COLOR_OFFSET:
        scene_color_offset(param);
        break;
    case 0x0214: s_gpu.zeta_offset=param; break;
    }
}

#ifdef XBOXRECOMP_VISUAL_EXPORT
#include "pc_match_execute.inc"
#endif

void nv2a_pb_exec_method(uint32_t subch, uint32_t method, uint32_t param)
{
    init_command_state();
    /* Bring-up: the first parameters each surface method carries. A wrong
     * pitch or clip is indistinguishable from a method never arriving unless
     * the values are visible. */
    if (pb_exec_verbose()) {
        static int shown[8];
        int slot = -1;
        switch (method) {
        case NV097_SET_SURFACE_CLIP_HORIZONTAL: slot = 0; break;
        case NV097_SET_SURFACE_CLIP_VERTICAL:   slot = 1; break;
        case NV097_SET_SURFACE_FORMAT:          slot = 2; break;
        case NV097_SET_SURFACE_PITCH:           slot = 3; break;
        case NV097_SET_SURFACE_COLOR_OFFSET:    slot = 4; break;
        case NV097_SET_COLOR_CLEAR_VALUE:       slot = 5; break;
        case NV097_CLEAR_SURFACE:               slot = 6; break;
        default: break;
        }
        if (slot >= 0 && shown[slot]++ < 4)
            fprintf(stderr, "  [GPU] subch %u method 0x%04X param 0x%08X\n",
                    subch, method, param);
    }

    if (s_ftrace == 2) {
        /* RECOMP_FRAME_TRACE_METHODS: every method of the traced frame,
         * less the bulk (vertex data, program and constant uploads). */
        static int all = -1;
        if (all < 0)
            all = getenv("RECOMP_FRAME_TRACE_METHODS") != NULL;
        if (all && !(method >= 0x1800 && method < 0x1A00)
            && !(method >= 0x0B00 && method < 0x0C00))
            fprintf(stderr, "[FTRACE]   m %u:%04X = %08X%c", subch, method,
                    param, 10);
    }
    /* Send every subchannel to the graphics backend before filtering the
     * state the title-specific decoder needs to keep locally. */
    {
        int allowed=1;
        if(subch==0 && method==NV097_CLEAR_SURFACE) {
            allowed=route_guest_surface();
            history_record(PB_HISTORY_CLEAR,method,param,allowed);
        }
        if(allowed)pgraph_d3d11_method((int)subch, method, param);
    }
    if (subch == 0 && fixed_transform_method(method, param))
        return;
    if (subch == 0 && method >= 0x300 && method <= 0x3FC)
        RS(method) = param;
    if (subch == 0 && method >= 0x1E40 && method <= 0x1E7C) {
        s_cmb_c[(method - 0x1E40) / 4] = param;
        s_cmb_c_known |= (uint16_t)(1u<<((method-0x1E40)/4));
    }

    /* A NOP with a parameter is a software method: the GPU raises PGRAPH's
     * notify interrupt for it, and Direct3D waits on what its handler does.
     * See kernel_nv2a_software_method. */
    /* A fence, in the two methods Direct3D uses for one (Def Jam:
     * sub_0021EB90): the semaphore release that writes the reference, and
     * the NV04 pattern colour it reads back from PATT_COLOR0. Run in order,
     * so a fence completes when the executor passes it, not when the title
     * submits it. */
    if (!command_order(subch,method,param)) return;
    if (subch == 0 && method >= NV_TEX_FIRST && method <= NV_TEX_LAST) {
        tex_stage_method(method, param);
        return;
    }
    if (subch != 0) {                      /* 3D class lives on subchannel 0 */
        if (!blit_method(subch, method, param))
            note_unhandled(method, param);
        return;
    }
    /* Vertex programs, their constants and the transform mode. */
    switch (method) {
    case NV097_SET_SURFACE_CLIP_HORIZONTAL:
    case NV097_SET_SURFACE_CLIP_VERTICAL:
    case NV097_SET_SURFACE_FORMAT:
    case NV097_SET_SURFACE_PITCH:
    case NV097_SET_SURFACE_COLOR_OFFSET:
        set_surface(method,param);
        break;
    case NV097_SET_COLOR_CLEAR_VALUE:
        s_gpu.clear_color = param;
        break;
    case NV097_SET_BLEND_ENABLE:
        s_gpu.blend_enable = param;
        break;
    case NV097_SET_BLEND_EQUATION:
        s_gpu.blend_equation = param;
        break;
    case 0x0358:                                  /* SET_COLOR_MASK */
        s_gpu.color_mask = param;
        break;

    /* Register combiners. */
    case 0x0288: s_gpu.rc.final0 = param; break;  /* SPECULAR_FOG_CW0 */
    case 0x028C: s_gpu.rc.final1 = param; break;  /* SPECULAR_FOG_CW1 */
    case 0x1E20: s_gpu.rc.final_c0 = param; break;/* SPECULAR_FOG_FACTOR */
    case 0x1E24: s_gpu.rc.final_c1 = param; break;
    case 0x1E60:                                  /* COMBINER_CONTROL */
        s_gpu.rc.control = param;
        s_gpu.rc_seen = 1;
        break;
    case 0x1E70: s_gpu.rc.stage_program = param; break;
    case 0x17F8: s_gpu.clip_plane_mode = param; break;

    /* Alpha test and fog. */
    case 0x0300: s_gpu.alpha_test = param; break;
    case 0x033C: s_gpu.alpha_func = param; break;
    case 0x0340: s_gpu.alpha_ref = param; break;
    case 0x02A0: s_gpu.fog_gen = param; break;
    case 0x02A4: s_gpu.fog_enable = param; break;
    case 0x02A8: s_gpu.fog_color = param; break;  /* R in bits 0-7 */
    case 0x029C: s_gpu.fog_mode = param; break;
    case 0x09C0: memcpy(&s_gpu.fog_param[0], &param, 4); break;
    case 0x09C4: memcpy(&s_gpu.fog_param[1], &param, 4); break;
    case 0x17C8:                                  /* CLEAR_REPORT_VALUE */
        s_gpu.zpass_count = 0;
        break;
    case 0x17CC:                                  /* SET_ZPASS_PIXEL_COUNT_ENABLE */
        s_gpu.zpass_enable = param;
        break;
    case 0x17D0: {                                /* GET_REPORT */
        write_report(param);
        break;
    }
    case NV097_SET_BLEND_COLOR:
        s_gpu.blend_color = param;
        break;
    case NV097_SET_BLEND_FUNC_SFACTOR:
        s_gpu.blend_sfactor = param;
        break;
    case NV097_SET_BLEND_FUNC_DFACTOR:
        s_gpu.blend_dfactor = param;
        break;
    case NV097_CLEAR_SURFACE:
        if (s_ftrace == 2)
            fprintf(stderr, "[FTRACE] clear %X surf %08X %ux%u colour %08X%c",
                    param, s_gpu.color_offset, s_gpu.clip_w, s_gpu.clip_h,
                    s_gpu.clear_color, 10);
        if (batch_dump_flip(s_gpu.flips))
            fprintf(stderr, "  [BATCH] f%u clear 0x%X on surface 0x%08X to 0x%08X%c", s_gpu.flips,
                    param, dma_resolve(s_gpu.color_offset), s_gpu.clear_color, 10);
        ++s_gpu.clears;
        ++pgraph_replay_counters()->count[PB_CLEARS];
        break;

    case NV097_SET_BEGIN_END:
        submit_primitive(param);
        break;
    case NV097_INLINE_ARRAY:
        /* Vertex data, not a pointer to it. Buffered rather than decoded here
         * because the format is only fully known at END. */
        if (s_gpu.prim && s_gpu.inline_count < NV_MAX_INLINE)
            s_gpu.inline_buf[s_gpu.inline_count++] = param;
        break;

    case NV097_ARRAY_ELEMENT16:
        /* Two 16-bit indices per parameter word. */
        if (s_gpu.prim && s_gpu.idx_count + 2 <= NV_MAX_INDICES) {
            s_gpu.idx[s_gpu.idx_count++] = (uint16_t)(param & 0xFFFF);
            s_gpu.idx[s_gpu.idx_count++] = (uint16_t)(param >> 16);
        } else if (s_gpu.prim) {
            /* A batch longer than the index buffer loses its tail. Say so:
             * a silently shortened mesh looks like a modelling choice. */
            static unsigned over;
            ++over;
            if ((over & (over - 1)) == 0)
                fprintf(stderr, "  [GPU] batch over %d indices truncated (prim %u, #%u)\n",
                        NV_MAX_INDICES, s_gpu.prim, over);
        }
        break;
    case NV097_ARRAY_ELEMENT32:
        /* One index per word. Direct3D sends an odd count's last index this
         * way after the pairs above; dropped, every odd-length strip lost
         * its final triangle. */
        if (s_gpu.prim && s_gpu.idx_count + 1 <= NV_MAX_INDICES)
            s_gpu.idx[s_gpu.idx_count++] = param;
        break;
    case NV097_DRAW_ARRAYS: {
        /* Vertices straight from the arrays, no indices: count - 1 in the top
         * byte, the first vertex below it (Direct3D's DrawPrimitive; a long
         * run comes as several of these inside one BEGIN/END). Unhandled, the
         * whole batch was dropped -- 10,608 of them in Def Jam's opening
         * cutscene. */
        uint32_t first = param & 0x00FFFFFFu, n = (param >> 24) + 1u, k;
        if (!s_gpu.prim)
            break;
        s_draw_arrays = 1;
        for (k = 0; k < n && s_gpu.idx_count < NV_MAX_INDICES; k++)
            s_gpu.idx[s_gpu.idx_count++] = first + k;
        break;
    }

    case NV097_SET_FLIP_READ:
        if (s_ftrace == 2)
            fprintf(stderr, "[FTRACE] P_READ %u%c", param, 10);
        s_gpu.flip_read = param;
        if(nv2a_flip_enabled()) nv2a_flip_set_read(param);
        return;

    case NV097_SET_FLIP_WRITE:
        if (s_ftrace == 2)
            fprintf(stderr, "[FTRACE] P_WRITE %u%c", param, 10);
        s_gpu.flip_write = param;
        if(nv2a_flip_enabled()) nv2a_flip_set_write(param);
        return;

    case NV097_SET_FLIP_MODULO:
        s_gpu.flip_modulo = param;
        if(nv2a_flip_enabled()) nv2a_flip_set_modulo(param);
        return;

    case NV097_FLIP_INCREMENT_WRITE:
        finish_frame();
        return;
    case NV097_FLIP_STALL:
        present_frame();
        return;

    /* Vertex programs and their constants: forwarded as they arrive. */
    case 0x1E94:                                  /* TRANSFORM_EXECUTION_MODE */
        s_gpu.xf_mode = param;
        break;
    case 0x1E98:                                  /* _PROGRAM_CXT_WRITE_EN */
        nv2a_vsh_set_cxt_write(param);
        break;
    case 0x1E9C:                                  /* _PROGRAM_LOAD */
        nv2a_vsh_set_load_slot(param);
        break;
    case 0x1EA0:                                  /* _PROGRAM_START */
        nv2a_vsh_set_start_slot(param);
        break;
    case 0x1EA4:                                  /* _CONSTANT_LOAD */
        nv2a_vsh_set_constant_load(param);
        break;

    /* Depth. */
    case NV097_SET_CONTROL0: s_gpu.control0 = param; break;
    case 0x030C: s_gpu.depth_test = param; break; /* DEPTH_TEST_ENABLE */
    case 0x0354: s_gpu.depth_func = param; break; /* DEPTH_FUNC */
    case 0x035C: s_gpu.depth_mask = param; break; /* DEPTH_MASK */
    case 0x0214: s_gpu.zeta_offset = param; break;/* SURFACE_ZETA_OFFSET */
    case 0x1D8C: s_gpu.zstencil_clear = param; break; /* ZSTENCIL_CLEAR_VALUE */
    case 0x1D98: s_gpu.clear_rect_h=param;s_gpu.clear_rect_known|=1;break;
    case 0x1D9C: s_gpu.clear_rect_v=param;s_gpu.clear_rect_known|=2;break;

    default:
        if(method>=0x0AE0 && method<0x0AF0) { /* SET_TEXTURE_COLOR_KEY(stage) */
            unsigned stage=(method-0x0AE0)/4;
            s_gpu.texture_key[stage]=param;
            s_gpu.texture_key_known[stage]=1;
            break;
        }
        if (method >= 0x0260 && method < 0x0280) {         /* ALPHA_ICW(i) */
            s_gpu.rc.alpha_icw[(method - 0x0260) / 4] = param;
            break;
        }
        if (method >= 0x0AC0 && method < 0x0AE0) {         /* COLOR_ICW(i) */
            s_gpu.rc.color_icw[(method - 0x0AC0) / 4] = param;
            break;
        }
        if (method >= 0x1E40 && method < 0x1E60) {         /* COLOR_OCW(i) */
            s_gpu.rc.color_ocw[(method - 0x1E40) / 4] = param;
            break;
        }
        if (method >= 0x0AA0 && method < 0x0AC0) {         /* ALPHA_OCW(i) */
            s_gpu.rc.alpha_ocw[(method - 0x0AA0) / 4] = param;
            break;
        }
        if (method >= 0x0A60 && method < 0x0A80) {         /* FACTOR0(i) */
            s_gpu.rc.factor0[(method - 0x0A60) / 4] = param;
            break;
        }
        if (method >= 0x0A80 && method < 0x0AA0) {         /* FACTOR1(i) */
            s_gpu.rc.factor1[(method - 0x0A80) / 4] = param;
            break;
        }
        /* SET_VIEWPORT_OFFSET / _SCALE. The GPU keeps these in the constant
         * file, at c[59] and c[58] -- exactly where the D3D epilogue reads
         * them -- so they are constants that happen to arrive by method.
         * Dropped, every vertex program put its whole batch at the origin:
         * no 3D anywhere, and a black car on the garage screen. */
        if (method >= 0x0A20 && method < 0x0A30) {
            nv2a_vsh_constant_component(59, (method - 0x0A20) / 4, param);
            break;
        }
        if (method >= 0x0AF0 && method < 0x0B00) {
            nv2a_vsh_constant_component(58, (method - 0x0AF0) / 4, param);
            break;
        }
        if (method >= 0x0B00 && method < 0x0B80) {    /* TRANSFORM_PROGRAM(i) */
            nv2a_vsh_program_word(param);
            break;
        }
        if (method >= 0x0B80 && method < 0x0C00) {    /* TRANSFORM_CONSTANT(i) */
            nv2a_vsh_constant_word(param);
            break;
        }
        if (method >= NV_TEX_FIRST && method <= NV_TEX_LAST)
            record_tex_reg(method, param);
        if (method >= NV097_SET_VERTEX_DATA_ARRAY_OFFSET
                && method < NV097_SET_VERTEX_DATA_ARRAY_OFFSET + NV_VERTEX_ATTRS * 4) {
            /* Decode the address once for both vertex fetch and diagnostics. */
            s_gpu.attr[(method - NV097_SET_VERTEX_DATA_ARRAY_OFFSET) / 4].offset =
                dma_resolve(param);
        } else if (method >= NV097_SET_VERTEX_DATA_ARRAY_FORMAT
                && method < NV097_SET_VERTEX_DATA_ARRAY_FORMAT + NV_VERTEX_ATTRS * 4) {
            VertexAttr *a = &s_gpu.attr[(method - NV097_SET_VERTEX_DATA_ARRAY_FORMAT) / 4];
            a->type   =  param        & 0x0F;
            a->size   = (param >> 4)  & 0x0F;
            a->stride = (param >> 8)  & 0xFF;
        } else if (!imm_vertex_method(method, param)) {
            note_unhandled(method, param);
        }
        break;
    }
    if(method>=NV097_SET_SURFACE_CLIP_HORIZONTAL && method<=0x0214u /* zeta offset */ && !(method&3))
        history_record(PB_HISTORY_TARGET,method,param,1);
}

/* Find where the title actually wrote its quad.
 *
 * The GPU is pointed at a buffer that stays zero, which says the data went
 * somewhere else -- and the only way to find somewhere else is to look for the
 * data. A screen-space quad for a 640x480 target contains 640.0f and 480.0f as
 * floats, which is a distinctive enough pair to search guest RAM for. Whatever
 * address that turns up is where the title's writes are landing, and the
 * difference from the programmed offset is the bug. */
static void find_quad_vertices(void)
{
    const uint32_t W = 0x44200000u;   /* 640.0f */
    const uint32_t H = 0x43F00000u;   /* 480.0f */
    const uint32_t *ram = (const uint32_t *)xbox_GetMemoryOffset();
    uint32_t i, hits = 0;

    fprintf(stderr, "[GPU] searching guest RAM for 640.0f/480.0f pairs...\n");
    for (i = 0x1000 / 4; i < (0x04000000u / 4) - 8 && hits < 12; i++) {
        if (ram[i] != W && ram[i] != H)
            continue;
        /* Both values within a few words of each other: a lone 640.0f is
         * common, the pair much less so. */
        {
            int has_w = 0, has_h = 0;
            uint32_t k;
            for (k = 0; k < 8; k++) {
                if (ram[i + k] == W) has_w = 1;
                if (ram[i + k] == H) has_h = 1;
            }
            if (!has_w || !has_h)
                continue;
        }
        hits++;
        fprintf(stderr, "  [GPU]   0x%08X:", i * 4);
        {
            uint32_t k;
            for (k = 0; k < 8; k++)
                fprintf(stderr, " %08X", ram[i + k]);
        }
        fprintf(stderr, "\n");
        i += 8;
    }
    if (!hits)
        fprintf(stderr, "  [GPU]   none found -- the quad is not in RAM in"
                        " that form\n");
    fflush(stderr);
}

/* Locate NaN-filled transform matrices in guest RAM.
 *
 * A matrix arriving as NaN says the maths went wrong somewhere upstream, and
 * the only way to find where is to find the matrix and watch who writes it.
 * Three consecutive real-indefinite values is a distinctive enough signature:
 * ordinary data does not contain runs of 0xFFC00000. */
static void find_nan_matrices(void)
{
    const uint32_t NAN_NEG = 0xFFC00000u;
    const uint32_t *ram = (const uint32_t *)xbox_GetMemoryOffset();
    uint32_t i, hits = 0;

    fprintf(stderr, "[GPU] searching guest RAM for NaN matrices...\n");
    for (i = 0x1000 / 4; i < (0x04000000u / 4) - 20 && hits < 10; i++) {
        if (ram[i] != NAN_NEG || ram[i + 1] != NAN_NEG || ram[i + 2] != NAN_NEG)
            continue;
        hits++;
        fprintf(stderr, "  [GPU]   0x%08X:", i * 4);
        {
            uint32_t k;
            for (k = 0; k < 16; k++)
                fprintf(stderr, " %08X", ram[i + k]);
        }
        fprintf(stderr, "\n");
        i += 16;
    }
    if (!hits)
        fprintf(stderr, "  [GPU]   none in RAM -- the NaNs are computed into"
                        " registers, not stored\n");
    fflush(stderr);
}

/* Print guest dwords named by RECOMP_PEEK, as hex and as float.
 *
 * Chasing a value backwards means reading it, and a value that is only wrong
 * for one frame in a thousand cannot be caught by stopping. Both
 * interpretations are printed because the question is usually "is this a
 * pointer or a number", and guessing wrong costs a run. */
static void peek_addresses(void)
{
    const char *spec = getenv("RECOMP_PEEK");
    const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
    char buf[256];
    char *tok, *ctx = NULL;

    if (!spec)
        return;
    strncpy(buf, spec, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = 0;
    for (tok = strtok_s(buf, ",", &ctx); tok; tok = strtok_s(NULL, ",", &ctx)) {
        uint32_t va = (uint32_t)strtoul(tok, NULL, 0);
        uint32_t v;
        float f;
        /* The low window, or the contiguous window where physical RAM
         * is mapped. Objects a title allocates for DMA live in the
         * second one, and skipping it silently made this print nothing
         * at all for an address that was perfectly readable. */
        if (!((va >= 0x1000u && va < 0x04000000u)
           || (va >= 0x80000000u && va < 0x84000000u)))
            continue;
        v = *(const uint32_t *)(mem + va);
        memcpy(&f, &v, 4);
        fprintf(stderr, "  [PEEK] 0x%08X = %08X  (%g)\n", va, v, f);
    }
    fflush(stderr);
}

/* Walk a pointer chain and print every step.
 *
 * RECOMP_PEEK_CHAIN="0x1315A8,8,0x10,0" starts at that address, and for each
 * offset dereferences the current pointer and adds it. Following a chain by
 * hand costs one run per level; this costs one run for the whole chain, and
 * prints where it goes wrong when a level is null.
 */
static void peek_chain(void)
{
    const char *spec = getenv("RECOMP_PEEK_CHAIN");
    const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
    char buf[256], *tok, *ctx = NULL;
    uint32_t cur = 0;
    int step = 0;

    if (!spec)
        return;
    strncpy(buf, spec, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = 0;

    for (tok = strtok_s(buf, ",", &ctx); tok; tok = strtok_s(NULL, ",", &ctx)) {
        uint32_t off = (uint32_t)strtoul(tok, NULL, 0);
        if (step == 0) {
            cur = off;
            fprintf(stderr, "  [CHAIN] start 0x%08X\n", cur);
        } else {
            /* Both windows, as peek_addresses reads them: objects a title
             * allocates contiguously live at 0x8xxxxxxx, and a chain that
             * stops at the first of those stops at most of them. */
            if (!((cur >= 0x1000u && cur + 4 < 0x04000000u)
               || (cur >= 0x80000000u && cur + 4 < 0x84000000u))) {
                fprintf(stderr, "  [CHAIN] step %d: 0x%08X is not a guest"
                                " pointer -- chain ends\n", step, cur);
                return;
            }
            cur = *(const uint32_t *)(mem + cur) + off;
            fprintf(stderr, "  [CHAIN] step %d: deref +0x%X -> 0x%08X\n",
                    step, off, cur);
        }
        step++;
    }
    if ((cur >= 0x1000u && cur + 4 < 0x04000000u)
     || (cur >= 0x80000000u && cur + 4 < 0x84000000u))
        fprintf(stderr, "  [CHAIN] final value at 0x%08X = 0x%08X\n",
                cur, *(const uint32_t *)(mem + cur));
    fflush(stderr);
}

void nv2a_pb_exec_report(void)
{
    peek_addresses();
    peek_chain();
    if (getenv("RECOMP_FIND_NAN")) {
        /* Every report, not once: the matrix is fine early on and only turns
         * to NaN later, so a single scan at startup finds nothing and says
         * nothing. */
        find_nan_matrices();
    }
    if (getenv("RECOMP_FIND_QUAD")) {
        static int done;
        if (!done) { done = 1; find_quad_vertices(); }
    }
    int i, j;

    fprintf(stderr, "[GPU] flip %u surface 0x%08X format 0x%X pitch %u clip %ux%u+%u+%u"
                    " clears %u | %u unhandled methods (%d distinct)\n",
            s_gpu.flips, s_gpu.color_offset, s_gpu.format, s_gpu.pitch, s_gpu.clip_w, s_gpu.clip_h,
            s_gpu.clip_x, s_gpu.clip_y, s_gpu.clears,
            s_gpu.unhandled_total, s_unhandled_count);
    fprintf(stderr, "[GPU] draws %u (%u with coordinates), %u indices;"
                    " x %.1f..%.1f  y %.1f..%.1f\n",
            s_gpu.draws, s_gpu.nonzero_draws, s_gpu.verts,
            s_gpu.min_x, s_gpu.max_x, s_gpu.min_y, s_gpu.max_y);
    if (getenv("RECOMP_TEX_STATE")) {
        uint32_t k;
        for (k = 0; k < sizeof s_tex_set / sizeof s_tex_set[0]; k++)
            if (s_tex_set[k])
                fprintf(stderr, "  [TEX] 0x%04X = 0x%08X\n",
                        (unsigned)(NV_TEX_FIRST + k * 4), s_tex_reg[k]);
    }

    /* Top ten by frequency: selection sort over a small table, once every few
     * seconds, is not worth a better algorithm.
     *
     * RECOMP_PB_UNHANDLED_ALL lists every one instead. Ten is the right
     * default -- the tail is a long list of state registers nobody needs to
     * read -- but when a title stops and the question is which method it
     * stopped on, the answer is as likely to be the one seen twice as the
     * one seen a thousand times, and ten hides it. */
    {
        int shown = getenv("RECOMP_PB_UNHANDLED_ALL") ? s_unhandled_count : 10;
    for (i = 0; i < shown && i < s_unhandled_count; i++) {
        int best = i;
        for (j = i + 1; j < s_unhandled_count; j++)
            if (s_unhandled[j].count > s_unhandled[best].count)
                best = j;
        if (best != i) {
            PbUnhandled t = s_unhandled[i];
            s_unhandled[i] = s_unhandled[best];
            s_unhandled[best] = t;
        }
        {
            /* The value as well as the count. A method nobody decoded is
             * a guess until you see what it carried: screen coordinates,
             * a 0..1 texcoord and a packed colour are told apart at a
             * glance, and that is what says which vertex encoding a title
             * is using. */
            union { uint32_t u; float f; } v;
            v.u = s_unhandled[i].last_param;
            fprintf(stderr, "  [GPU]   0x%04X x%-8u last=0x%08X (%.4f)\n",
                    s_unhandled[i].method, s_unhandled[i].count,
                    v.u, v.f);
        }
    }
    }    fflush(stderr);
}
