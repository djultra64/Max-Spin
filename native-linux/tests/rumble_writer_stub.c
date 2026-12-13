/* Synthetic original writer for the wrapped linker call. Own work: djultra64. */
#include <stdint.h>

extern _Thread_local uint32_t g_eax, g_esp;
unsigned legacy_calls;

void TOPSPIN_RUMBLE_WRITER(void)
{
    ++legacy_calls;
    g_eax = 0xf00d;
    g_esp += 12;
}
