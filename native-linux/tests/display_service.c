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
    uint64_t due = 5 * SECOND;
    CHECK(pc_frame_clock_init(&clock, SECOND, 60));
    pc_display_clock(&told);
    CHECK(!told.ticks && !told.due[1]);
    for (unsigned i = 0; i < 60; ++i) due = pc_frame_clock_tick(&clock, due, due);
    pc_display_clock(&told);
    CHECK(due == 6 * SECOND && !told.moved_ns && told.due[1] == due * 100);
    CHECK(told.ticks == 60 && told.epoch == 1 && told.elapsed_ns == told.last_ns - UINT64_C(5000000000));

    /* The phase is recoverable. A stall costs only whole elapsed beats. */
    due = pc_frame_clock_tick(&clock, due + 50000, due);
    pc_display_clock(&told);
    CHECK(!told.skipped && !told.skipped_ns && told.phase_ns == 2916700);
    CHECK(told.last_ns == UINT64_C(6005000000));
    for (unsigned i = 0; i < 3; ++i) {
        due = pc_frame_clock_tick(&clock, due, due);
        CHECK(due * 100 == told.due[2]);
        pc_display_clock(&told);
    }
    CHECK(!told.phase_ns && !told.skipped);
    due = pc_frame_clock_tick(&clock, due + SECOND / 2, due);
    pc_display_clock(&told);
    CHECK(told.skipped == 30 && told.skipped_ns == 500000000 && !told.phase_ns);
    CHECK(told.elapsed_ns == told.last_ns - UINT64_C(5000000000));

    /* A fresh request expires on the timer, even without another present. */
    uint64_t generation = pc_display_generation(0);
    pc_display_steer(90000000, generation, (due + SECOND / 10) * 100);
    for (unsigned i = 0; i < 60; ++i) {
        pc_display_clock(&told);
        due = pc_frame_clock_tick(&clock, due, due);
        CHECK(due * 100 == told.due[2]);
    }
    pc_display_clock(&told);
    CHECK(told.spent_ns == 6 * 520800 && told.moved_ns == told.spent_ns);
    const int64_t before = told.moved_ns;
    pc_display_steer(0, generation, (due + SECOND) * 100);
    pc_display_generation(1);  /* hidden while no presents are running */
    due = pc_frame_clock_tick(&clock, due, due);
    pc_display_steer(0, generation, (due + SECOND) * 100); /* late writer */
    due = pc_frame_clock_tick(&clock, due, due);
    pc_display_clock(&told);
    CHECK(told.moved_ns == before);
    generation = pc_display_generation(0);
    pc_display_steer(0, generation, (due + SECOND) * 100);
    pc_display_hold();
    due = pc_frame_clock_tick(&clock, due, due);
    pc_display_clock(&told);
    CHECK(told.moved_ns == before);

    /* Neither a return, inactivity nor a new epoch refills the allowance. */
    pc_display_steer(0, generation, (due + SECOND) * 100);
    for (unsigned i = 0; i < 20; ++i) {
        const uint64_t now = due + (i == 0 ? 50000 : 0);
        due = pc_frame_clock_tick(&clock, now, due);
        CHECK(due - now >= 145833);
    }
    pc_display_clock(&told);
    CHECK(told.moved_ns == 0 && told.spent_ns == before);
    for (unsigned i = 0; i < 400; ++i) {
        pc_display_steer(INT64_C(3600000000000), generation, (due + SECOND) * 100);
        due = pc_frame_clock_tick(&clock, due, due);
    }
    pc_display_clock(&told);
    CHECK(told.spent_ns == 6 * 16666600 && told.moved_ns == told.spent_ns - before);
    pc_display_steer(0, generation, (due + 3 * SECOND) * 100);
    due = pc_frame_clock_tick(&clock, due + 2 * SECOND, due);
    pc_display_clock(&told);
    CHECK(told.epoch == 2 && told.ticks == 1 && !told.skipped && !told.elapsed_ns);
    CHECK(told.moved_ns == told.spent_ns - before);
    pc_display_resume();
    pc_display_clock(&told);
    CHECK(!told.due[1]);
    due = pc_frame_clock_tick(&clock, due, due);
    for (unsigned i = 0; i < 8000; ++i) {
        pc_display_steer(100000000, pc_display_generation(0), (due + SECOND) * 100);
        due = pc_frame_clock_tick(&clock, due, due);
    }
    pc_display_clock(&told);
    CHECK(told.epoch == 3 && told.ticks == 8001 && told.spent_ns == 6 * 16666600);
    CHECK(told.moved_ns == told.spent_ns - before);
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
