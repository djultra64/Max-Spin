/* Whether one of the game's pictures came late, and through whom. djultra64.
 *
 * The display clock lets a picture go at its slot. An attempt at a picture in
 * between ends before that, and the executor then only waits for the clock. So
 *  - an attempt that is still at work at the slot, or when the picture is let
 *    go, delays it,
 *  - so does work of it that the game's own has to wait for afterwards, or if
 *    the window gets the picture too long after it was let go. What the call
 *    does after that, as a copy for a screenshot, does not count,
 *    A replay's that is kept has a refresh left for such a wait, so only its
 *    own time counts,
 *  - a picture that is let go late while nothing was at work any more was held
 *    by the clock itself. It moves now and then, also in live play.
 * If both happen the attempt is blamed. A picture that the window got too late
 * can still have reached the display at its refresh. Where the driver tells its
 * times, that decides. */
#ifndef NV2A_BETWEEN_LATE_H
#define NV2A_BETWEEN_LATE_H
#include <stdint.h>

typedef enum {
    BETWEEN_IN_TIME, BETWEEN_OVERRAN, BETWEEN_WAITED, BETWEEN_PRESENT, BETWEEN_CLOCK,
    BETWEEN_LOST,                       /* it was kept for later and never shown */
    BETWEEN_MISSED                      /* the window had it in time, the display showed it a refresh late */
} BetweenCause;
typedef struct {
    uint64_t slot;                      /* when it was expected to be let go */
    uint64_t due;                       /* a replay's, kept until then on purpose, else 0 */
    uint64_t ended;                     /* the attempt was over */
    uint64_t released;                  /* it was let go */
    uint64_t presented;                 /* the window got it */
    int again;                          /* it had been let go before the attempt was over */
    int waited;                         /* the game's work had to wait for the attempt's */
    int drawn;                          /* the attempt gave the GPU work */
} BetweenTurn;

static inline BetweenCause between_cause(const BetweenTurn *t, uint64_t late, uint64_t moved)
{
    const uint64_t let_go = t->released > t->slot ? t->released : t->slot;
    const uint64_t from = t->due > let_go ? t->due : let_go;
    if (t->due ? t->ended > t->due : t->again || t->ended > t->slot) return BETWEEN_OVERRAN;
    if (t->waited && !t->due) return BETWEEN_WAITED;
    if (t->drawn && t->presented > from + late) return BETWEEN_PRESENT;
    return let_go > t->slot + moved ? BETWEEN_CLOCK : BETWEEN_IN_TIME;
}

/* How long after its slot a picture reaches the display if nothing is wrong:
 * the shortest of the last times. One that came half a refresh later or more
 * was late, and is not among them, so a series of late ones does not become
 * what is usual. With a new passage or another clock it begins again. */
enum { BETWEEN_USUAL = 9, BETWEEN_USUAL_LEAST = 5 };
typedef struct { int64_t ns[BETWEEN_USUAL]; unsigned n; } BetweenUsual;
static inline int64_t between_usual(const BetweenUsual *u)
{
    const unsigned n = u->n < BETWEEN_USUAL ? u->n : BETWEEN_USUAL;
    int64_t least = INT64_MAX;
    for (unsigned i = 0; i < n; ++i) if (u->ns[i] < least) least = u->ns[i];
    return least;
}
static inline void between_usual_add(BetweenUsual *u, int64_t ns, int64_t refresh)
{
    if (u->n && ns > between_usual(u) + refresh / 2) return;
    if (u->n && ns < between_usual(u) - refresh / 2) u->n = 0;     /* those were the late ones */
    u->ns[u->n++ % BETWEEN_USUAL] = ns;
}

/* Whether one was shown a refresh late or more: 1 or 0, and -1 if there is too
 * little to compare it with. Then the time at which the window got it stands. */
static inline int between_shown_late(const BetweenUsual *u, int64_t ns, int64_t refresh)
{
    if (u->n < BETWEEN_USUAL_LEAST) return -1;
    return ns > between_usual(u) + refresh / 2;
}

/* A picture whose time at the display is still to come. `doubted`: the window
 * got it late. known: 1 shown at `after` its slot, -1 never known, 0 not yet.
 * It is not waited for longer than BETWEEN_PATIENCE pictures: the driver can
 * have been asked for none, or answer never. */
enum { BETWEEN_PATIENCE = 8 };
typedef enum { WATCH_WAIT, WATCH_FINE, WATCH_LATE, WATCH_MISSED } BetweenSeen;
static inline BetweenSeen between_seen(BetweenUsual *u, int doubted, unsigned age, int known, int64_t after,
                                       int64_t refresh)
{
    if (!known && age < BETWEEN_PATIENCE) return WATCH_WAIT;
    const int late = known > 0 ? between_shown_late(u, after, refresh) : -1;
    if (known > 0) between_usual_add(u, after, refresh);
    if (doubted) return late ? WATCH_LATE : WATCH_FINE;
    return late > 0 ? WATCH_MISSED : WATCH_FINE;
}

/* Steps left out after failed attempts. The first failure costs only its own
 * step. While nothing comes of them the pauses double, up to the most. Each
 * picture shown halves the next one, so a scene where one step in four is too
 * tight loses that one and not those around it. */
typedef struct { uint32_t left, next, estimates; } BetweenPause;
static inline void between_pause_failed(BetweenPause *p, uint32_t most)
{
    p->estimates = 0;
    p->left = p->next;
    p->next = !p->next ? 1 : p->next * 2 < most ? p->next * 2 : most;
}
/* An estimate changes only when the renderer gets another look. Leave at
 * most two steps between looks, without spending or clearing the backoff
 * from actual waits or missed deadlines. */
static inline void between_pause_estimated(BetweenPause *p)
{
    p->left = p->estimates;
    if (p->estimates < 2) ++p->estimates;
}
static inline void between_pause_shown(BetweenPause *p) { p->next /= 2; p->estimates = 0; }

/* Whether a step is tried at all. All of this is of one passage: the next one
 * begins with nothing left over.
 * calm: steps left out after the title or the clock was late by itself, which
 * is only said of what was seen, never of what is expected. */
typedef struct {
    BetweenPause pause;
    uint32_t calm;
    int delays;                         /* of the title's pictures, through the ones in between */
    int ended;                          /* that was too often */
} BetweenPlan;
typedef enum { PLAN_TRY, PLAN_ENDED, PLAN_DOUBT, PLAN_PAUSE, PLAN_CALM } BetweenAnswer;
static inline BetweenAnswer between_plan(BetweenPlan *p, int doubt)
{
    if (p->ended) return PLAN_ENDED;
    if (doubt) return PLAN_DOUBT;       /* whether the last one was late is still to be told */
    if (p->pause.left) {
        --p->pause.left;
        return PLAN_PAUSE;
    }
    if (p->calm) {
        --p->calm;
        return PLAN_CALM;
    }
    return PLAN_TRY;
}

/* The title's picture was late. `most` delays end the attempts until the next
 * passage. One that only the display saw can have another reason, so it takes
 * a second. */
static inline void between_plan_delayed(BetweenPlan *p, BetweenCause cause, int most, uint32_t calm)
{
    if (cause == BETWEEN_IN_TIME) return;
    if (cause != BETWEEN_CLOCK && ++p->delays >= most && !(cause == BETWEEN_MISSED && p->delays == 1)) p->ended = 1;
    else p->calm = calm;
}
#endif
