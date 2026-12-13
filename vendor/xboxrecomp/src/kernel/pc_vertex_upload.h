/* Pack the active arrays into Vulkan float4 inputs once per draw.
 * The shader sees the same channels, defaults and order as a scalar fetch.
 * Own work: djultra64. */
#ifndef PC_VERTEX_UPLOAD_H
#define PC_VERTEX_UPLOAD_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    uint32_t offset;      /* address of element 0 or offset in inline data */
    uint32_t type;
    uint32_t size;        /* components */
    uint32_t stride;      /* bytes */
} VertexAttr;

static inline unsigned pc_vertex_bytes(const VertexAttr *a)
{
    const unsigned n = a->size < 4 ? a->size : 4;
    switch (a->type) {
    case 0: case 6: return 4;
    case 2: return n * 4;
    case 4: return n;
    case 1: case 5: return n * 2;
    default: return 0;
    }
}

/* Prove the entire range is in one bank before lifting bounds checks out of
 * the inner loop. The scalar path handles mixed valid/absent elements. */
static inline int pc_vertex_span(const VertexAttr *a, uint32_t maximum,
                                 int inlined, size_t available)
{
    if (!a->size || !a->stride)
        return 1; /* only the current value is read */
    const unsigned width = pc_vertex_bytes(a);
    if (!width)
        return 0;
    const uint64_t last = a->offset + (uint64_t)maximum * a->stride;
    if (inlined)
        return last + width <= available;
    return (a->offset >= 0x1000u && last + 16 <= 0x04000000u) ||
           (a->offset >= 0x80000000u && last + 16 <= 0x84000000u);
}

/* The translated arrays can have odd offsets and strides. Copy unaligned
 * values without violating aliasing, including NaN payloads in FLOAT inputs. */
static inline int pc_vertex_element(unsigned type, unsigned n,
                                    const uint8_t *p, float *v)
{
    v[0] = v[1] = v[2] = 0.0f;
    v[3] = 1.0f;
    switch (type) {
    case 0: /* D3DCOLOR is little-endian BGRA */
        v[0] = (float)p[2] / 255.0f;
        v[1] = (float)p[1] / 255.0f;
        v[2] = (float)p[0] / 255.0f;
        v[3] = (float)p[3] / 255.0f;
        break;
    case 2:
        memcpy(v, p, n * sizeof(float));
        break;
    case 4:
        for (unsigned i = 0; i < n; ++i)
            v[i] = (float)p[i] / 255.0f;
        break;
    case 1: case 5:
        for (unsigned i = 0; i < n; ++i) {
            int16_t s;
            memcpy(&s, p + 2 * i, sizeof(s));
            v[i] = type == 1 ? (float)s / 32767.0f : (float)s;
        }
        break;
    case 6: { /* signed 11:11:10 */
        uint32_t b;
        memcpy(&b, p, sizeof(b));
        v[0] = (float)((int32_t)(b << 21) >> 21) / 1023.0f;
        v[1] = (float)((int32_t)(b << 10) >> 21) / 1023.0f;
        v[2] = (float)((int32_t)b >> 22) / 511.0f;
        break;
    }
    default: return 0;
    }
    return 1;
}

static inline void pc_vertex_column(unsigned type, unsigned n, const uint8_t *first,
                                    size_t stride, const uint32_t *index, uint32_t count,
                                    float *dst, unsigned pitch)
{
    for (uint32_t i = 0; i < count; ++i)
        pc_vertex_element(type, n, first + stride * index[i], dst + pitch * i);
}

/* Select the decoder once per column. Keep pitch in floats, stride in bytes. */
static inline void pc_vertex_gather(const VertexAttr *a, const uint8_t *base,
                                    const uint32_t *index, uint32_t count, float *dst,
                                    unsigned pitch, const float current[4])
{
    if (!a->stride || !a->size) {
        for (uint32_t i = 0; i < count; ++i)
            memcpy(dst + pitch * i, current, 4 * sizeof(float));
        return;
    }
    const uint8_t *first = base + a->offset;
    const unsigned n = a->size < 4 ? a->size : 4;
    if (a->type == 2) {
        switch (n) {
        case 1: pc_vertex_column(2, 1, first, a->stride, index, count, dst, pitch); break;
        case 2: pc_vertex_column(2, 2, first, a->stride, index, count, dst, pitch); break;
        case 3: pc_vertex_column(2, 3, first, a->stride, index, count, dst, pitch); break;
        default: pc_vertex_column(2, 4, first, a->stride, index, count, dst, pitch); break;
        }
    } else if (a->type == 0) {
        pc_vertex_column(0, 4, first, a->stride, index, count, dst, pitch);
    } else if (a->type == 6) {
        pc_vertex_column(6, 3, first, a->stride, index, count, dst, pitch);
    } else {
        pc_vertex_column(a->type, n, first, a->stride, index, count, dst, pitch);
    }
}

#endif
