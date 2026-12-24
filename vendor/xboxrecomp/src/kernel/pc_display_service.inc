/* Included by the kernel timer owner after the shadow event and GPU helpers.
 * The host clock coexists with titles and phases still using the full IRQ.
 * Own work: djultra64. */
#include <stdatomic.h>
#include "pc_display.h"

static _Atomic(PcDisplayService) pc_display_service;
static _Atomic(PcFrameService) pc_frame_service;

void pc_display_connect_frame(PcFrameService service)
{
    atomic_store_explicit(&pc_frame_service, service, memory_order_release);
}

void pc_display_connect(PcDisplayService service)
{
    atomic_store_explicit(&pc_display_service, service, memory_order_release);
}

static int64_t pc_display_ticks(void)
{
    static _Atomic int64_t known;
    int64_t ticks = atomic_load_explicit(&known, memory_order_relaxed);
    LARGE_INTEGER frequency;
    if (!ticks && QueryPerformanceFrequency(&frequency)) {
        ticks = frequency.QuadPart;
        atomic_store_explicit(&known, ticks, memory_order_relaxed);
    }
    return ticks;
}

static int64_t pc_display_ns(int64_t ticks)
{
    const int64_t f = pc_display_ticks();
    return f > 0 ? ticks / f * 1000000000 + ticks % f * 1000000000 / f : 0;
}

void pc_display_steer(int64_t shift_ns)
{
    atomic_store_explicit(&pc_frame_shift_wanted, (int64_t)((double)shift_ns * 1e-9 * (double)pc_display_ticks()),
                          memory_order_relaxed);
    atomic_store_explicit(&pc_frame_shift_lease, PC_FRAME_SHIFT_LEASE, memory_order_release);
}

void pc_display_hold(void)
{
    atomic_store_explicit(&pc_frame_shift_lease, 0, memory_order_release);
}

int64_t pc_display_shift(void)
{
    return pc_display_ns(atomic_load_explicit(&pc_frame_shift, memory_order_relaxed));
}

int64_t pc_display_moved(void)
{
    return pc_display_ns(atomic_load_explicit(&pc_frame_shift, memory_order_relaxed)
                         + atomic_load_explicit(&pc_frame_settled, memory_order_relaxed));
}

int64_t pc_display_shift_after(unsigned ticks)
{
    return pc_display_ns(pc_frame_shift_after(ticks));
}

uint64_t pc_display_next_tick(unsigned ticks)
{
    const uint64_t deadline = atomic_load_explicit(&pc_frame_deadline, memory_order_acquire);
    const uint64_t period = atomic_load_explicit(&pc_frame_period, memory_order_relaxed);
    if (!deadline || !period || !ticks) return 0;
    const int64_t moved = pc_frame_shift_after(ticks - 1u)
        - atomic_load_explicit(&pc_frame_shift, memory_order_relaxed);
    return (uint64_t)pc_display_ns((int64_t)(deadline + (ticks - 1u) * period - pc_frame_made_up(ticks - 1u))
                                   + moved);
}

void pc_display_clock(PcDisplayClock *clock)
{
    const uint64_t ideal = atomic_load_explicit(&pc_frame_ideal, memory_order_relaxed);
    clock->ticks = atomic_load_explicit(&pc_frame_ticks, memory_order_relaxed);
    clock->elapsed_ns = clock->ticks ? pc_display_ns((int64_t)(atomic_load(&pc_frame_deadline)
                                                              - atomic_load(&pc_frame_first))) : 0;
    clock->moved_ns = pc_display_shift();
    clock->settled_ns = pc_display_moved() - clock->moved_ns;
    clock->dropped_ns = clock->elapsed_ns - pc_display_ns((int64_t)ideal) - clock->moved_ns - clock->settled_ns;
}

void pc_display_acknowledge(uint32_t event_address)
{
    /* Only the display bit belongs to this clock. Keep other sources live. */
    nv2a_wr(NV2A_PCRTC_INTR_0, nv2a_rd(NV2A_PCRTC_INTR_0) & ~NV2A_PCRTC_INTR_VBLANK);
    xbox_Nv2aIntrUpdate();
    (void)kernel_set_event(event_address);
}

static int pc_display_deliver(void)
{
    PcDisplayService service = atomic_load_explicit(&pc_display_service, memory_order_acquire);
    if (!service || !xbox_DispatchLockTry()) return 0;

    /* Do not get ahead of a previously queued callback. After this point a
     * new arrival will be drained by kernel_nv2a_deliver after this call. */
    int handled = 0;
    dpc_lock();
    const int idle = g_dpc_head == g_dpc_tail;
    LeaveCriticalSection(&g_dpc_lock);
    const uint32_t object = xbox_GetConnectedInterrupt(NV2A_VECTOR);
    if (idle && object && nv2a_rd(NV2A_PMC_INTR_EN_0) == 1 &&
        nv2a_rd(NV2A_PCRTC_INTR_0) == NV2A_PCRTC_INTR_VBLANK &&
        nv2a_intr_summary() == NV2A_PMC_INTR_PCRTC) {
        const int previous = xbox_IrqlEnterInterrupt(2);
        handled = service(object, BRIDGE_MEM32(object), BRIDGE_MEM32(object+4));
        xbox_IrqlLeaveInterrupt(previous);
    }
    xbox_DispatchLockLeave();
    return handled;
}
