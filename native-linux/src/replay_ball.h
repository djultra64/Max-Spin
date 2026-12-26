/* Copies of a confirmed model as it is submitted, separate from the per-draw
 * tags. No executor access to guest memory. Own work: djultra64. */
#ifndef TOPSPIN_REPLAY_BALL_H
#define TOPSPIN_REPLAY_BALL_H

#include "kernel/pc_frame_tag.h"
#include <stdatomic.h>
#include <string.h>

enum { REPLAY_BALL_HISTORY = 16, REPLAY_BALL_VIEWS = 6 };
_Static_assert(PC_BALL_GROUPS <= 16 && PC_TRAIL_SAMPLES >= REPLAY_BALL_VIEWS + 3, "replay trail bounds");
typedef struct {
    atomic_bool busy;
    uint32_t sequence, update;
    uint16_t seen[REPLAY_BALL_VIEWS], conflict[REPLAY_BALL_VIEWS];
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
        memset(f->seen, 0, sizeof f->seen);
        memset(f->conflict, 0, sizeof f->conflict);
    }
    const unsigned bit = 1u << group;
    if (!(f->seen[t->view] & bit)) {
        memcpy(&f->pose[group][t->view], pose, sizeof *pose);
        f->seen[t->view] |= bit;
    } else if (memcmp(&f->pose[group][t->view], pose, sizeof *pose)) f->conflict[t->view] |= bit;
    const int known = !(f->conflict[t->view] & bit);
    atomic_store_explicit(&f->busy, 0, memory_order_release);
    return known;
}

static inline int replay_ball_read(ReplayBallHistory *history, const PcFrameTag *t, PcReplayBall *pose)
{
    if (!(t->valid & PC_TAG_HAS_PASS) || pc_ball_held(t->pass)) return 0;
    const unsigned group = pc_ball_group(t->pass);
    if (group >= PC_BALL_GROUPS) return 0;
    ReplayBallFrame *f = replay_ball_try(history, t);
    if (!f) return 0;
    const unsigned bit = 1u << group;
    const int known = f->sequence == t->sequence && f->update == t->update &&
                      (f->seen[t->view] & ~f->conflict[t->view] & bit);
    if (known) memcpy(pose, &f->pose[group][t->view], sizeof *pose);
    atomic_store_explicit(&f->busy, 0, memory_order_release);
    return known;
}

#endif
