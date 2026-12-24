/* Whether one of the game's pictures came late, and through whom. djultra64.
 *
 * The display clock lets a picture go at its slot. An attempt at a picture in
 * between ends before that, and the executor then only waits for the clock. So
 *  - an attempt that is still at work at the slot, or when the picture is let
 *    go, delays it,
 *  - so does work of it that the game's own has to wait for afterwards, or a
 *    present that takes too long from the moment the picture is let go,
 *  - a picture that is let go late while nothing was at work any more was held
 *    by the clock itself. It moves now and then, also in live play.
 * If both happen the attempt is blamed. */
#ifndef NV2A_BETWEEN_LATE_H
#define NV2A_BETWEEN_LATE_H
#include <stdint.h>

typedef enum { BETWEEN_IN_TIME, BETWEEN_OVERRAN, BETWEEN_WAITED, BETWEEN_PRESENT, BETWEEN_CLOCK } BetweenCause;
typedef struct {
    uint64_t slot;                      /* when it was expected to be let go */
    uint64_t ended;                     /* the attempt was over */
    uint64_t released;                  /* it was let go */
    uint64_t presented;                 /* its present was done */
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
#endif
