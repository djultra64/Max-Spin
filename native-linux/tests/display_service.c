/* Contract between the host timer and the title. No hardware or game. djultra64. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
enum {
    NV2A_PCRTC_INTR_0, NV2A_PMC_INTR_EN_0,
    NV2A_PCRTC_INTR_VBLANK = 1, NV2A_PMC_INTR_PCRTC = 1u<<24, NV2A_VECTOR = 3
};
enum { NV2A_PGRAPH_INTR_EN = 2, NV2A_PGRAPH_INTR_ERROR = 1u<<20 };
static uint32_t regs[4], offered, slot[2], summary;
static int g_dpc_lock, dispatch, inside, g_dpc_head, g_dpc_tail, irql;
static int busy, accept, notified, attempts, failures, trials;
#define CHECK(x) do { if (!(x)) { ++failures; fprintf(stderr, "line %d: %s\n",__LINE__,#x); } } while (0)
#define BRIDGE_MEM32(a) slot[((a)-0x10000)/4]
static unsigned nv2a_rd(unsigned offset)
{
    if (offset == 0x00400720u) return regs[3];
    CHECK(offset < 3);
    return regs[offset];
}
static void nv2a_wr(unsigned offset, unsigned value) { regs[offset] = value; }
static unsigned nv2a_intr_summary(void) { return summary; }
static void xbox_Nv2aIntrUpdate(void) { if (!regs[0]) summary &= ~NV2A_PMC_INTR_PCRTC; }
static int xbox_DispatchLockTry(void) { if (busy) return 0; CHECK(!dispatch); return ++dispatch; }
static void xbox_DispatchLockLeave(void) { CHECK(dispatch); --dispatch; }
static void dpc_lock(void) { CHECK(dispatch && !inside); ++inside; }
static void LeaveCriticalSection(int *lock) { CHECK(lock == &g_dpc_lock && inside); --inside; }
static unsigned xbox_GetConnectedInterrupt(unsigned vector) { CHECK(vector == NV2A_VECTOR); return offered; }
static int xbox_IrqlEnterInterrupt(int level) { int old = irql; irql = level; return old; }
static void xbox_IrqlLeaveInterrupt(int level) { irql = level; }
static uint32_t kernel_set_event(uint32_t address)
{
    CHECK(!regs[0] && !summary && irql == 2 && dispatch && address == 0x50004);
    return ++notified;
}
typedef struct { long long QuadPart; } LARGE_INTEGER;
static int QueryPerformanceFrequency(LARGE_INTEGER *f) { f->QuadPart = 10000000; return 1; }
#include "kernel/pc_frame_clock.h"
#include "kernel/pc_display_service.inc"
#include "kernel/pc_frame_dispatch.inc"

static int receive(uint32_t object, uint32_t routine, uint32_t context, uint32_t word)
{
    ++attempts;
    CHECK(object == 0x10000 && routine == 0x20000 && context == 0x30000);
    CHECK(dispatch && !inside && irql == 2 && word == 0x10180121);
    return accept;
}

static int consume(uint32_t object, uint32_t routine, uint32_t context)
{
    ++attempts;
    CHECK(object == 0x10000 && routine == 0x20000 && context == 0x30000);
    CHECK(dispatch && !inside && irql == 2);
    if (accept) pc_display_acknowledge(0x50004);
    return accept;
}

int main(void)
{
    /* Nothing asks for a change: the clock keeps its own time. */
    PcFrameClock clock;
    PcDisplayClock told;
    enum { SECOND = 10000000 };
    uint64_t due = 5 * SECOND, before;
    CHECK(pc_frame_clock_init(&clock, SECOND, 60));
    pc_display_clock(&told);
    CHECK(!pc_display_next_tick(1) && !told.ticks && !told.elapsed_ns);
    for (unsigned i = 0; i < 60; ++i) due = pc_frame_clock_tick(&clock, due, due);
    CHECK(due == 6 * SECOND && !pc_display_shift());
    CHECK(pc_display_next_tick(1) == UINT64_C(6000000000));

    /* The shift asked for is reached in small steps, at most 1/32 later. What
     * is told of the coming ticks includes the steps, and comes true. */
    pc_display_steer(2000000);
    unsigned steps = 0;
    while (pc_display_shift() != 2000000 && steps++ < 100) {
        const uint64_t second = pc_display_next_tick(2);
        const int64_t shift = pc_display_shift_after(1);
        due = pc_frame_clock_tick(&clock, due, due);
        CHECK(second <= due * 100 && due * 100 - second <= 200);
        CHECK(pc_display_shift() == shift);
    }
    CHECK(steps == 4 && pc_frame_clock_steer(&clock) == 0);
    pc_display_steer(0);
    CHECK(pc_display_shift_after(3) == 2000000 - 3 * 260400);
    for (steps = 0; pc_display_shift() && steps < 100; ++steps) due = pc_frame_clock_tick(&clock, due, due);
    CHECK(steps == 8);

    /* What a late tick has left to make up for is part of it, while the clock
     * is moved as well. */
    pc_display_steer(8000000);
    due = pc_frame_clock_tick(&clock, due + 60000, due);
    CHECK(clock.behind > 39000 && clock.behind < 39300);
    for (steps = 0; steps < 6; ++steps) {
        const uint64_t second = pc_display_next_tick(2), third = pc_display_next_tick(3);
        due = pc_frame_clock_tick(&clock, due, due);
        CHECK(llabs((long long)(second - due * 100)) <= 200);
        CHECK(llabs((long long)(third - pc_display_next_tick(2))) <= 200);
    }
    CHECK(!clock.behind);
    for (steps = 0; pc_display_shift() && steps < 100; ++steps) {
        pc_display_steer(0);
        due = pc_frame_clock_tick(&clock, due, due);
    }

    /* A request ends by itself, wherever the clock is by then, and at once if
     * it is withdrawn. No request reaches farther than six periods. */
    pc_display_steer(90000000);
    for (steps = 0; steps < 200; ++steps) due = pc_frame_clock_tick(&clock, due, due);
    /* In the other 170 ticks its own schedule took a part of that over. */
    CHECK(pc_display_moved() == PC_FRAME_SHIFT_LEASE * 520800);
    CHECK(pc_display_shift() == pc_display_moved() - 170 * 13800);
    before = (uint64_t)pc_display_moved();
    const uint64_t place = due;
    pc_display_steer(0);
    pc_display_hold();
    due = pc_frame_clock_tick(&clock, due, due);
    CHECK((uint64_t)pc_display_moved() == before && due - place <= SECOND / 60 + 1);
    CHECK(pc_display_shift_after(9) == pc_display_shift());
    for (steps = 0; steps < 400; ++steps) {
        pc_display_steer(INT64_C(3600000000000));
        due = pc_frame_clock_tick(&clock, due, due);
    }
    CHECK(pc_display_shift() == 6 * 16666600);
    pc_display_hold();
    /* The clock itself does not change while that goes on. */
    before = (uint64_t)pc_display_moved();
    for (steps = 0; steps < 8000 && pc_display_shift(); ++steps) {
        const uint64_t last = due;
        due = pc_frame_clock_tick(&clock, due, due);
        CHECK(due - last - SECOND / 60 <= 1);
    }
    CHECK(steps > 6 * PC_FRAME_SHIFT_SETTLE && steps < 6 * PC_FRAME_SHIFT_SETTLE + 50);
    CHECK((uint64_t)pc_display_moved() == before);
    for (steps = 0; steps < 400; ++steps) {
        pc_display_steer(INT64_C(3600000000000));
        due = pc_frame_clock_tick(&clock, due, due);
    }
    pc_display_hold();

    /* Every tick is accounted for, with a stall of half a second as well. */
    for (steps = 0; steps < 1000; ++steps) due = pc_frame_clock_tick(&clock, due + (steps == 500 ? SECOND / 2 : 0), due);
    pc_display_clock(&told);
    CHECK(told.elapsed_ns == (int64_t)(due - 5 * SECOND) * 100 && told.moved_ns == 6 * 16666600 - 1000 * 13800);
    CHECK(told.dropped_ns > 499999000 && told.dropped_ns < 500001000);
    CHECK(llabs(told.elapsed_ns - told.dropped_ns - told.settled_ns - told.moved_ns
                - (int64_t)told.ticks * 1000000000 / 60) < 1000);
    for (unsigned bits=0; bits<256; ++bits) {
        ++trials;
        notified = attempts = 0;
        irql = 1;
        slot[0] = 0x20000;
        slot[1] = 0x30000;
        pc_display_connect(bits & 1 ? NULL : consume);
        busy = bits & 2;
        g_dpc_tail = bits & 4;
        offered = bits & 8 ? 0 : 0x10000;
        regs[0] = bits & 16 ? 3 : 1;
        regs[1] = bits & 32 ? 0 : 1;
        summary = NV2A_PMC_INTR_PCRTC | (bits & 64 ? 0x1000 : 0);
        accept = !(bits & 128);
        int active = pc_display_deliver();
        CHECK(active == (bits == 0));
        CHECK(attempts == ((bits & 127) == 0));
        CHECK(notified == active && !inside && !dispatch && irql == 1);
        CHECK(regs[0] == (active ? 0 : (bits & 16 ? 3 : 1)));
        CHECK(summary == (active ? 0 : (NV2A_PMC_INTR_PCRTC | (bits & 64 ? 0x1000 : 0))));
    }
    for (unsigned bits = 0; bits < 512; ++bits) {
        ++trials;
        notified = attempts = 0;
        pc_display_connect_frame(bits & 1 ? NULL : receive);
        busy = bits & 2;
        g_dpc_tail = bits & 4;
        offered = bits & 8 ? 0 : 0x10000;
        regs[1] = bits & 16 ? 0 : 1;
        regs[2] = bits & 32 ? 0 : NV2A_PGRAPH_INTR_ERROR;
        regs[3] = bits & 64 ? 0 : 1;
        summary = bits & 128 ? NV2A_PMC_INTR_PCRTC : 0;
        accept = !(bits & 256);
        CHECK(pc_submit_queued_frame(0x10180121) == (bits == 0));
        CHECK(attempts == ((bits & 255) == 0));
        CHECK(!notified && !inside && !dispatch && irql == 1);
    }
    printf("%s %d display scheduling combinations\n", failures ? "FAIL" : "PASS",trials);
    return failures ? 1 : 0;
}
