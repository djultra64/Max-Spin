/* A missed acquire must be reflected in the next queued interval. djultra64. */
#include <assert.h>
#include <stdio.h>
#include "pc_present_stats.h"

int main(void)
{
    PcPresentStats s = {0};
    PcPresentReport r = pc_present_finish(&s);
    assert(!r.queued && !r.skipped && !r.samples);
    pc_present_observe(&s, 1, 100);
    pc_present_observe(&s, 0, 150);
    pc_present_observe(&s, 1, 300);
    pc_present_observe(&s, 1, 400);
    r = pc_present_finish(&s);
    assert(r.queued == 3 && r.skipped == 1 && r.samples == 2);
    assert(r.low == 100 && r.p50 == 100 && r.high == 200);
    assert(r.p95 == 200 && r.p99 == 200);
    /* Continue across window boundaries and sort a variable frame sequence. */
    int64_t now = 400;
    for (unsigned i = 100; i; --i)
        pc_present_observe(&s, 1, now += i);
    r = pc_present_finish(&s);
    assert(r.samples == 100 && r.p50 == 50 && r.p95 == 95 && r.p99 == 99);
    assert(r.low == 1 && r.high == 100 && r.queued == 100 && !r.skipped);
    /* Failed timestamps, clock discontinuity and an all-skipped window. */
    pc_present_observe(&s, 1, 0);
    pc_present_observe(&s, 1, 100);
    pc_present_observe(&s, 1, 80);
    pc_present_observe(&s, 1, 90);
    r = pc_present_finish(&s);
    assert(r.queued == 4 && r.samples == 1 && r.high == 10);
    pc_present_observe(&s, 0, 0);
    r = pc_present_finish(&s);
    assert(r.skipped == 1 && !r.samples && !r.queued);
    now = 90;
    for (unsigned i = 1; i <= PC_PRESENT_CAP + 5; ++i)
        pc_present_observe(&s, 1, now += i);
    r = pc_present_finish(&s);
    assert(r.queued == PC_PRESENT_CAP + 5 && r.samples == PC_PRESENT_CAP);
    assert(r.low == 6 && r.high == PC_PRESENT_CAP + 5);
    puts("PASS queue statistics");
    return 0;
}
