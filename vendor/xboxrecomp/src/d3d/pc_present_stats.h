/* Successful host queue submissions, independent of guest flip requests.
 * Ticks measure CPU returns from vkQueuePresentKHR, not scanout. djultra64. */
#ifndef PC_PRESENT_STATS_H
#define PC_PRESENT_STATS_H

#include <stdint.h>
#include <stdlib.h>

enum { PC_PRESENT_CAP = 512 };

typedef struct {
    int64_t last, ticks[PC_PRESENT_CAP];
    unsigned next, samples, queued, skipped;
} PcPresentStats;

typedef struct {
    unsigned samples, queued, skipped;
    int64_t low, p50, p95, p99, high;
} PcPresentReport;

static inline void pc_present_observe(PcPresentStats *s, int queued, int64_t tick)
{
    if (!queued) {
        ++s->skipped;
        return; /* A gap is part of the interval to the next accepted frame. */
    }
    ++s->queued;
    if (s->last > 0 && tick > s->last) {
        s->ticks[s->next] = tick - s->last;
        s->next = (s->next + 1) % PC_PRESENT_CAP;
        if (s->samples < PC_PRESENT_CAP) ++s->samples;
    }
    s->last = tick;
}

static inline int pc_present_compare(const void *a, const void *b)
{
    const int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return (x > y) - (x < y);
}

static inline PcPresentReport pc_present_finish(PcPresentStats *s)
{
    PcPresentReport r = {0};
    const unsigned n = s->samples;
    r.samples = n;
    r.queued = s->queued;
    r.skipped = s->skipped;
    if (n) {
        /* Nearest-rank quantiles over the last at most 512 intervals. */
        qsort(s->ticks, n, sizeof s->ticks[0], pc_present_compare);
        r.low = s->ticks[0];
        r.p50 = s->ticks[(n * 50 - 1) / 100];
        r.p95 = s->ticks[(n * 95 - 1) / 100];
        r.p99 = s->ticks[(n * 99 - 1) / 100];
        r.high = s->ticks[n - 1];
    }
    s->next = s->samples = s->queued = s->skipped = 0;
    return r;
}

#endif
