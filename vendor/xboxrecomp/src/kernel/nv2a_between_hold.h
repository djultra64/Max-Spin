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
 * The clock itself says when its next tick is due. If it does not no picture is
 * kept. But the pictures are not handed over at the ticks: those come up to 2 ms
 * late, and the one after a late one returns to the beat. On a display whose
 * refresh follows the tick by less than that, a picture would now and then miss
 * its refresh and the next one not. So each is handed over exactly two
 * refreshes after the one before it, and the picture in between halfway. Only
 * slowly is that brought back to the beat of the clock.
 *
 * Where the display tells its times the hand-over is also moved away from its
 * refresh: never later than the beat, and only as much earlier as is needed. */
#ifndef NV2A_BETWEEN_HOLD_H
#define NV2A_BETWEEN_HOLD_H
#include <stdint.h>

enum { HOLD_REFRESH = 16666667,         /* ns */
       HOLD_STEP = 100000,              /* most that the distance of two pictures is changed to follow the clock */
       HOLD_APART = 6000000,            /* off by more: the clock left out a beat */
       HOLD_BEFORE = 4000000,           /* the least from the hand-over to the refresh, */
       HOLD_BEFORE_STEP = 2000000,      /* more by this after an uneven picture, */
       HOLD_BEFORE_MOST = 8000000,      /* up to this */
       HOLD_AFTER = 1000000,            /* and the least from the refresh before it */
       HOLD_SLACK = 500000 };           /* it stays where it is while it is only this much too close */
typedef enum { HOLD_NONE, HOLD_ON, HOLD_REFUSED } BetweenHoldState;
typedef struct {
    BetweenHoldState state;
    int known;                          /* there was a replay: `sequence` */
    uint32_t sequence;
    uint64_t beat, due;                 /* smoothed beat and actual hand-over time */
    int even;                           /* it came two refreshes after the one before */
    uint64_t lead;                      /* before the beat */
    uint64_t before;                    /* what is to be left until the refresh, 0 for HOLD_BEFORE */
    uint64_t left;                      /* what was left, or 0 if the display does not tell */
    unsigned moved;                     /* how often an uneven picture moved it */
} BetweenHold;
typedef struct {
    int replay;                         /* a replay's */
    int cut;                            /* the first of a shot */
    int wanted;                         /* to begin with it. In a shot it goes on without */
    int possible;                       /* it is for two refreshes, and the window can keep a picture */
    uint32_t sequence;                  /* of the replay */
    uint64_t next;                      /* the tick after the one that let it go, or 0 if the clock does not say */
    uint64_t flip, refresh;             /* any refresh of the display and how long one is, 0 if not known */
} BetweenRelease;

/* How long before the beat the pictures are handed over. phase: from the beat to
 * the next refresh. before: what is to be left until a refresh. The lead stays
 * while it does, and else it is the smallest that will do. */
static inline uint64_t between_lead(uint64_t lead, uint64_t phase, uint64_t refresh, uint64_t before)
{
    const uint64_t left = (phase + lead) % refresh;
    if (left + HOLD_SLACK >= before && left + HOLD_AFTER <= refresh + HOLD_SLACK) return lead;
    phase %= refresh;
    if (phase >= before) return phase + HOLD_AFTER <= refresh ? 0 : refresh + before - phase;
    return before - phase;
}

static inline void between_hold_reset_timing(BetweenHold *h)
{
    h->beat = h->due = 0;
    h->even = 0;
    h->lead = h->before = h->left = h->moved = 0;
}

/* When the window is to get this picture, or 0 for at once. */
static inline uint64_t between_hold(BetweenHold *h, const BetweenRelease *r)
{
    const int possible = r->possible && r->next;
    const int going = h->state == HOLD_ON && r->replay && h->sequence == r->sequence;
    const uint64_t even = going && h->due ? h->beat + 2u * HOLD_REFRESH : 0;
    if (!going) between_hold_reset_timing(h);
    h->due = h->left = 0;
    h->even = 0;
    if (!r->replay) {
        h->state = HOLD_NONE;
        return 0;
    }
    if (!h->known || r->cut || h->sequence != r->sequence)
        h->state = r->wanted && possible ? HOLD_ON : HOLD_REFUSED;
    else if (h->state != HOLD_ON || !possible) h->state = HOLD_REFUSED;
    h->known = 1;
    h->sequence = r->sequence;
    if (h->state != HOLD_ON) return 0;
    const uint64_t off = r->next > even ? r->next - even : even - r->next;
    h->even = even && off <= HOLD_APART;
    h->beat = !h->even || off <= HOLD_STEP ? r->next : r->next > even ? even + HOLD_STEP : even - HOLD_STEP;
    /* Recovery can bring the next tick forward faster than the smoother.
     * Never spend time already promised to the next original. */
    if (h->beat > r->next) h->beat = r->next;
    if (r->refresh) {
        const uint64_t away = h->beat > r->flip ? (h->beat - r->flip) % r->refresh : r->refresh - (r->flip - h->beat) % r->refresh;
        const uint64_t phase = r->refresh - away;       /* from the beat to the next one */
        h->lead = between_lead(going ? h->lead : 0, phase, r->refresh, h->before ? h->before : HOLD_BEFORE);
        h->left = (phase + h->lead) % r->refresh;
    } else h->lead = 0;
    return h->due = h->beat - h->lead;
}

/* The display showed a picture a refresh late that the window had in time. If it
 * was handed over close to a refresh the next ones are moved, and nothing else
 * follows from it. 0 if that was not the reason, or they are as early as they
 * can be. */
static inline int between_hold_move(BetweenHold *h, uint64_t left)
{
    const uint64_t before = h->before ? h->before : HOLD_BEFORE;
    if (h->state != HOLD_ON || !left || left >= HOLD_BEFORE_MOST || before >= HOLD_BEFORE_MOST) return 0;
    h->before = before + HOLD_BEFORE_STEP;
    ++h->moved;
    return 1;
}

/* When the picture in between has the turn of the title's next one, or 0. */
static inline uint64_t between_turn_of(const BetweenHold *h)
{
    return h->state == HOLD_ON && h->due ? h->due + HOLD_REFRESH : 0;
}

/* Whether a picture that is due then makes way for the next one, which gets its
 * slot at that time. If the slot is not known, one that is shown a refresh
 * after its predecessor has the same turn. */
static inline int between_hold_yields(uint64_t due, uint64_t slot, unsigned interval)
{
    return interval == 1 || (slot ? slot < due + HOLD_REFRESH / 2 : !interval);
}
#endif
