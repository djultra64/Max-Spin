/* Host notification for a title with a verified display consumer. djultra64. */
#ifndef RECOMP_PC_DISPLAY_H
#define RECOMP_PC_DISPLAY_H

#include <stdint.h>

/* Only called on the timer owner, for a single display event at a time.
 * Return zero before any state change to request regular interrupt delivery.
 * An accepting service acknowledges exactly once before returning one. */
typedef int (*PcDisplayService)(uint32_t object, uint32_t handler, uint32_t context);
void pc_display_connect(PcDisplayService service);
void pc_display_acknowledge(uint32_t event_address);

/* Submit one presentation on the same owner as the display tick. Returning
 * zero leaves ownership and all state with the compatibility dispatcher. */
typedef int (*PcFrameService)(uint32_t object, uint32_t handler,
                              uint32_t context, uint32_t request);
void pc_display_connect_frame(PcFrameService service);

/* Move the 60 Hz clock behind its own schedule, in nanoseconds, from 0 to six
 * periods. Any thread may ask. The timer owner gets there in small steps, one
 * at each tick, and stops after half a second if the request is not repeated.
 * pc_display_hold leaves the clock where it is. pc_display_shift tells how far
 * it is: during a tick that already includes the step which delays the next
 * one. While nobody asks, the schedule itself takes that over, a period in 20 s:
 * the number falls and the clock stays. pc_display_shift_after(n) is the same
 * after n more ticks of a movement, and pc_display_moved all movements so far. */
void pc_display_steer(int64_t shift_ns);
void pc_display_hold(void);
int64_t pc_display_shift(void);
int64_t pc_display_moved(void);
int64_t pc_display_shift_after(unsigned ticks);

/* When the coming ticks are due, on the clock of the host in nanoseconds: 1 for
 * the next one, 2 for the one after, with every step the clock is about to make.
 * This is the deadline itself, not a period added to the last tick. A thread
 * that wants to finish something before a tick asks again right before it
 * commits. 0 before the first tick. A tick can be delivered later, not earlier. */
uint64_t pc_display_next_tick(unsigned ticks);

/* The delivered ticks against the clock of the host. elapsed = ticks at 60 Hz +
 * dropped (time lost in stalls of the host) + settled (movements that the
 * schedule took over) + moved. */
typedef struct { uint64_t ticks; int64_t elapsed_ns, dropped_ns, settled_ns, moved_ns; } PcDisplayClock;
void pc_display_clock(PcDisplayClock *clock);
#endif
