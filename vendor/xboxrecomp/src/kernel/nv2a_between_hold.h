/* When the pictures of a replay are shown. djultra64.
 *
 * A picture of the title is due at a tick of the display clock. All of a
 * replay's are shown one refresh after theirs, the first one too, so that the
 * picture in between can take the turn: the distance to the sound and to the
 * controls is the same for each of them. Without a picture in between the one
 * before stays for two refreshes, as ever.
 *
 * This begins with a replay or with a shot in it and never inside a shot. If it
 * stops being possible inside one, it is over until the next. It ends with the
 * first picture that is not a replay's, whatever that is: live play, a wipe,
 * the pause menu, a scene. That one has its own time. If it comes when the last
 * one of the replay is due, or before, that one is left out.
 *
 * The clock itself says when its next tick is due. It returns to its beat after
 * a late one, so that is not always a whole refresh away, and is never worked
 * out here. If the clock does not say it no picture is kept. */
#ifndef NV2A_BETWEEN_HOLD_H
#define NV2A_BETWEEN_HOLD_H
#include <stdint.h>

enum { HOLD_REFRESH = 16666667 };       /* ns, only to tell two ticks apart */
typedef enum { HOLD_NONE, HOLD_ON, HOLD_REFUSED } BetweenHoldState;
typedef struct {
    BetweenHoldState state;
    int known;                          /* there was a replay: `sequence` */
    uint32_t sequence;
} BetweenHold;
typedef struct {
    int replay;                         /* a replay's */
    int cut;                            /* the first of a shot */
    int wanted;                         /* to begin with it. In a shot it goes on without */
    int possible;                       /* it is for two refreshes, and the window can keep a picture */
    uint32_t sequence;                  /* of the replay */
    uint64_t next;                      /* the tick after the one that let it go, or 0 if the clock does not say */
} BetweenRelease;

/* When the window is to get this picture, or 0 for at once. */
static inline uint64_t between_hold(BetweenHold *h, const BetweenRelease *r)
{
    const int possible = r->possible && r->next;
    if (!r->replay) {
        h->state = HOLD_NONE;
        return 0;
    }
    if (!h->known || r->cut || h->sequence != r->sequence)
        h->state = r->wanted && possible ? HOLD_ON : HOLD_REFUSED;
    else if (h->state != HOLD_ON || !possible) h->state = HOLD_REFUSED;
    h->known = 1;
    h->sequence = r->sequence;
    return h->state == HOLD_ON ? r->next : 0;
}

/* Whether a picture that is due then makes way for the next one, which gets its
 * slot at that time. If the slot is not known, one that is shown a refresh
 * after its predecessor has the same turn. */
static inline int between_hold_yields(uint64_t due, uint64_t slot, unsigned interval)
{
    return slot ? slot < due + HOLD_REFRESH / 2 : interval == 1;
}
#endif
