/* Restores what an observation may have changed in the guest state of its own
 * thread. vab_cpu_save also copies four words of the whole process, which
 * other guest threads read while they run: those are never written back here.
 * Own work: djultra64. */
#ifndef TOPSPIN_GUEST_THREAD_CPU_H
#define TOPSPIN_GUEST_THREAD_CPU_H
#include "actor_binding_cpu_guard.h"
#include <stdlib.h>
#include <string.h>

extern RECOMP_TLS uint32_t g_itail_site;

static inline void guest_thread_restore(const VabGuestCpu *s)
{
    /* The order of vab_cpu_save. */
    g_eax = s->gpr[0]; g_ecx = s->gpr[1]; g_edx = s->gpr[2]; g_esp = s->gpr[3];
    g_ebx = s->gpr[4]; g_esi = s->gpr[5]; g_edi = s->gpr[6]; g_ebp = s->gpr[7];
    g_seh_ebp = s->gpr[8]; g_fs_base = s->gpr[9]; g_itail_site = s->gpr[10];
    g_xmm0 = s->xmm[0]; g_xmm1 = s->xmm[1]; g_xmm2 = s->xmm[2]; g_xmm3 = s->xmm[3];
    g_xmm4 = s->xmm[4]; g_xmm5 = s->xmm[5]; g_xmm6 = s->xmm[6]; g_xmm7 = s->xmm[7];
    g_mm0 = s->mm[0]; g_mm1 = s->mm[1]; g_mm2 = s->mm[2]; g_mm3 = s->mm[3];
    g_mm4 = s->mm[4]; g_mm5 = s->mm[5]; g_mm6 = s->mm[6]; g_mm7 = s->mm[7];
    memcpy(g_fp_stack, s->fp, sizeof s->fp);
    g_fp_top = s->top; g_fp_cmp = s->cmp; g_df = s->df;
    g_fp_control_word = s->cw; g_fp_cc = s->cc;
    if (fesetenv(&s->environment)) abort();
}
#endif
