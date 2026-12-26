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
    PcReplayBall pose[PC_BALL_GROUPS][REPLAY_BALL_VIEWS];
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

static inline int replay_ball_publish(ReplayBallHistory *history, const PcFrameTag *t,
                                      unsigned group, const PcReplayBall *pose)
{
    if (group >= PC_BALL_GROUPS) return 0;
    ReplayBallFrame *f = replay_ball_try(history, t);
    if (!f) return 0;
    if (f->sequence != t->sequence || f->update != t->update) {
        f->sequence = t->sequence;
        f->update = t->update;
        f->seen = f->conflict = 0;
    }
    const unsigned bit = 1u << (group * REPLAY_BALL_VIEWS + t->view);
    if (!(f->seen & bit)) {
        memcpy(&f->pose[group][t->view], pose, sizeof *pose);
        f->seen |= bit;
    } else if (memcmp(&f->pose[group][t->view], pose, sizeof *pose)) f->conflict |= bit;
    const int known = !(f->conflict & bit);
    atomic_store_explicit(&f->busy, 0, memory_order_release);
    return known;
}

static inline int replay_ball_read(ReplayBallHistory *history, const PcFrameTag *t, PcReplayBall *pose)
{
    if (!(t->valid & PC_TAG_HAS_PASS) ||
        (t->pass != PC_TAG_PASS_BALL && t->pass != PC_TAG_PASS_BALL_SHADOW)) return 0;
    ReplayBallFrame *f = replay_ball_try(history, t);
    if (!f) return 0;
    const unsigned group = t->pass == PC_TAG_PASS_BALL ? PC_BALL_VISIBLE : PC_BALL_SHADOW;
    const unsigned bit = 1u << (group * REPLAY_BALL_VIEWS + t->view);
    const int known = f->sequence == t->sequence && f->update == t->update &&
                      (f->seen & ~f->conflict & bit);
    if (known) memcpy(pose, &f->pose[group][t->view], sizeof *pose);
    atomic_store_explicit(&f->busy, 0, memory_order_release);
    return known;
}

#endif
