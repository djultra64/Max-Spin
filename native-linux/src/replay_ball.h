/* Copies of a confirmed model as it is submitted, separate from the per-draw
 * tags. No executor access to guest memory. Own work: djultra64. */
#ifndef TOPSPIN_REPLAY_BALL_H
#define TOPSPIN_REPLAY_BALL_H

#include "kernel/pc_frame_tag.h"
#include <stdatomic.h>
#include <string.h>

enum { REPLAY_BALL_HISTORY = 16, REPLAY_BALL_VIEWS = 6 };
typedef struct {
    atomic_bool busy;
    uint32_t sequence, update;
    unsigned seen, conflict;
    float world[REPLAY_BALL_VIEWS][4][4];
} ReplayBallFrame;
typedef struct { ReplayBallFrame frame[REPLAY_BALL_HISTORY]; } ReplayBallHistory;

/* A private history for one worker. The writer and reader can each give up
 * immediately, including when the executor is sixteen updates behind. */
static inline ReplayBallFrame *replay_ball_try(ReplayBallHistory *history, const PcFrameTag *t)
{
    const unsigned need = PC_TAG_HAS_PHASE | PC_TAG_HAS_SEQUENCE | PC_TAG_HAS_UPDATE | PC_TAG_HAS_VIEW;
    if ((t->valid & need) != need || (t->valid & PC_TAG_HAS_ACTOR) ||
        t->phase != PC_TAG_PHASE_REPLAY || !t->sequence || !t->update ||
        t->view >= REPLAY_BALL_VIEWS ||
        (t->flags & (PC_TAG_WHOLE | PC_TAG_INTERMEDIATE | PC_TAG_MIXED)) != PC_TAG_WHOLE) return NULL;
    ReplayBallFrame *f = &history->frame[t->update % REPLAY_BALL_HISTORY];
    return atomic_exchange_explicit(&f->busy, 1, memory_order_acquire) ? NULL : f;
}

static inline int replay_ball_publish(ReplayBallHistory *history, const PcFrameTag *t, const void *world)
{
    ReplayBallFrame *f = replay_ball_try(history, t);
    if (!f) return 0;
    if (f->sequence != t->sequence || f->update != t->update) {
        f->sequence = t->sequence;
        f->update = t->update;
        f->seen = f->conflict = 0;
    }
    const unsigned bit = 1u << t->view;
    if (!(f->seen & bit)) {
        memcpy(f->world[t->view], world, sizeof f->world[0]);
        f->seen |= bit;
    } else if (memcmp(f->world[t->view], world, sizeof f->world[0])) f->conflict |= bit;
    const int known = !(f->conflict & bit);
    atomic_store_explicit(&f->busy, 0, memory_order_release);
    return known;
}

static inline int replay_ball_read(ReplayBallHistory *history, const PcFrameTag *t, float world[4][4])
{
    if (!(t->valid & PC_TAG_HAS_PASS) || t->pass != PC_TAG_PASS_BALL) return 0;
    ReplayBallFrame *f = replay_ball_try(history, t);
    if (!f) return 0;
    const int known = f->sequence == t->sequence && f->update == t->update &&
                      (f->seen & ~f->conflict & (1u << t->view));
    if (known) memcpy(world, f->world[t->view], sizeof f->world[0]);
    atomic_store_explicit(&f->busy, 0, memory_order_release);
    return known;
}

#endif
