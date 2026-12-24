/* The display clock without the delay of its delivery. djultra64.
 *
 * A tick can only be delivered late, never early. One that comes before it is
 * expected is therefore taken as it is, and a late one moves the clock slowly.
 * But now and then the clock itself moves on by some milliseconds and stays
 * there. What the last four ticks were late by at least is such a move, and is
 * taken at once: until then every slot would be expected too early. */
#ifndef TOPSPIN_EVEN_TICK_H
#define TOPSPIN_EVEN_TICK_H
#include <stdint.h>

typedef struct { uint64_t time, late[3]; } EvenTick;

/* follows: this tick comes right after the one before. */
static inline void even_tick_step(EvenTick *e, int follows, uint64_t now, uint64_t period)
{
    const uint64_t due = e->time + period;
    if (!e->time || !follows || now <= due || now - due >= period) {
        *e = (EvenTick){ .time = now };
        return;
    }
    const uint64_t late = now - due;
    uint64_t least = late;
    for (unsigned i = 0; i < 3; ++i) if (e->late[i] < least) least = e->late[i];
    const uint64_t moved = least > late / 16 ? least : late / 16;
    e->late[0] = e->late[1];
    e->late[1] = e->late[2];
    e->late[2] = late;
    for (unsigned i = 0; i < 3; ++i) e->late[i] = e->late[i] > moved ? e->late[i] - moved : 0;
    e->time = due + moved;
}
#endif
