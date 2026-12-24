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

void pc_display_steer(int64_t shift_ns)
{
    atomic_store_explicit(&pc_frame_shift_wanted, (int64_t)((double)shift_ns * 1e-9 * (double)pc_display_ticks()),
                          memory_order_relaxed);
}

int64_t pc_display_shift(void)
{
    const int64_t ticks = pc_display_ticks();
    const int64_t shift = atomic_load_explicit(&pc_frame_shift, memory_order_relaxed);
    return ticks > 0 ? (int64_t)((double)shift * 1e9 / (double)ticks) : 0;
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
