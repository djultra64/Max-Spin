/* Facts shared by the draw probe and the interpolation path. djultra64. */
#ifndef NV2A_INTERP_GEOMETRY_H
#define NV2A_INTERP_GEOMETRY_H

#include "nv2a_vsh_interp.h"
#include <math.h>

/* ARL rounds the index before adding the constant base. Biasing the
 * already rebased float can round across a different row boundary. */
static inline int interp_palette_row(float address)
{
    const float relative = floorf(address + 0.001f);
    return relative >= -96 && relative < NV2A_VSH_CONSTANTS - 96 ? 96 + (int)relative : -1;
}

static inline int interp_bone_row(float address)
{
    const int row = interp_palette_row(address);
    return row <= NV2A_VSH_CONSTANTS - 3 ? row : -1;
}

/* The title also uses 0113 to clear a color target. Only its independent
 * depth attachment is the shadow destination used by the renderer. */
static inline int interp_depth_only(uint32_t format, uint32_t color)
{
    return (format & 0xffffu) == 0x0113u && !color;
}

#endif
