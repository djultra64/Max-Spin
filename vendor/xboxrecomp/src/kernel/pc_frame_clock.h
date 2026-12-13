/* Host frame deadlines shared by Windows QPC and POSIX monotonic time.
 * No device registers or guest state. Own work: djultra64. */
#ifndef MAXSPIN_PC_FRAME_CLOCK_H
#define MAXSPIN_PC_FRAME_CLOCK_H
#include <stdint.h>

typedef struct PcFrameClock {
    uint64_t period;
    uint64_t remainder;
    uint64_t denominator;
    uint64_t phase;
} PcFrameClock;

static inline int pc_frame_clock_init(PcFrameClock *clock, uint64_t frequency, double rate)
{
    if (!clock || !frequency || frequency > UINT64_MAX / 1000000u) return 0;
    /* Preserve fractional rates used for diagnostics. Reject non-finite
     * strings before any floating-point to integer conversion. */
    if (!(rate >= 1.0 && rate <= 1000.0)) rate = 60.0;
    uint64_t denominator = (uint64_t)(rate * 1000000.0 + 0.5);
    uint64_t ticks = frequency * 1000000u;
    clock->denominator = denominator;
    clock->period = ticks / denominator;
    clock->remainder = ticks % denominator;
    clock->phase = 0;
    return clock->period > 0;
}

/* Called once per delivered tick. Carry sub-tick fractions instead of
 * shortening every period. Ordinary wake jitter leaves the absolute grid
 * unchanged. Following a stall, never dispatch missed frames back-to-back
 * or try to make up more than one eighth of a period in the next frame. */
static inline uint64_t pc_frame_clock_next(PcFrameClock *clock, uint64_t now, uint64_t due)
{
    uint64_t step = clock->period;
    clock->phase += clock->remainder;
    if (clock->phase >= clock->denominator) {
        clock->phase -= clock->denominator;
        ++step;
    }
    uint64_t late = now > due ? now - due : 0;
    uint64_t correction = clock->period / 8u;
    if (late >= clock->period) late = 0;
    if (late > correction) late = correction;
    return now + (step - late);
}
#endif
