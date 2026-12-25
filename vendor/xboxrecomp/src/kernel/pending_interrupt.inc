/* The audio processor's interrupt (vector 5), and where it can reach the title.
 * Included by kernel_bridge.c after interrupt_service.inc. Own work: djultra64.
 *
 * On the console a device interrupt stops whatever runs below its level, a
 * deferred routine or a thread at DISPATCH_LEVEL included. Here one host
 * thread both runs the deferred routines and looks at the line between them.
 * DirectSound can stop a voice in deferred work and then poll the system time
 * until its own service routine has taken the "voice idle" report. That report
 * could only arrive on the thread that was polling, so the title sat out its
 * 500 ms limit, and the frame clock on the same thread stood still with it.
 * A thread at DISPATCH_LEVEL has the same problem on Windows: it keeps the
 * guest CPU, so the worker cannot run.
 *
 * xbox_InterruptPoint is therefore a place where a pending interrupt is taken
 * by the thread that is running, as the console's processor would take it. */
#include "apu/apu_wait_trace.h"

#define APU_INTERRUPT_VECTOR 5u
#define APU_INTERRUPT_ROUNDS 4      /* level-triggered: again while it is up */

extern int xbox_ApuIrqPending(void);    /* the line, as last published */
extern int xbox_ApuIrqLive(void);       /* the enabled sources, now */
extern RECOMP_TLS uint32_t g_ebp;

/* Call the title's service routine once. Negative when it was not called; the
 * line is then still up and is looked at again later. */
static int kernel_apu_deliver(int nested)
{
    static unsigned count;
    int claimed, kept;

    if (!isr_enter(nested, &kept))
        return -1;
    /* Another thread can have answered since the line was looked at. */
    if (!xbox_ApuIrqLive()) {
        isr_leave(kept);
        return -1;
    }
    apu_wait_event(APU_WAIT_ISR_BEGIN, (uint32_t)nested, 0, 0);
    claimed = kernel_raise_interrupt(APU_INTERRUPT_VECTOR);
    apu_wait_event(APU_WAIT_ISR_END, (uint32_t)nested, (uint32_t)claimed, 0);
    if (count++ < 5 || count % 10000 == 0)
        fprintf(stderr, "  [APU] interrupt -> ISR %s (#%u)\n",
                claimed < 0 ? "not callable" : claimed ? "claimed it"
                : "declined it", count);
    isr_leave(kept);
    return claimed;
}

static void apu_wait_look(int level)
{
    uint32_t stack[APU_WAIT_STACK];
    int n = 0;

    if (!apu_wait_poll(g_xbox_kernel_caller, level, xbox_IrqlOnInterruptThread()))
        return;
    /* Return addresses only: which routine waits, and from where. */
    for (int i = 0; i < 256 && n < APU_WAIT_STACK; i++) {
        const uint32_t at = g_esp + (uint32_t)i * 4u;
        if (!bridge_va_mapped(at, 4))
            break;
        uint32_t v = BRIDGE_MEM32(at);
        if (v >= g_xbox_code_lo && v < g_xbox_code_hi)
            stack[n++] = v;
    }
    apu_wait_report(stack, n);
}

/* Take a pending audio interrupt here, if the console would.
 *
 * Only at DISPATCH_LEVEL, where the title was seen to wait. Below it there is
 * nothing to do: the worker is urgent, and gets the guest CPU at the next
 * checkpoint. Above it, inside a device's routine or with interrupts disabled,
 * the line stays up and waits. So it does where a title thread cannot keep the
 * guest CPU for the routine (isr_enter).
 * Deferred work the routine queues also waits, for the end of what it
 * interrupted. RECOMP_APU_NESTED_IRQ=0 brings back delivery by the worker
 * alone, for comparison. */
void xbox_InterruptPoint(void)
{
    static int known = -1;              /* any guest thread can be the first */
    int nested = __atomic_load_n(&known, __ATOMIC_RELAXED);
    const int level = xbox_IrqlCurrent();

    if (nested < 0) {
        const char *value = getenv("RECOMP_APU_NESTED_IRQ");
        nested = !(value && *value == '0');
        __atomic_store_n(&known, nested, __ATOMIC_RELAXED);
    }
    if (apu_wait_trace_on())
        apu_wait_look(level);
    if (!nested || level != DISPATCH_LEVEL ||
        !xbox_ApuIrqPending() || !guest_turn_interrupts_enabled())
        return;

    {
        /* An interrupt gives back every register it found. */
        const uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx;
        const uint32_t esi = g_esi, edi = g_edi, ebp = g_ebp, esp = g_esp;
        const uint32_t seh_ebp = g_seh_ebp;
        const uint32_t caller = g_xbox_kernel_caller;

        for (int k = 0; k < APU_INTERRUPT_ROUNDS && xbox_ApuIrqPending(); k++)
            if (kernel_apu_deliver(1) < 0)
                break;
        g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx;
        g_esi = esi; g_edi = edi; g_ebp = ebp; g_esp = esp;
        g_seh_ebp = seh_ebp;
        g_xbox_kernel_caller = caller;
    }
}
