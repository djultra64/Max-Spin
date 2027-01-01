/*
 * NV2A PGRAPH → D3D11 Translator
 *
 * Intercepts NV2A push buffer method calls and translates them into
 * D3D8→D3D11 rendering commands. This is the core of the GPU translation
 * layer for Xbox static recompilation.
 *
 * The push buffer contains NV2A Kelvin (NV097) methods:
 *   - Surface/viewport setup → D3D11 render target + viewport
 *   - Render state (blend, depth, cull) → D3D11 state objects
 *   - Begin/End draw + Inline vertex data → D3D11 DrawPrimitiveUP
 *   - Texture binding → D3D11 shader resource views
 *   - Clear commands → D3D11 ClearRenderTargetView
 *
 * Vertex formats observed in menus:
 *   5 dwords per vertex: float X, float Y, float U, float V, D3DCOLOR
 *   Drawn as TRIANGLE_STRIP (mode 6)
 *
 * This module is designed to be reusable across Xbox recompilation projects.
 * See: https://github.com/sp00nznet/xboxrecomp
 */

#ifndef NV2A_PGRAPH_D3D11_H
#define NV2A_PGRAPH_D3D11_H

#include <stdint.h>
#include "../d3d/pc_vulkan.h"
#include "texture_pack.h"
#include "../kernel/nv2a_combiner.h"

/* Initialize the PGRAPH→D3D11 translator. Call after D3D11 device is created. */
void pgraph_d3d11_init(void);

/* Shut down and release resources. */
void pgraph_d3d11_shutdown(void);
int pgraph_d3d11_try_texture_pack(const RecompTextureSource *source,
                                RecompTextureSample sample, void *user);

/* Process an NV2A PGRAPH method call. Called from push buffer parser.
 * Returns 1 if handled, 0 if unhandled (caller should log/ignore). */
int pgraph_pc_register_known(uint32_t method);
void pgraph_pc_sampling(uint32_t mapping,uint32_t input);
int pgraph_pc_raster(int subchannel, uint32_t method, uint32_t param);
void pgraph_pc_clip(uint32_t horizontal,uint32_t vertical);
void pgraph_pc_depth_range(int short_depth);
void pgraph_pc_clear_area(uint32_t horizontal,uint32_t vertical);
void pgraph_pc_clear_values(uint32_t depth,uint32_t color);
int pgraph_pc_clear(uint32_t param);
int pgraph_d3d11_method(int subchannel, uint32_t method, uint32_t param);

/* Flush any pending draw commands (call at end of frame). */
void pgraph_d3d11_flush(void);

/* Draw vertices the caller has already fetched and placed in screen space.
 *
 * The inline path above covers titles that carry vertex data in the command
 * stream. Most do not: they point the GPU at attribute arrays in memory and
 * draw by index, and resolving those addresses is the command decoder's job,
 * not the renderer's -- it already tracks the DMA objects they live in. So the
 * decoder fetches, and this draws what it produced.
 *
 * `nv2a_prim_mode` is the NV2A primitive, the value SET_BEGIN_END carries,
 * not a Direct3D one. Quads and quad strips are expanded here, because the
 * hardware has them and Direct3D does not. */
typedef PcVkScreenVertex PgraphReadyVertex;

void pgraph_d3d11_draw_ready(uint32_t nv2a_prim_mode,
                             const PgraphReadyVertex *verts, uint32_t count);

/* Bind the texture the title has programmed, uploading it the first time it is
 * seen. `data` points at the texture in host memory, already resolved by the
 * caller, and `nv2a_format` is the NV2A colour field, which is the Xbox
 * D3DFORMAT code. A zero width or height draws untextured. Cached on the guest
 * address and format, so a texture bound every frame is uploaded once, and
 * re-read now and then so one the title rewrites in place (a movie frame) is
 * uploaded again. `data` may be NULL for a key already uploaded, to bind it
 * without re-reading: for a texture the caller converted itself.
 *
 * Returns 1 if a texture is bound, 0 if the draw will be untextured -- in
 * particular for a NULL `data` whose key is not (or no longer) cached, which
 * the caller answers by converting and passing the data. */
int pgraph_d3d11_set_texture_ready(uint32_t guest_addr, const void *data,
                                   uint32_t width, uint32_t height,
                                   uint32_t nv2a_format);
/* Tightly packed original mip chain, levels1..log2(max(width,height))+1.
 * Single-level API above remains compatible; linear textures do not have mips. */
int pgraph_d3d11_set_texture_mips_ready(uint32_t guest_addr,const void *data,
    uint32_t width,uint32_t height,uint32_t nv2a_format,uint32_t levels);

/* PB decoder only. The epoch is zero for mutable and untracked sources. */
int pgraph_d3d11_set_guest_texture(uint32_t guest_addr,const void *data,
    uint32_t width,uint32_t height,uint32_t nv2a_format,uint32_t levels,uint64_t epoch);

/* Bind an indexed image without folding its palette address into the texture
 * address. On expansion the optional ARGB dump belongs to the caller. */
int pgraph_d3d11_set_indexed_texture_ready(uint32_t guest_addr,const void *indices,
    uint32_t width,uint32_t height,uint32_t palette_addr,const void *palette,
    uint32_t entries,uint32_t **dump);

/* Six original face chains; face_stride retains the full guest allocation
 * alignment even when CONTROL0 limits the levels uploaded for sampling. */
int pgraph_d3d11_set_cube_texture_ready(uint32_t guest_addr,const void *data,
    uint32_t edge,uint32_t format,uint32_t levels,uint32_t face_stride);


/* The same, for a caller that knows its converted data changed: an entry
 * already cached under the key is refilled now, not at the next periodic
 * re-read. */
int pgraph_d3d11_replace_texture_ready(uint32_t guest_addr, const void *data,
                                       uint32_t width, uint32_t height,
                                       uint32_t nv2a_format);

/* The bound texture's addressing, as the title set it (NV097_SET_TEXTURE_
 * ADDRESS, per axis: 1 wrap, 2 mirror, 3 clamp to edge, 4 border, 5 clamp).
 * Call after binding: binding resets both axes to clamp. */
void pgraph_d3d11_set_texture_address(uint32_t nv2a_u, uint32_t nv2a_v);
void pgraph_d3d11_set_texture_filter(uint32_t nv2a_filter);

/* A batch drawn with the current NV2A vertex program run on the GPU (M4e):
 * `verts` holds, per vertex, one float4 for each input the program reads
 * (bit n of `used` = v<n>, ascending); `idx` is a triangle list into them.
 * tex_*_scale multiply texture coordinate 0 (1 / a linear texture's texels).
 * Returns 1 when drawn (or when the batch writes nothing), -1 when this
 * program must take the CPU path. */
/* Texture stage for the next set_texture_ready/set_texture_address (0..3),
 * and a stage emptied. */
void pgraph_d3d11_bind_stage(int stage);
void pgraph_d3d11_unbind_stage(int stage);

/* Immediate, inline and array submissions use the same primitive sizes.
 * Invalid modes cannot produce a complete primitive. */
static inline uint32_t pgraph_primitive_minimum(uint32_t mode)
{
    static const unsigned char required[]={0,1,2,2,2,3,3,3,4,4,3};
    return mode && mode<sizeof required ? required[mode] : UINT32_MAX;
}
void pgraph_d3d11_set_surface_clip(uint32_t x, uint32_t y, uint32_t w, uint32_t h);
/* Resolved guest surfaces. A host selects the actual attachments; NULL restores
 * its main target. Return 1 only when selected, 0 unsupported, -1 failure.
 * Own integration: djultra64. */
#define PGRAPH_RENDER_SURFACE_HAS_CLIP 1
typedef struct {
    uint32_t color,zeta,width,height,color_pitch,zeta_pitch,format;
    /* Surface clip is a draw boundary, not allocation or viewport size.
     * width/height are minimum extents when extent_is_minimum is nonzero. */
    uint32_t clip_x,clip_y,clip_width,clip_height;
    uint32_t extent_is_minimum;
} PgraphRenderSurface;
/* Optional synchronous diagnostic readback of a known guest color image.
 * No callback is installed by default; this is not a texture upload. */
typedef int (*PgraphDiagnosticReadbackCallback)(uint32_t color,void *rgba,uint32_t pitch);
void pgraph_d3d11_set_diagnostic_readback_callback(PgraphDiagnosticReadbackCallback callback);
int pgraph_d3d11_diagnostic_readback(uint32_t color,void *rgba,uint32_t pitch);
typedef int (*PgraphSurfaceCallback)(const PgraphRenderSurface *surface);
void pgraph_d3d11_set_surface_callback(PgraphSurfaceCallback callback);
int pgraph_d3d11_select_surface(const PgraphRenderSurface *surface);
/* stage locks the completed image before the next draw attachment can
 * replace it. present confirms the source at the wait, before frame_end.
 * A standalone wait has no preceding stage. */
typedef void (*PgraphPresentSurfaceCallback)(uint32_t guest_color);
void pgraph_d3d11_set_stage_surface_callback(PgraphPresentSurfaceCallback callback);
void pgraph_d3d11_stage_surface(uint32_t guest_color);
void pgraph_d3d11_set_present_surface_callback(PgraphPresentSurfaceCallback callback);
void pgraph_d3d11_present_surface(uint32_t guest_color);
/* GPU-produced texture aliases take precedence over CPU uploads and packs.
 * Return 1 when bound, 0 unknown, -1 known but invalid/feedback. */
typedef int (*PgraphTextureAliasCallback)(unsigned stage,uint32_t guest_addr,
    uint32_t width,uint32_t height,uint32_t format,uint32_t pitch);
void pgraph_d3d11_set_texture_alias_callback(PgraphTextureAliasCallback callback);
int pgraph_d3d11_try_surface_texture(uint32_t guest_addr,uint32_t width,
                                   uint32_t height,uint32_t format,uint32_t pitch);
typedef void (*PgraphPolygonOffsetCallback)(int enabled,float factor,float units);
void pgraph_d3d11_set_polygon_offset_callback(PgraphPolygonOffsetCallback callback);
void pgraph_d3d11_set_polygon_offset_state(int enabled,float factor,float units);
/* Raw NV097_SET_SHADOW_DEPTH_FUNC (0..7). No synthetic initial value. */
typedef void (*PgraphShadowFuncCallback)(uint32_t function);
void pgraph_d3d11_set_shadow_func_callback(PgraphShadowFuncCallback callback);
/* Forward raw texture shader controls only after both guest methods were seen. */
typedef void (*PgraphTextureShaderControlCallback)(uint32_t dotmapping,
                                                 uint32_t otherstageinput);
void pgraph_d3d11_set_texture_shader_control_callback(
    PgraphTextureShaderControlCallback callback);
typedef void (*PgraphTextureControlCallback)(unsigned stage,uint32_t control,
                                            uint32_t key,int key_known);
void pgraph_d3d11_set_texture_control_callback(PgraphTextureControlCallback callback);
void pgraph_d3d11_set_texture_control_state(unsigned stage,uint32_t control,
                                           uint32_t key,int key_known);
void pgraph_d3d11_set_point_mode(int on, float size);
/* The title's register combiners for the next draws (see the .c). */
void pgraph_d3d11_set_combiners(const uint32_t *a, const uint32_t *b, const uint32_t *c,
                                uint32_t final_c0, uint32_t final_c1);

/* Whether the current program can take the GPU path. */
int pgraph_d3d11_program_usable(uint32_t used,int points);
/* Nonzero when the host accepts the original line, strip and fan indices. */
int pgraph_d3d11_native_topologies(void);

/* 1 consumed (including culled), -1 retry as screen vertices, 0 device lost. */
int pgraph_d3d11_draw_program(uint32_t primitive,const float *verts, uint32_t nverts, uint32_t used,
                              const uint16_t *idx, uint32_t nidx,
                              float tex_u_scale, float tex_v_scale);

/* Set chyron scroll: pass frame counter to animate, 0 to disable.
 * Applies horizontal scroll offset to vertices in the chyron Y band. */
void pgraph_d3d11_set_chyron_scroll(uint32_t frame);

/* The host supplies presentation for its swap chain. */
#define RECOMP_PGRAPH_FRAME_END_CALLBACK 1
void pgraph_d3d11_set_frame_end_callback(void (*callback)(void));
/* A picture between two of the title's. Called on the executor while the
 * newer one waits for its display slot: with 0 to ask whether one may be
 * drawn, with 1 to present it. Returns 1, 0 if not, or -1 if the host is busy
 * with something that this would have to wait for. */
void pgraph_d3d11_set_between_callback(int (*callback)(int present));
int pgraph_d3d11_between_available(void);
int pgraph_d3d11_between(int present);
void pgraph_d3d11_replay_id(uint32_t id);   /* PcVkMesh.replay_id of the next program draw */
/* The same for PcVkMesh.screen, with depth in the title's units. */
void pgraph_d3d11_replay_screen(const float corner[6][4]);
void pgraph_d3d11_frame_end(void);
void pgraph_d3d11_set_combiner_state(const Nv2aCombiner *state);

/* Statistics */
typedef struct {
    uint32_t frames;
    uint32_t draw_calls;
    uint32_t vertices_submitted;
    uint32_t methods_handled;
    uint32_t methods_ignored;
    uint32_t clears;
    /* The texture cache (appended; earlier fields unchanged). Running totals: textures
     * uploaded, new or changed in place, their bytes, and evictions from a full cache.
     * Now: the entries the cache holds and their bytes. */
    uint32_t textures_uploaded;
    uint32_t texture_evictions;
    uint64_t texture_upload_bytes;
    uint32_t textures_cached;
    uint64_t texture_cache_bytes;
} PgraphD3D11Stats;

void pgraph_d3d11_get_stats(PgraphD3D11Stats *out);
void pgraph_pc_geometry_stats(uint32_t words,int recognized);

void pgraph_d3d11_set_fog(uint32_t enabled,uint32_t mode,uint32_t raw_abgr,float bias,float multiplier);

#if defined(XBOXRECOMP_HAVE_VULKAN)
typedef uint32_t(*PgraphUiTextureAdmissionCallback)(uint32_t,uint32_t,uint32_t,uint32_t,uint32_t,const void*,size_t);
void pgraph_d3d11_set_ui_texture_admission_callback(PgraphUiTextureAdmissionCallback);
#endif
#endif /* NV2A_PGRAPH_D3D11_H */
