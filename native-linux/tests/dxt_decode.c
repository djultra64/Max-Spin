/* Block DXT decoding against the texel-at-a-time reference. djultra64. */
#include "pc_dxt.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static uint32_t seed = 1;
static uint32_t next(void) { seed ^= seed << 13; seed ^= seed >> 17; return seed ^= seed << 5; }
static double ms(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

static double reference_ms, block_ms;
static int compare(const uint8_t *src, uint32_t format, uint32_t w, uint32_t h)
{
    uint8_t *out = malloc((size_t)w * h * 4 + 1);
    uint32_t *wanted = malloc((size_t)w * h * 4);
    int bad = 0;
    out[(size_t)w * h * 4] = 0x5a;
    double t = ms();
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) {
            uint32_t c = 0;
            d3d8_dxt_decode_texel(src, format, x, y, w, &c);
            wanted[y * w + x] = (c & 0xff00ff00u) | (c >> 16 & 0xffu) | (c & 0xffu) << 16;
        }
    reference_ms += ms() - t;
    t = ms();
    if (!pc_dxt_decode(src, format, w, h, out)) bad = 1;
    block_ms += ms() - t;
    if (memcmp(out, wanted, (size_t)w * h * 4) || out[(size_t)w * h * 4] != 0x5a) bad = 1;
    free(out);
    free(wanted);
    return bad;
}

int main(void)
{
    static const uint32_t formats[] = { 0x0c, 0x0e, 0x0f };
    static uint8_t src[1024 * 1024];
    unsigned failures = 0, cases = 0;

    /* Every pair of end colors whose order and channels can differ, with all
     * four selectors, is reached by random blocks; sizes cover partial ones. */
    for (unsigned f = 0; f < 3; ++f) {
        for (unsigned round = 0; round < 24; ++round) {
            for (size_t i = 0; i < sizeof src; ++i) src[i] = (uint8_t)(next() >> 11);
            if (round & 1) /* equal and near end colors, equal alpha ends */
                for (size_t i = 0; i + 8 <= sizeof src; i += 8) {
                    src[i + 2] = src[i];
                    src[i + 3] = round & 2 ? src[i + 1] : (uint8_t)(src[i + 1] ^ 1);
                    if (round & 4) src[i + 1] = src[i];
                }
            failures += (unsigned)compare(src, formats[f], 1024, 1024), ++cases;
        }
        for (uint32_t w = 1; w <= 9; ++w)
            for (uint32_t h = 1; h <= 9; ++h)
                failures += (unsigned)compare(src, formats[f], w, h), ++cases;
        failures += (unsigned)compare(src, formats[f], 255, 3), ++cases;
        failures += (unsigned)compare(src, formats[f], 259, 6), ++cases;
        failures += (unsigned)compare(src, formats[f], 1022, 5), ++cases;
    }
    uint8_t one[4];
    if (pc_dxt_decode(src, 0x06, 1, 1, one)) ++failures;
    printf("%s: %u images, reference %.1f ms, blocks %.1f ms\n",
           failures ? "FAIL" : "dxt decode passed", cases, reference_ms, block_ms);
    return failures != 0;
}
