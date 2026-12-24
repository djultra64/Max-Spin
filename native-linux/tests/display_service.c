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
    /* The shift asked for is reached in small steps, at most 1/32 later. */
    PcFrameClock clock;
    CHECK(pc_frame_clock_init(&clock, 10000000, 60));
    pc_display_steer(2000000);
    unsigned steps = 0;
    while (pc_display_shift() != 2000000 && steps++ < 100) (void)pc_frame_clock_steer(&clock);
    CHECK(steps == 4 && pc_frame_clock_steer(&clock) == 0);
    pc_display_steer(0);
    for (steps = 0; pc_display_shift() && steps < 100; ++steps) (void)pc_frame_clock_steer(&clock);
    CHECK(steps == 16);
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
