/* PC texture bindings. The caller lends a consecutive range of a
 * four-stage binding table to the renderer for the duration of one call.
 * A declined range must not change any state. Own work: djultra64. */
#ifndef MAXSPIN_PC_TEXTURE_BINDINGS_H
#define MAXSPIN_PC_TEXTURE_BINDINGS_H
#include <stdint.h>

enum {
    PC_TEXTURE_SLOTS = 4,
    PC_TEXTURE_STRIDE = 16,
    PC_TEXTURE_WORDS = PC_TEXTURE_SLOTS * PC_TEXTURE_STRIDE
};

typedef struct {
    uint32_t offset, width, height, pitch;
    uint32_t color, addr_u, addr_v;
    uint32_t palette, levels, filter;
    int cube;
    uint32_t palette_len;
    int disabled, valid;
} PcTextureView;

typedef int (*PcTextureSink)(uint32_t first, const uint32_t *words, uint32_t count);
int pc_textures_install(PcTextureSink sink);
int pc_textures_execute(uint32_t first, const uint32_t *words, uint32_t count);
#endif
