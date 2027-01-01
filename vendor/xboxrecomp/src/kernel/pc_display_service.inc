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

uint64_t pc_display_generation(int invalidate)
{
    if (invalidate) return ++pc_frame_generation;
    return pc_frame_generation;
}

void pc_display_resume(void)
{
    ++pc_frame_generation;
    pc_frame_resume = 1;
}

void pc_display_steer(int64_t shift_ns, uint64_t generation, uint64_t expires_ns)
{
    const uint64_t f = (uint64_t)pc_display_ticks();
    if (shift_ns < 0) shift_ns = 0;
    if (shift_ns > 100000000) shift_ns = 100000000;
    pc_frame_request((PcFrameTarget){ generation,
        expires_ns / 1000000000 * f + expires_ns % 1000000000 * f / 1000000000,
        shift_ns * (int64_t)f / 1000000000 });
}

void pc_display_hold(void)
{
    pc_frame_request((PcFrameTarget){0});
}

void pc_display_clock(PcDisplayClock *clock)
{
    *clock = (PcDisplayClock){0};
    for (unsigned retry = 0; retry < 4; ++retry) {
        const uint64_t version = pc_frame_report.version;
        if (version & 1) continue;
        PcFrameClock c = {
            .epoch = pc_frame_report.epoch, .ticks = pc_frame_report.ticks,
            .first = pc_frame_report.first, .last = pc_frame_report.last,
            .skipped = pc_frame_report.skipped, .skipped_time = pc_frame_report.skipped_time,
            .period = pc_frame_report.period, .phase = pc_frame_report.phase,
            .remainder = pc_frame_report.remainder, .denominator = pc_frame_report.denominator,
            .behind = pc_frame_report.behind, .release = pc_frame_report.release
        };
        int64_t shift = pc_frame_shift, spent = pc_frame_spent;
        const PcFrameTarget target = pc_frame_target();
        if (version != pc_frame_report.version) continue;
        if (!c.ticks || pc_frame_resume) return;
        clock->epoch = c.epoch;
        clock->ticks = c.ticks;
        clock->skipped = c.skipped;
        clock->last_ns = (uint64_t)pc_display_ns((int64_t)c.last);
        clock->elapsed_ns = (uint64_t)pc_display_ns((int64_t)(c.last - c.first));
        clock->skipped_ns = (uint64_t)pc_display_ns((int64_t)c.skipped_time);
        clock->phase_ns = (uint64_t)pc_display_ns((int64_t)c.behind);
        clock->moved_ns = pc_display_ns(shift);
        clock->spent_ns = pc_display_ns(spent);
        for (unsigned i = 1; i <= PC_DISPLAY_LOOKAHEAD; ++i) {
            clock->due[i] = (uint64_t)pc_display_ns((int64_t)c.release);
            pc_frame_advance(&c, c.release, c.release, target, &shift, &spent);
        }
        return;
    }
}

void pc_display_acknowledge(uint32_t event_address)
{
    if (pumping) { (void)kernel_set_event(event_address); return; }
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
