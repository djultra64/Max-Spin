/* Classify only the active operations. The factors are uniform data and
 * change with the player, lights and frame. Derived from isolated render
 * state observations. Own work by djultra64. */
#ifndef MAXSPIN_PC_MATERIAL_PROGRAM_H
#define MAXSPIN_PC_MATERIAL_PROGRAM_H

typedef enum {
    PC_MAT_DYNAMIC,
    PC_MAT_TEXTURE_LIGHT,
    PC_MAT_VERTEX_LIGHT,
    PC_MAT_TEXTURE_DIFFUSE,
    PC_MAT_TEXTURE_TINT,
    PC_MAT_CHANNEL_MIX,
    PC_MAT_ENVIRONMENT,
    PC_MAT_ENVIRONMENT_MASK,
    PC_MAT_DUAL_TEXTURE,
    PC_MAT_COURT,
    PC_MAT_COUNT
} PcMaterialProgram;

/* Only the renderer's compatibility adapter knows the original operation
 * encoding. Keep all comparisons exact, including the final alpha channel,
 * so new or modified materials can still use the general translator. */
static inline PcMaterialProgram pc_material_identify(
    const DWORD *rgb, const DWORD *alpha, const DWORD *out, const DWORD *aout,
    DWORD control, DWORD final0, DWORD final1, DWORD textures)
{
    if (final0 == 0xe && final1 == 0x1c80) {
        if (control == 0x11101 && out[0] == 0xc0 && aout[0] == 0xc0) {
            if (textures == 1 && rgb[0] == 0xc4c80000u && alpha[0] == 0xd4d81010u)
                return PC_MAT_TEXTURE_LIGHT;
            if (!textures && rgb[0] == 0xc4200000u && alpha[0] == 0xd4301010u)
                return PC_MAT_VERTEX_LIGHT;
        }
        if (control == 1 && textures == 1 && out[0] == 0xc00 && aout[0] == 0xc00) {
            if (rgb[0] == 0x08040000 && alpha[0] == 0x18140000)
                return PC_MAT_TEXTURE_DIFFUSE;
            if (rgb[0] == 0x01080000 && alpha[0] == 0x18110000)
                return PC_MAT_TEXTURE_TINT;
        }
    }
    if (control == 0x11105 && final0 == 0x010d0f0c && final1 == 0x02091800 && textures == 1 &&
        rgb[0] == 0xc8c40000u && alpha[0] == 0xd8d41010u && out[0] == 0x80 && aout[0] == 0x80 &&
        rgb[1] == 0x41084208 && out[1] == 0x30cd && rgb[2] == 0x4108020c && out[2] == 0x209c &&
        !(alpha[1] | aout[1] | alpha[2] | aout[2] | rgb[3] | alpha[3] | out[3] | aout[3] |
          rgb[4] | alpha[4] | out[4] | aout[4]))
        return PC_MAT_CHANNEL_MIX;
    if (final0 != 0x0c08000f) return PC_MAT_DYNAMIC;
    if (control == 0x11101 && textures == 0x8461 && final1 == 0x1d091880 &&
        rgb[0] == 0xcbc50000u && alpha[0] == 0xd1da1010u && out[0] == 0xc0 && aout[0] == 0xd0)
        return PC_MAT_COURT;
    if (control == 0x11103 &&
        out[0] == 0x820cd && aout[0] == 0xd &&
        rgb[1] == 0x0cc120ca && alpha[1] == 0x1c30d230 && out[1] == 0xc00 && aout[1] == 0xd00 &&
        rgb[2] == 0x0d1d0000 && alpha[2] == 0x1d1d1010 && out[2] == 0xd0 && aout[2] == 0xd0) {
        if (rgb[0] == 0x4144c2d8 && alpha[0] == 0x5154d2d8 && final1 == 0x0d092080) {
            if (textures == 0xc21) return PC_MAT_ENVIRONMENT;
            if (textures == 0x21) return PC_MAT_DUAL_TEXTURE;
        }
        if (rgb[0] == 0x4144c2db && alpha[0] == 0x5154d2db &&
            textures == 0x8c21 && final1 == 0x0d091880)
            return PC_MAT_ENVIRONMENT_MASK;
    }
    return PC_MAT_DYNAMIC;
}
#endif
