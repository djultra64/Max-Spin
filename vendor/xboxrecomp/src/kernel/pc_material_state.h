/* PC material state. The caller lends a consecutive run of words from one
 * group of material registers for the duration of one call. A group holds only
 * material words, so a run can never reach the registers between groups.
 * A declined run must not change any state. Own work: djultra64. */
#ifndef MAXSPIN_PC_MATERIAL_STATE_H
#define MAXSPIN_PC_MATERIAL_STATE_H

#include <stdint.h>

typedef enum {
    PC_MATERIAL_STATE_ALPHA_INPUTS,     /* COMBINER_ALPHA_ICW[8] */
    PC_MATERIAL_STATE_FINAL_INPUTS,     /* SPECULAR_FOG_CW0, CW1 */
    PC_MATERIAL_STATE_STAGES,           /* FACTOR0, FACTOR1, ALPHA_OCW, COLOR_ICW */
    PC_MATERIAL_STATE_FINAL_CONSTANTS,  /* SPECULAR_FOG_FACTOR[2] */
    PC_MATERIAL_STATE_OUTPUTS,          /* COLOR_OCW[8], COMBINER_CONTROL */
    PC_MATERIAL_STATE_PROGRAM,          /* SHADER_STAGE_PROGRAM */
    PC_MATERIAL_STATE_GROUPS
} PcMaterialStateGroup;

static const struct { uint16_t method, words; }
pc_material_state_ranges[PC_MATERIAL_STATE_GROUPS] = {
    {0x0260, 8}, {0x0288, 2}, {0x0a60, 32}, {0x1e20, 2}, {0x1e40, 9}, {0x1e70, 1}
};

/* The group holding an aligned method, or PC_MATERIAL_STATE_GROUPS. */
static inline uint32_t pc_material_state_group(uint32_t method)
{
    uint32_t group = 0;
    while (group < PC_MATERIAL_STATE_GROUPS && ((method & 3u) ||
           method - pc_material_state_ranges[group].method >=
               4u * pc_material_state_ranges[group].words))
        ++group;
    return group;
}

typedef int (*PcMaterialStateSink)(PcMaterialStateGroup group, uint32_t first,
                                   const uint32_t *words, uint32_t count);
int pc_material_state_install(PcMaterialStateSink sink);
int pc_material_state_execute(PcMaterialStateGroup group, uint32_t first,
                              const uint32_t *words, uint32_t count);

#endif
