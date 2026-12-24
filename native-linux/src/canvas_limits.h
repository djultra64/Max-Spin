/* PC framebuffer selection shared by all modes. Own work: djultra64. */
#ifndef TOPSPIN_CANVAS_LIMITS_H
#define TOPSPIN_CANVAS_LIMITS_H
#include "graphics_settings.h"
#include "d3d/pc_vulkan.h"

/* Some passes have two horizontal samples. They need a double-width
 * attachment even when the resolved image fits the device as-is. */
static inline int topspin_canvas_supported(uint32_t mw, uint32_t mh,
                                          uint32_t height, unsigned factor)
{
    return height && height % 9u == 0 &&
           (factor == 1 || factor == 2) &&
           (uint64_t)(height/9u)*16u*factor*2u <= mw &&
           (uint64_t)height*factor <= mh;
}

/* Physical rasters only. The six nominal choices keep their original bits. */
#define TOPSPIN_RASTER_HEIGHTS TOPSPIN_RESOLUTION_HEIGHTS,2880,3600,4320

static inline uint64_t topspin_canvas_budget(const PcVkRasterCaps *caps, uint32_t h)
{
    return h > 2160 && caps->extended_target_budget ?
           caps->extended_target_budget : caps->target_budget;
}

static inline unsigned topspin_canvas_bit(uint32_t height)
{
    static const uint32_t heights[] = {TOPSPIN_RASTER_HEIGHTS};
    for (unsigned i=0; i<sizeof heights/sizeof heights[0]; ++i)
        if (heights[i] == height) return 1u << i;
    return 0;
}

typedef struct {
    uint64_t color, depth, wide_color, wide_depth;
    const char *result;
} TopspinCanvasMeasurement;

/* The five observed passes share one full-size depth buffer. Their union
 * needs one double-width color/depth pair, four full-size colors and two
 * full-size depths. These are the same physical sizes for SSAA and native
 * presets at equal density. Above 2160 reserve two more colors for feedback
 * and packed data. The driver can pad each allocation differently. */
static inline unsigned topspin_canvas_measure_modes(const PcVkRasterCaps *caps,
                                                   uint32_t requested,
                                                   TopspinCanvasMeasurement *sample)
{
    static const uint32_t heights[] = {TOPSPIN_RASTER_HEIGHTS};
    unsigned modes = 0;
    if (sample) *sample = (TopspinCanvasMeasurement){.result="extent"};
    if (!caps || !caps->measure) {
        if (sample) sample->result="measure";
        return 0;
    }
    for (unsigned i=0; i<sizeof heights/sizeof heights[0]; ++i) {
        uint32_t h=heights[i], w=h/9u*16u;
        uint64_t color,depth,wide_color,wide_depth,available=topspin_canvas_budget(caps,h);
        const unsigned colors = h > 2160 ? 6u : 4u;
        if (!topspin_canvas_supported(caps->max_width,caps->max_height,h,1)) continue;
        TopspinCanvasMeasurement *record = h == requested ? sample : NULL;
        if (record) record->result="measure";
        if (!caps->measure(w,h,&color,&depth)) continue;
        if (record) {
            record->color=color;
            record->depth=depth;
            record->result="wide-measure";
        }
        if (!caps->measure(2*w,h,&wide_color,&wide_depth)) continue;
        if (record) {
            record->wide_color=wide_color;
            record->wide_depth=wide_depth;
            record->result="budget";
        }
        if (color > available/colors) continue;
        available -= colors*color;
        if (depth > available/2u) continue;
        available -= 2u*depth;
        if (wide_color > available || wide_depth > available-wide_color) continue;
        modes |= 1u << i;
        if (record) record->result="fit";
    }
    return modes;
}

static inline unsigned topspin_canvas_modes(const PcVkRasterCaps *caps)
{
    return topspin_canvas_measure_modes(caps,0,NULL);
}

/* Preserve output size first. Drop optional supersampling before trying
 * a smaller internal canvas. Do not write the result back to preferences. */
static inline int topspin_canvas_fit(unsigned modes, unsigned requested,
                                     unsigned *factor, uint32_t *width, uint32_t *height)
{
    static const uint32_t heights[] = {TOPSPIN_RESOLUTION_HEIGHTS};
    if (!factor || (*factor != 1 && *factor != 2) || !width || !height) return 0;
    unsigned i = sizeof heights / sizeof heights[0];
    while (i && heights[i-1] != requested) --i;
    for (; i; --i) {
        const uint32_t h = heights[i-1];
        if (!(modes & topspin_canvas_bit(h))) continue;
        const unsigned f = h == requested && *factor == 2 &&
                           (modes & topspin_canvas_bit(h*2)) ? 2 : 1;
        *width = h/9u*16u*f;
        *height = h*f;
        *factor = f;
        return 1;
    }
    return 0;
}
#endif
