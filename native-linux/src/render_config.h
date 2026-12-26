/* Native render preferences. Own work: djultra64. */
#ifndef TOPSPIN_RENDER_CONFIG_H
#define TOPSPIN_RENDER_CONFIG_H
#include "graphics_settings.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Before any device: supervisor TOPSPIN_SESSION_INTERNAL_HEIGHT pins one
 * persistent-window session; fresh owner query must remove inherited pin.
 * TOPSPIN_SESSION_RENDER_INI pins the entire raw preference per supervisor.
 * SSAA2x2 doubles both raster axes at all six heights; output remains nominal.
 * Otherwise explicit TOPSPIN_INTERNAL_HEIGHT720..2160 wins over
 * TOPSPIN_GRAPHICS_INI, then720default. Invalid INI safely falls back720 without
 * overwriting it. A recognized but unsupported AA or cap falls back separately
 * after session sizing. Invalid explicit dimensions fail. Guest projection stays 720p.
 * Legacy TOPSPIN_RENDER_SCALE1..4 only when neither new source is selected. */
int topspin_configure_render_scale(void);
/* Requested real internal/output buffer size after successful configuration.
 * Parent persistent-window owner must resize output to match, separately. */
TopspinGraphicsAA topspin_render_antialiasing(void);
TopspinCinematicFps topspin_render_cinematic_fps(void);
/* Effective choice frozen at startup, including diagnostic overrides. */
TopspinInterpolation topspin_render_interpolation(void);
void topspin_render_output_size(unsigned *width,unsigned *height);
/* Actual base resolution after device negotiation. Output stays pinned. */
unsigned topspin_render_active_height(void);
struct PcVkRasterCaps;
int topspin_render_fit(const struct PcVkRasterCaps *caps,
                       uint32_t *raster_width,uint32_t *raster_height);
/* Read-only capability check, no GPU calls; usable as UI readiness callback.
 * Guest or SSAA2x2/original2D/60 preference; actual device limits plus
 * AA1 backing width checked, not a scene-memory/performance guarantee. */
int topspin_render_graphics_ready(const TopspinGraphicsSettings*,void*);
#ifdef __cplusplus
}
#endif
#endif
