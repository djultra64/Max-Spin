/* When the pictures of a replay are shown. djultra64.
 *
 * A picture of the title is due at a tick of the display clock. All of a
 * replay's are shown one refresh after theirs, the first one too, so that the
 * picture in between can take the turn: the distance to the sound and to the
 * controls is the same for each of them. Without a picture in between the one
 * before stays for two refreshes, as ever.
 *
 * This begins with a replay or with a shot in it and never inside a shot. If it
 * stops being possible inside one, it is over until the next. It ends with the first picture that is not a replay's, whatever that is: live
 * play, a wipe, the pause menu, a scene. That one has its own time. If it comes
 * when the last one of the replay is due, or before, that one is left out. */
#ifndef NV2A_BETWEEN_HOLD_H
#define NV2A_BETWEEN_HOLD_H
#include <stdint.h>

enum { HOLD_REFRESH = 16666667, HOLD_WAKE = 200000 };   /* ns. A waiting executor hears of a tick a little later */
typedef enum { HOLD_NONE, HOLD_ON, HOLD_REFUSED } BetweenHoldState;
typedef struct {
    BetweenHoldState state;
    int known;                          /* there was a replay: `sequence` */
    uint32_t sequence;
    uint64_t tick;                      /* of the last picture, or 0 */
} BetweenHold;
typedef struct {
    int replay;                         /* a replay's */
    int cut;                            /* the first of a shot */
    int wanted;                         /* to begin with it. In a shot it goes on without */
    int possible;                       /* it is for two refreshes, and the window can keep a picture */
    int waited;                         /* a tick let it go, and it had been ready before */
    unsigned interval;                  /* refreshes since the one before, 0 if not known */
    uint32_t sequence;                  /* of the replay */
    uint64_t slot;                      /* when the tick was expected, or 0 */
    uint64_t now;                       /* it has just been let go */
} BetweenRelease;

/* The tick that a picture belongs to. One that was finished too late does not
 * wait: its tick has passed, and is known from the one before. */
static inline uint64_t between_hold_tick(const BetweenHold *h, const BetweenRelease *r)
{
    if (r->waited) {
        const uint64_t off = r->now > r->slot ? r->now - r->slot : r->slot - r->now;
        return r->slot && off < 3000000u ? r->slot : r->now - HOLD_WAKE;
    }
    const uint64_t at = h->tick && r->interval ? h->tick + r->interval * (uint64_t)HOLD_REFRESH : 0;
    return at && at <= r->now + 1000000u && r->now < at + 2 * (uint64_t)HOLD_REFRESH ? at : r->now;
}

/* When the window is to get this picture, or 0 for at once. */
static inline uint64_t between_hold(BetweenHold *h, const BetweenRelease *r)
{
    const uint64_t tick = between_hold_tick(h, r);
    h->tick = tick;
    if (!r->replay) {
        h->state = HOLD_NONE;
        return 0;
    }
    if (!h->known || r->cut || h->sequence != r->sequence)
        h->state = r->wanted && r->possible ? HOLD_ON : HOLD_REFUSED;
    else if (h->state != HOLD_ON || !r->possible) h->state = HOLD_REFUSED;
    h->known = 1;
    h->sequence = r->sequence;
    return h->state == HOLD_ON ? tick + HOLD_REFRESH : 0;
}

/* Whether a picture that is due then makes way for the next one, which gets its
 * slot at that time, or if it is not known, so many refreshes after the tick. */
static inline int between_hold_yields(const BetweenHold *h, uint64_t due, uint64_t slot, unsigned interval)
{
    if (!slot && h->tick && interval) slot = h->tick + interval * (uint64_t)HOLD_REFRESH;
    return slot && slot < due + HOLD_REFRESH / 2;
}
#endif
