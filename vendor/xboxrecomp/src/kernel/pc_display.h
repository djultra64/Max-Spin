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

/* Move the 60 Hz clock against its own start, in nanoseconds. Any thread may
 * ask. The timer owner gets there in small steps, one at each tick.
 * pc_display_shift tells how far it is. On the timer owner, during a tick, that
 * already includes the step which delays the next one. */
void pc_display_steer(int64_t shift_ns);
int64_t pc_display_shift(void);
#endif
