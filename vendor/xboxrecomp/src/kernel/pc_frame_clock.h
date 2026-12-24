/* Host frame deadlines shared by Windows QPC and POSIX monotonic time.
 * No device registers or guest state. Own work: djultra64. */
#ifndef MAXSPIN_PC_FRAME_CLOCK_H
#define MAXSPIN_PC_FRAME_CLOCK_H
#include <stdatomic.h>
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

/* The grid may be moved to take back an image that waits in the graphics
 * driver. It is a displacement of a clock that otherwise keeps its own time:
 * never before that clock, and never more than PC_FRAME_SHIFT_PERIODS behind
 * it, whatever is asked for. Only the timer thread moves it, one small step
 * for each tick: 1/32 of a period later at most, or 1/64 earlier, so that no
 * tick is lost or doubled. A target is only good for PC_FRAME_SHIFT_LEASE
 * ticks. If nobody renews it, the clock stays where it is by then. */
enum { PC_FRAME_SHIFT_PERIODS = 6, PC_FRAME_SHIFT_LEASE = 30 };
static _Atomic int64_t pc_frame_shift_wanted, pc_frame_shift;
static _Atomic uint32_t pc_frame_shift_lease;
/* Published for each tick: the first one, their number, the next deadline. */
static _Atomic uint64_t pc_frame_first, pc_frame_ticks, pc_frame_deadline;
static _Atomic uint64_t pc_frame_period, pc_frame_ideal;

static inline int64_t pc_frame_shift_step(uint64_t period, int64_t shift, int64_t wanted)
{
    const int64_t limit = (int64_t)period * PC_FRAME_SHIFT_PERIODS;
    const int64_t later = (int64_t)(period / 32u), earlier = (int64_t)(period / 64u);
    if (wanted > limit) wanted = limit;
    if (wanted < 0) wanted = 0;
    const int64_t step = wanted - shift;
    return step > later ? later : step < -earlier ? -earlier : step;
}

static inline int64_t pc_frame_clock_steer(const PcFrameClock *clock)
{
    uint32_t lease = atomic_load_explicit(&pc_frame_shift_lease, memory_order_acquire);
    /* A target withdrawn at this moment must stay withdrawn. */
    if (!lease || !atomic_compare_exchange_strong(&pc_frame_shift_lease, &lease, lease - 1u)) return 0;
    const int64_t shift = atomic_load_explicit(&pc_frame_shift, memory_order_relaxed);
    const int64_t step = pc_frame_shift_step(clock->period, shift,
        atomic_load_explicit(&pc_frame_shift_wanted, memory_order_relaxed));
    if (step) atomic_store_explicit(&pc_frame_shift, shift + step, memory_order_relaxed);
    return step;
}

/* A delivered tick. Returns the deadline of the next one. */
static inline uint64_t pc_frame_clock_tick(PcFrameClock *clock, uint64_t now, uint64_t due)
{
    const uint64_t next = pc_frame_clock_next(clock, now, due) + (uint64_t)pc_frame_clock_steer(clock);
    const uint64_t ticks = atomic_load_explicit(&pc_frame_ticks, memory_order_relaxed) + 1u;
    if (ticks == 1u) {
        atomic_store_explicit(&pc_frame_first, due, memory_order_relaxed);
        atomic_store_explicit(&pc_frame_period, clock->period, memory_order_relaxed);
    }
    atomic_store_explicit(&pc_frame_ideal, ticks * clock->period +
        (uint64_t)((double)ticks * ((double)clock->remainder / (double)clock->denominator)), memory_order_relaxed);
    atomic_store_explicit(&pc_frame_ticks, ticks, memory_order_relaxed);
    atomic_store_explicit(&pc_frame_deadline, next, memory_order_release);
    return next;
}

/* How far the grid will have been moved after so many more ticks. */
static inline int64_t pc_frame_shift_after(unsigned ticks)
{
    int64_t shift = atomic_load_explicit(&pc_frame_shift, memory_order_relaxed);
    const uint64_t period = atomic_load_explicit(&pc_frame_period, memory_order_relaxed);
    const uint32_t lease = atomic_load_explicit(&pc_frame_shift_lease, memory_order_acquire);
    const int64_t wanted = atomic_load_explicit(&pc_frame_shift_wanted, memory_order_relaxed);
    if (period)
        for (unsigned i = 0; i < ticks && i < lease; ++i) shift += pc_frame_shift_step(period, shift, wanted);
    return shift;
}
#endif
