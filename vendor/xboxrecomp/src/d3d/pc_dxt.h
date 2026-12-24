/* Whole-block DXT decoding for texture uploads. Own work: djultra64. */
#ifndef MAXSPIN_PC_DXT_H
#define MAXSPIN_PC_DXT_H

#include "d3d8_swizzle.h"
#include <stdint.h>
#include <string.h>

/* The same colors as d3d8_dxt_decode_texel, which stays the reference: it is
 * right but works out both end colors, the ramp and the alpha ramp again for
 * each of the 16 texels. Here a block does that once. Words are R,G,B,A in
 * memory, as the images want them. */
static inline uint32_t pc_dxt_565(uint32_t v)
{
    return (v >> 11 & 31u) * 255u / 31u | ((v >> 5 & 63u) * 255u / 63u) << 8 | ((v & 31u) * 255u / 31u) << 16;
}

/* One channel at a time, rounded down as the reference does. */
static inline uint32_t pc_dxt_mix(uint32_t a, uint32_t b, uint32_t wa, uint32_t wb, uint32_t total)
{
    uint32_t out = 0;
    for (unsigned s = 0; s < 24; s += 8)
        out |= ((a >> s & 255u) * wa + (b >> s & 255u) * wb) / total << s;
    return out;
}

static inline void pc_dxt_block(const uint8_t *b, uint32_t format, uint32_t out[16])
{
    const int wide = format != 0x0c;        /* DXT3 and DXT5: alpha first */
    const uint8_t *color = wide ? b + 8 : b;
    const uint32_t c0 = color[0] | (uint32_t)color[1] << 8, c1 = color[2] | (uint32_t)color[3] << 8;
    uint32_t bits = color[4] | (uint32_t)color[5] << 8 | (uint32_t)color[6] << 16 | (uint32_t)color[7] << 24;
    uint32_t ramp[4];

    ramp[0] = pc_dxt_565(c0);
    ramp[1] = pc_dxt_565(c1);
    if (wide || c0 > c1) {
        ramp[2] = pc_dxt_mix(ramp[0], ramp[1], 2, 1, 3);
        ramp[3] = pc_dxt_mix(ramp[0], ramp[1], 1, 2, 3);
    } else {
        ramp[2] = pc_dxt_mix(ramp[0], ramp[1], 1, 1, 2);
        ramp[3] = 0;                        /* DXT1's transparent black */
    }
    if (!wide) {
        for (unsigned i = 0; i < 3; ++i) ramp[i] |= 0xff000000u;
        if (c0 > c1) ramp[3] |= 0xff000000u;
        for (unsigned i = 0; i < 16; ++i, bits >>= 2) out[i] = ramp[bits & 3u];
    } else if (format == 0x0e) {
        for (unsigned i = 0; i < 16; ++i, bits >>= 2)
            out[i] = ramp[bits & 3u] | (b[i >> 1] >> (i & 1u) * 4 & 15u) * 17u << 24;
    } else {
        const uint32_t a0 = b[0], a1 = b[1];
        uint32_t alpha[8] = { a0, a1 };
        uint64_t select = 0;
        for (unsigned i = 0; i < 6; ++i) select |= (uint64_t)b[2 + i] << 8 * i;
        if (a0 > a1) {
            for (unsigned i = 1; i < 7; ++i) alpha[i + 1] = ((7 - i) * a0 + i * a1) / 7;
        } else {
            for (unsigned i = 1; i < 5; ++i) alpha[i + 1] = ((5 - i) * a0 + i * a1) / 5;
            alpha[6] = 0;
            alpha[7] = 255;
        }
        for (unsigned i = 0; i < 16; ++i, bits >>= 2, select >>= 3)
            out[i] = ramp[bits & 3u] | alpha[select & 7u] << 24;
    }
}

/* A whole level, width * height * 4 bytes at dst. dst can be write-combined
 * memory: it is only written, a row at a time. Returns 0 for other formats. */
static inline int pc_dxt_decode(const uint8_t *src, uint32_t format, uint32_t width, uint32_t height, uint8_t *dst)
{
    const uint32_t block = d3d8_format_dxt_block_bytes(format);
    uint32_t rows[4][256];

    if (!block) return 0;
    for (uint32_t y = 0; y < height; y += 4) {
        const uint32_t lines = height - y < 4 ? height - y : 4;
        for (uint32_t x = 0; x < width; ) {
            const uint32_t start = x, end = width - x < 256 ? width : x + 256;
            for (; x < end; x += 4, src += block) {
                uint32_t texels[16];
                const size_t n = (end - x < 4 ? end - x : 4) * sizeof *texels;
                pc_dxt_block(src, format, texels);
                for (uint32_t line = 0; line < lines; ++line)
                    memcpy(&rows[line][x - start], texels + line * 4, n);
            }
            x = end;
            for (uint32_t line = 0; line < lines; ++line)
                memcpy(dst + ((size_t)(y + line) * width + start) * 4, rows[line], (size_t)(end - start) * 4);
        }
    }
    return 1;
}
#endif
