/* Material state checks shared by two test units: texture_bindings.c owns the
 * executor state, vulkan_pc_commands.c publishes the commands.
 * Own work: djultra64. */
#ifndef MAXSPIN_MATERIAL_FIXTURE_H
#define MAXSPIN_MATERIAL_FIXTURE_H

#include <stdint.h>

/* The words one publication delivered from one packet, in stream order. */
typedef struct {
    uint32_t subch, method, count;
    int noninc;
    const uint32_t *words;
} FixtureWrite;

/* Start a publication. Flags that a span has to set again are cleared. */
void fixture_material_begin(void);
/* NULL when the executor state and method counters equal individual dispatch
 * of the same words from the same start; otherwise the first difference. */
const char *fixture_material_check(const FixtureWrite *writes, unsigned count);
/* Account for the reference executor's duplicate sampling diagnostics. */
int fixture_surface_diagnostics(void);
/* Calls the reader never makes. None may change anything. */
int fixture_material_refusals(void);
/* Arm the batch dump for the following draws. */
void fixture_material_dump(int on);

#endif
