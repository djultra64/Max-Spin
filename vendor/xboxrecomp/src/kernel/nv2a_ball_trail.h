/* Sort the ten 135030 copies by sample time for matching only. The GPU
 * still draws them in the title's depth order. Own work: djultra64. */
#ifndef NV2A_BALL_TRAIL_H
#define NV2A_BALL_TRAIL_H
#include "pc_frame_tag.h"
#include <float.h>
#include <math.h>
#include <string.h>

typedef struct {
    unsigned ticks[PC_BALL_TRAILS];     /* age in fifths of one update */
    double centre[PC_BALL_TRAILS][3];   /* position half an update earlier */
} BetweenTrail;

static inline int between_same_point(const float a[3], const float b[3])
{
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2];
}

/* 134400 appends the ball once per traversal, including inset cameras.
 * With two views the last three slots can be B,A,A or B,B,A. The two
 * copies of one position represent the same instant. Infer the run length
 * from the ring instead of assuming the main view was drawn first. */
static inline int between_trail_clock(const PcBallPath *a, const PcBallPath *b, unsigned views,
                                      double limit, BetweenTrail *out)
{
    if (!views || views > PC_TRAIL_SAMPLES - 3 || a->head >= PC_TRAIL_RING ||
        b->head != (a->head + views) % PC_TRAIL_RING) return 0;
    for (unsigned i = 0; i < 3; ++i)
        if (!between_same_point(a->xyz[i], b->xyz[views+i])) return 0;
    unsigned copies = 1;
    while (copies < views && between_same_point(b->xyz[copies], b->xyz[0])) ++copies;
    for (unsigned i = copies; i < views; ++i)
        if (!between_same_point(b->xyz[i], a->xyz[0])) return 0;
    for (unsigned i = 1; i < 3; ++i)
        if (i != copies && i != copies + views && !between_same_point(a->xyz[i], a->xyz[i-1])) return 0;

    /* Verify each interval that can contribute to a copy. At a bounce,
     * sample on the two segments through contact, never across the corner. */
    const float *p[4] = { b->xyz[0], a->xyz[0], a->xyz[copies], a->xyz[2] };
    const unsigned segments = views == 1 ? 3 : copies < 3 ? 2 : 1;
    for (unsigned i = 0; i < segments; ++i) {
        double norm = 0;
        for (unsigned c = 0; c < 3; ++c) {
            const double delta = (double)p[i][c] - p[i+1][c];
            norm += delta * delta;
        }
        if (!(norm <= limit * limit)) return 0;
    }
    for (unsigned i = 0; i < PC_BALL_TRAILS; ++i) {
        const unsigned delay = (copies - 1) * 5u;
        unsigned tick = i + 1 > delay ? i + 1 - delay : 0;
        if (views > 1 && tick > 5) tick = 5;
        out->ticks[i] = tick;
        const unsigned j = (2 * tick + 5) / 10;
        const double f = (2 * tick + 5) % 10 * 0.1;
        for (unsigned c = 0; c < 3; ++c)
            out->centre[i][c] = (1 - f) * p[j][c] + f * p[j+1][c];
    }
    return 1;
}

/* The x87 accumulator is stored as float after each addition of 2/10.
 * Recreate that rounding before comparing XYZ. The last sample may read
 * a small fraction of the fourth slot. No guest arithmetic is involved. */
static inline int between_trail_order(const PcReplayBall *const slots[PC_BALL_TRAILS],
                                     const BetweenTrail *clock, unsigned order[PC_BALL_TRAILS])
{
    const PcBallPath *p = &slots[0]->path;
    double want[PC_BALL_TRAILS][3], epsilon[PC_BALL_TRAILS][3];
    float age = 0;
    for (unsigned i = 0; i < PC_BALL_TRAILS; ++i) {
        age += 0.2f;
        const unsigned j = (unsigned)age;
        const float f = age - j;
        for (unsigned c = 0; c < 3; ++c) {
            const double x = (double)(1.0f - f) * p->xyz[j][c], y = (double)f * p->xyz[j+1][c];
            want[i][c] = x + y;
            if (!isfinite(want[i][c])) return 0;
            epsilon[i][c] = 4 * FLT_EPSILON * (1 + fabs(x) + fabs(y));
        }
        order[i] = PC_BALL_TRAILS;
    }
    for (unsigned slot = 0; slot < PC_BALL_TRAILS; ++slot) {
        const PcReplayBall *pose = slots[slot];
        if (memcmp(p, &pose->path, sizeof *p)) return 0;
        unsigned found = PC_BALL_TRAILS;
        for (unsigned i = 0; i < PC_BALL_TRAILS; ++i) {
            unsigned c = 0;
            while (c < 3 && fabs(pose->world[3][c] - want[i][c]) <= epsilon[i][c]) ++c;
            if (c != 3) continue;
            /* Ties between repeated camera samples are equivalent. A tie
             * between different instants leaves the whole trail at B. */
            if (found != PC_BALL_TRAILS && clock->ticks[found] != clock->ticks[i]) return 0;
            if (found == PC_BALL_TRAILS || order[found] != PC_BALL_TRAILS) found = i;
        }
        if (found == PC_BALL_TRAILS || order[found] != PC_BALL_TRAILS) return 0;
        order[found] = slot;
    }
    return 1;
}

#endif
