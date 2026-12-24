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
    uint64_t behind;            /* the next deadline is so far past the beat, */
    uint64_t late;              /* and the last tick was so late */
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
    clock->behind = clock->late = 0;
    return clock->period > 0;
}

/* Called once per delivered tick. Carry sub-tick fractions instead of
 * shortening every period.
 *
 * The beat never moves. The display has one of its own, and an image reaches
 * it as long before a refresh as the one before only if this clock keeps its
 * place. A late tick is made up for by the next ones, by an eighth of a period
 * each. One that is later than three eighths has missed its place: those beats
 * are left out as a whole, never dispatched back-to-back, and the next tick
 * waits for its own. A timer that is late by the same amount each time keeps
 * the rate, up to a quarter of a period. */
static inline uint64_t pc_frame_clock_next(PcFrameClock *clock, uint64_t now, uint64_t due)
{
    const uint64_t period = clock->period, room = period / 8u * 3u;
    if (now < due) now = due;
    const uint64_t beat = due - clock->behind, late = now - due;
    uint64_t usual = late < clock->late ? late : clock->late;
    if (usual > period / 4u) usual = period / 4u;
    clock->late = late;
    const uint64_t off = now - beat;
    const uint64_t missed = off > room + usual ? (off - room - usual + period - 1u) / period : 0;
    /* Now off by less than a period, in either direction. */
    const uint64_t place = beat + missed * period, made_up = period / 8u + usual;
    clock->behind = now > place + made_up ? now - place - made_up : 0;
    clock->phase += (missed + 1u) * clock->remainder;
    const uint64_t next = place + period + clock->phase / clock->denominator;
    clock->phase %= clock->denominator;
    return next + clock->behind;
}

/* The beat may be moved to take back an image that waits in the graphics
 * driver. It is a displacement of a clock that otherwise keeps its own time:
 * never before that clock, and never more than PC_FRAME_SHIFT_PERIODS behind
 * it, whatever is asked for. Only the timer thread moves it, one small step
 * for each tick: 1/32 of a period later at most, or 1/64 earlier, so that no
 * tick is lost or doubled. A target is only good for PC_FRAME_SHIFT_LEASE
 * ticks. If nobody renews it, the clock stays where it is by then.
 *
 * A displacement that stays does no harm: the game counts ticks, and it is as
 * if it had stood still for that long once. What must not happen is that many
 * of them slow it down. So while the clock is not being moved, its own time
 * takes the displacement over, one period in PC_FRAME_SHIFT_SETTLE ticks: 20 s
 * at 60 Hz. The clock itself does not change then. Over any time T all
 * movements together stay under 6 periods + T / 1200, less than a tenth of a
 * percent. */
enum { PC_FRAME_SHIFT_PERIODS = 6, PC_FRAME_SHIFT_LEASE = 30, PC_FRAME_SHIFT_SETTLE = 1200 };
static _Atomic int64_t pc_frame_shift_wanted, pc_frame_shift, pc_frame_settled;
static _Atomic uint32_t pc_frame_shift_lease;
/* Published for each tick: the first one, their number, the next deadline. */
static _Atomic uint64_t pc_frame_first, pc_frame_ticks, pc_frame_deadline;
static _Atomic uint64_t pc_frame_period, pc_frame_ideal, pc_frame_behind;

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
    const int64_t shift = atomic_load_explicit(&pc_frame_shift, memory_order_relaxed);
    if (!lease) {
        const int64_t most = (int64_t)(clock->period / PC_FRAME_SHIFT_SETTLE), part = shift < most ? shift : most;
        if (part) {
            atomic_store_explicit(&pc_frame_shift, shift - part, memory_order_relaxed);
            atomic_store_explicit(&pc_frame_settled, atomic_load_explicit(&pc_frame_settled, memory_order_relaxed)
                                                     + part, memory_order_relaxed);
        }
        return 0;
    }
    /* A target withdrawn at this moment must stay withdrawn. */
    if (!atomic_compare_exchange_strong(&pc_frame_shift_lease, &lease, lease - 1u)) return 0;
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
    atomic_store_explicit(&pc_frame_behind, clock->behind, memory_order_relaxed);
    atomic_store_explicit(&pc_frame_deadline, next, memory_order_release);
    return next;
}

/* What will be made up for of a late tick, by so many more ticks. */
static inline uint64_t pc_frame_made_up(unsigned ticks)
{
    const uint64_t behind = atomic_load_explicit(&pc_frame_behind, memory_order_relaxed);
    const uint64_t most = atomic_load_explicit(&pc_frame_period, memory_order_relaxed) / 8u * ticks;
    return behind < most ? behind : most;
}

/* How far the beat will have been moved after so many more ticks. */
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
