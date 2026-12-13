/* Vulkan input, before projection. No graphics context. Own work: djultra64. */
#include "kernel/pc_vertex_upload.h"
#include <assert.h>
#include <stdio.h>

static uint32_t seed = 0x925be7a5;
static uint32_t next_word(void)
{
    return seed = seed * 1664525u + 1013904223u;
}

/* Decode a single element using the scalar input convention. Include
 * non-finite floats, negative zero, the most negative short and odd strides. */
static void reference(const VertexAttr *a, const uint8_t *p, float *v)
{
    v[0] = v[1] = v[2] = 0.0f;
    v[3] = 1.0f;
    if (a->type == 0) {
        v[0] = p[2] / 255.0f;
        v[1] = p[1] / 255.0f;
        v[2] = p[0] / 255.0f;
        v[3] = p[3] / 255.0f;
    } else if (a->type == 6) {
        uint32_t b;
        memcpy(&b, p, 4);
        for (unsigned i = 0; i < 3; ++i) {
            int k = i == 2 ? 512 : 1024;
            int s = (int)((b >> (i * 11)) & (2u * k - 1));
            if (s >= k) s -= 2 * k;
            v[i] = (float)s / (float)(k - 1);
        }
    } else for (unsigned i = 0; i < a->size && i < 4; ++i) {
        if (a->type == 2) memcpy(&v[i], p + i * 4, 4);
        if (a->type == 4) v[i] = p[i] / 255.0f;
        if (a->type == 1 || a->type == 5) {
            int16_t s;
            memcpy(&s, p + 2 * i, 2);
            v[i] = a->type == 1 ? s / 32767.0f : (float)s;
        }
    }
}

static void bounds(void)
{
    VertexAttr a = {0, 2, 3, 12};
    assert(pc_vertex_span(&a, 4, 1, 60));
    assert(!pc_vertex_span(&a, 4, 1, 59));
    assert(!pc_vertex_span(&a, 4, 0, 0));
    a.offset = 0x1000;
    assert(pc_vertex_span(&a, 0, 0, 0));
    a.offset = 0xfff;
    assert(!pc_vertex_span(&a, 1, 0, 0));
    for (unsigned bank = 0; bank < 2; ++bank) {
        uint32_t start = bank ? 0x80000000u : 0;
        a.offset = start + 0x04000000u - 28;
        assert(pc_vertex_span(&a, 1, 0, 0));
        assert(!pc_vertex_span(&a, 2, 0, 0));
        ++a.offset;
        assert(!pc_vertex_span(&a, 1, 0, 0));
    }
    a.offset = 0x1000;
    a.stride = 0x80000000u;
    assert(!pc_vertex_span(&a, 1, 0, 0)); /* disjoint banks */
    a.stride = UINT32_MAX;
    assert(!pc_vertex_span(&a, UINT32_MAX, 1, 65536 * 4));
    assert(!pc_vertex_span(&a, UINT32_MAX, 0, 0));
    a.type = 3;
    assert(!pc_vertex_span(&a, 0, 0, 0));
    a.type = 15;
    assert(!pc_vertex_span(&a, 0, 1, 65536 * 4));
}

int main(void)
{
    static const unsigned types[] = {0, 1, 2, 4, 5, 6};
    static const float current[4] = {-1.0f, -0.0f, 0.5f, 1.0f};
    uint8_t bytes[128 * 256 + 32];
    uint32_t index[257];
    float actual[257 * 64], expect[257 * 64];
    bounds();
    for (size_t i = 0; i < sizeof(bytes); ++i) bytes[i] = next_word() >> 24;
    memset(bytes, 0, 16);
    bytes[1] = 128;
    bytes[3] = 128;
    for (unsigned i = 0; i < 257; ++i)
        index[i] = i == 0 ? 0 : (i == 1 ? 127 : next_word() % 128);
    for (unsigned trial = 0; trial < 3072; ++trial) {
        VertexAttr a = {trial % 13, types[trial % 6], (trial / 6) % 16, next_word() % 256};
        const unsigned pitch = 4 * (1 + next_word() % 16);
        const unsigned off = 4 * (next_word() % (pitch / 4));
        const unsigned count = trial % 258;
        const size_t width = a.type == 0 || a.type == 6 ? 4 :
            (a.size < 4 ? a.size : 4) * (a.type == 2 ? 4 : (a.type == 4 ? 1 : 2));
        size_t end = a.offset + 127 * a.stride + width;
        assert(pc_vertex_span(&a, 127, 1, end));
        if (a.stride && a.size) assert(!pc_vertex_span(&a, 127, 1, end - 1));
        memset(expect, 0xa5, sizeof(expect));
        memset(actual, 0xa5, sizeof(actual));
        for (unsigned j = 0; j < count; ++j) {
            float *to = expect + off + pitch * j;
            if (a.stride && a.size)
                reference(&a, bytes + a.offset + a.stride * index[j], to);
            else
                memcpy(to, current, 16);
        }
        pc_vertex_gather(&a, bytes, index, count, actual + off, pitch, current);
        assert(!memcmp(actual, expect, sizeof(actual)));
    }
    puts("PASS 3072 vertex upload cases");
    return 0;
}
