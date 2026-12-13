/* Geometry spans consumed on the PC render thread. Own work: djultra64. */
#ifndef MAXSPIN_PC_GEOMETRY_H
#define MAXSPIN_PC_GEOMETRY_H
#include <stdint.h>
#include <string.h>

typedef enum {
    PC_GEOMETRY_PAIRS, PC_GEOMETRY_INDICES, PC_GEOMETRY_RANGES, PC_GEOMETRY_VERTICES,
    PC_GEOMETRY_PROGRAM, PC_GEOMETRY_CONSTANTS
} PcGeometryKind;

/* Borrowed input, valid only during this synchronous call. A refusal must
 * leave both the destination and the reader position unchanged. */
typedef int (*PcGeometrySink)(PcGeometryKind kind, const uint32_t *data, uint32_t words);
int pc_geometry_install(PcGeometrySink sink);
int pc_geometry_execute(PcGeometryKind kind,const uint32_t *data,uint32_t words);

/* Append at the existing cursor so a single draw can span multiple producer
 * publications. Only the final draw interprets the vertex format. */
static inline int pc_geometry_append(PcGeometryKind kind,const uint32_t *data,uint32_t words,
                                     uint32_t *dst,uint32_t capacity,uint32_t *used)
{
    if (!words || !data || !dst || !used || *used>capacity) return 0;
    uint32_t available=capacity-*used;
    dst+=*used;
    if (kind==PC_GEOMETRY_VERTICES || kind==PC_GEOMETRY_INDICES) {
        if (words>available) return 0;
        memcpy(dst,data,(size_t)words*sizeof *data);
        *used+=words;
    } else if (kind==PC_GEOMETRY_PAIRS) {
        if (words>available/2u) return 0;
        for (uint32_t i=0; i<words; ++i) {
            dst[2*i]=data[i]&0xffffu;
            dst[2*i+1]=data[i]>>16;
        }
        *used+=2*words;
    } else if (kind==PC_GEOMETRY_RANGES) {
        /* The high byte holds length minus one. Validate every range
         * before writing any indices, including at the end of a batch. */
        uint32_t remaining=available;
        for (uint32_t i=0; i<words; ++i) {
            uint32_t n=(data[i]>>24)+1u;
            if (n>remaining) return 0;
            remaining-=n;
        }
        for (uint32_t i=0; i<words; ++i) {
            uint32_t first=data[i]&0xffffffu, n=(data[i]>>24)+1u;
            for (uint32_t j=0; j<n; ++j) dst[j]=first+j;
            dst+=n;
        }
        *used+=available-remaining;
    } else return 0;
    return 1;
}
#endif
