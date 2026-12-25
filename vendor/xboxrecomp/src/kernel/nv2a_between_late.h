/* Whether one of the game's pictures came late, and through whom. djultra64.
 *
 * The display clock lets a picture go at its slot. An attempt at a picture in
 * between ends before that, and the executor then only waits for the clock. So
 *  - an attempt that is still at work at the slot, or when the picture is let
 *    go, delays it,
 *  - so does work of it that the game's own has to wait for afterwards, or if
 *    the window gets the picture too long after it was let go. What the call
 *    does after that, as a copy for a screenshot, does not count,
 *  - a picture that is let go late while nothing was at work any more was held
 *    by the clock itself. It moves now and then, also in live play.
 * If both happen the attempt is blamed. A picture that the window got too late
 * can still have reached the display at its refresh. Where the driver tells its
 * times, that decides. */
#ifndef NV2A_BETWEEN_LATE_H
#define NV2A_BETWEEN_LATE_H
#include <stdint.h>

typedef enum { BETWEEN_IN_TIME, BETWEEN_OVERRAN, BETWEEN_WAITED, BETWEEN_PRESENT, BETWEEN_CLOCK } BetweenCause;
typedef struct {
    uint64_t slot;                      /* when it was expected to be let go */
    uint64_t ended;                     /* the attempt was over */
    uint64_t released;                  /* it was let go */
    uint64_t presented;                 /* the window got it */
    int again;                          /* it had been let go before the attempt was over */
    int waited;                         /* the game's work had to wait for the attempt's */
    int drawn;                          /* the attempt gave the GPU work */
} BetweenTurn;

static inline BetweenCause between_cause(const BetweenTurn *t, uint64_t late, uint64_t moved)
{
    const uint64_t from = t->released > t->slot ? t->released : t->slot;
    if (t->again || t->ended > t->slot) return BETWEEN_OVERRAN;
    if (t->waited) return BETWEEN_WAITED;
    if (t->drawn && t->presented > from + late) return BETWEEN_PRESENT;
    return from > t->slot + moved ? BETWEEN_CLOCK : BETWEEN_IN_TIME;
}

/* How long after its slot a picture usually reaches the display, from the last
 * ones that were not late: the middle one. */
enum { BETWEEN_USUAL = 9, BETWEEN_USUAL_LEAST = 5 };
typedef struct { int64_t ns[BETWEEN_USUAL]; unsigned n; } BetweenUsual;
static inline void between_usual_add(BetweenUsual *u, int64_t ns) { u->ns[u->n++ % BETWEEN_USUAL] = ns; }

/* Whether one was shown a refresh late or more. 1 also if there is nothing to
 * compare it with: then the time of its present stands. */
static inline int between_shown_late(const BetweenUsual *u, int64_t ns, int64_t refresh)
{
    const unsigned n = u->n < BETWEEN_USUAL ? u->n : BETWEEN_USUAL;
    int64_t sorted[BETWEEN_USUAL];
    if (n < BETWEEN_USUAL_LEAST) return 1;
    for (unsigned i = 0; i < n; ++i) {
        unsigned j = i;
        for (; j && sorted[j - 1] > u->ns[i]; --j) sorted[j] = sorted[j - 1];
        sorted[j] = u->ns[i];
    }
    return ns > sorted[n / 2] + refresh / 2;
}

/* Steps left out after failed attempts. The first failure costs only its own
 * step. While nothing comes of them the pauses double, up to the most. Each
 * picture shown halves the next one, so a scene where one step in four is too
 * tight loses that one and not those around it. */
typedef struct { uint32_t left, next; } BetweenPause;
static inline void between_pause_failed(BetweenPause *p, uint32_t most)
{
    p->left = p->next;
    p->next = !p->next ? 1 : p->next * 2 < most ? p->next * 2 : most;
}
static inline void between_pause_shown(BetweenPause *p) { p->next /= 2; }

/* No room for a picture in between. If the title's own would hardly be ready
 * in time either, it is behind and gets some steps for itself. Otherwise only
 * this step was too tight, and the next one is asked again. */
static inline int between_behind(uint64_t now, uint64_t submitted, uint64_t title, uint64_t end)
{
    return now > end || (submitted ? submitted : now) + title > end;
}
#endif
