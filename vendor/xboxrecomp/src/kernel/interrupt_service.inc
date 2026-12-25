/* One device service routine at a time. Included by kernel_bridge.c after
 * kernel_raise_interrupt. Own work: djultra64.
 *
 * On the console the processor's level keeps a second device out while the
 * routine of one runs, and nothing of the title runs beside it. Here the
 * interrupt worker calls these routines, and a title thread can take a pending
 * interrupt itself (pending_interrupt.inc). A thread's level and interrupt flag
 * are its own, so neither keeps another thread out. The claim does. Its owner
 * also keeps the guest CPU until the routine has returned: on Windows because
 * it owns a host lock, on other hosts through guest_turn_keep. */
#include <stdatomic.h>

#ifdef _WIN32
#define isr_keep_turn()      1
#define isr_keep_end(kept)   ((void)(kept))
#else
#define isr_keep_turn()      guest_turn_keep()
#define isr_keep_end(kept)   guest_turn_keep_end(kept)
#endif

static CRITICAL_SECTION g_isr_lock;
static INIT_ONCE g_isr_once = INIT_ONCE_STATIC_INIT;
static int g_isr_in_service;        /* under g_isr_lock, which a thread can take twice */

static BOOL CALLBACK isr_lock_init(PINIT_ONCE o, PVOID p, PVOID *c)
{
    (void)o; (void)p; (void)c;
    InitializeCriticalSection(&g_isr_lock);
    return TRUE;
}

/* 1 if this thread may call a service routine now, and then it owes
 * isr_leave(*kept). Never waits: 0 leaves the interrupt pending. `nested`: by a
 * title thread, only if it can keep the guest CPU. With the guest threads
 * spread over the host's (RECOMP_GUEST_CORES=all) it cannot. */
static int isr_enter(int nested, int *kept)
{
    InitOnceExecuteOnce(&g_isr_once, isr_lock_init, NULL, NULL);
    *kept = isr_keep_turn();
    if ((*kept || !nested) && TryEnterCriticalSection(&g_isr_lock)) {
        if (!g_isr_in_service) {
            g_isr_in_service = 1;
            return 1;
        }
        LeaveCriticalSection(&g_isr_lock);
    }
    isr_keep_end(*kept);
    return 0;
}

static void isr_leave(int kept)
{
    g_isr_in_service = 0;
    LeaveCriticalSection(&g_isr_lock);
    isr_keep_end(kept);
}

/* The worker's call of a routine. 0 if that of another device runs: the
 * interrupt stays latched. `answered`: the host did what the routine would. */
static inline int isr_raise(uint32_t vector, int answered, int *claimed)
{
    int kept;
    *claimed = 1;
    if (answered) return 1;
    if (!isr_enter(0, &kept)) return 0;
    *claimed = kernel_raise_interrupt(vector);
    isr_leave(kept);
    return 1;
}

/* A disconnected object leaves its slot, unless another one was connected there
 * since. */
static inline void isr_forget(_Atomic uint32_t *slot, unsigned slots, uint32_t object)
{
    for (unsigned i = 0; i < slots; ++i) {
        uint32_t mine = object;
        if (mine) atomic_compare_exchange_strong(&slot[i], &mine, 0u);
    }
}
