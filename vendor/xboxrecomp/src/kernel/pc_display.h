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
/* Verified Game only. Zero is a real clock pulse, nonzero is a request.
 * A detached queue returns zero without consuming the request. */
typedef int (*PcDisplayPump)(uint32_t data);
void pc_display_attach(PcDisplayPump pump);
int pc_display_post(uint32_t data);
void pc_display_report(void);

/* Submit one presentation on the same owner as the display tick. Returning
 * zero leaves ownership and all state with the compatibility dispatcher. */
typedef int (*PcFrameService)(uint32_t object, uint32_t handler,
                              uint32_t context, uint32_t request);
void pc_display_connect_frame(PcFrameService service);

/* The renderer publishes an absolute expiration on the monotonic host
 * clock. Any thread can revoke the entire generation without a present. */
uint64_t pc_display_generation(int invalidate);
void pc_display_resume(void);
void pc_display_steer(int64_t shift_ns, uint64_t generation, uint64_t expires_ns);
void pc_display_hold(void);

/* One timer publication. ticks includes the first dispatch of this epoch.
 * Deadlines are indexed from 1 and assume no additional wake error.
 * A changed target, stall or new epoch requires a fresh snapshot. */
enum { PC_DISPLAY_LOOKAHEAD = 9 };
typedef struct {
    uint64_t epoch, ticks, skipped, last_ns, elapsed_ns;
    uint64_t skipped_ns, phase_ns;
    int64_t moved_ns, spent_ns;
    uint64_t due[PC_DISPLAY_LOOKAHEAD + 1];
} PcDisplayClock;
void pc_display_clock(PcDisplayClock *clock);
#endif
