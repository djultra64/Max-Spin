/* Ordered vertex uploads for Vulkan. Own work: djultra64. */
#ifndef MAXSPIN_PC_MESH_UPLOAD_H
#define MAXSPIN_PC_MESH_UPLOAD_H
#include <stdint.h>
#include <string.h>

/* Raphael corrupts indexed player and court geometry with both index widths.
 * Keep the original stream everywhere else, including other Radeon APUs. */
static inline int pc_expand_mesh_indices(uint32_t vendor, uint32_t device)
{
    return vendor==0x1002 && device==0x164e;
}

/* The mesh has already passed bounds checks. Preserve repeated vertices,
 * strip winding and degenerates. A line loop repeats the first index. */
static inline void pc_gather_vertices(void *dst, const void *src, size_t stride,
                                      const uint16_t *index, uint32_t count, int loop)
{
    uint8_t *out=dst;
    const uint8_t *in=src;
    for (uint32_t i=0;i<count;i++,out+=stride)
        memcpy(out,in+stride*index[i],stride);
    if (loop) memcpy(out,in+stride*index[0],stride);
}
#endif
