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
    uint64_t behind;            /* recovery still owed at the next dispatch */
    uint64_t release;           /* earliest legal dispatch, even on an early wake */
    uint64_t skipped, skipped_time, frequency;
    uint64_t epoch, ticks, first, last;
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
    clock->frequency = frequency;
    clock->behind = clock->release = clock->skipped = clock->skipped_time = 0;
    clock->epoch = clock->ticks = clock->first = clock->last = 0;
    return clock->period > 0;
}

/* The timer can request a wake on the original beat while recovering. If
 * that wake is early for delivery, the service loop waits out the remaining
 * guard. Never spin here: the same thread services audio and I/O. */
static inline uint64_t pc_frame_wake(const PcFrameClock *clock)
{
    const uint64_t beat = clock->release - clock->behind;
    return beat > clock->last ? beat : clock->release;
}

/* Advance the rational grid. phase is the numerator left at this beat.
 * Count only complete deadlines through now, including the carried fraction.
 * The wide arithmetic is needed only when a whole period has elapsed. */
static inline uint64_t pc_frame_clock_next(PcFrameClock *clock, uint64_t now, uint64_t due)
{
    if (now < due) now = due;
    const uint64_t beat = due - clock->behind, elapsed = now - beat;
    const uint64_t d = clock->denominator, p = clock->period;
    uint64_t place = beat;
    if (elapsed >= p) {
        const __uint128_t units = (__uint128_t)p * d + clock->remainder;
        const uint64_t missed = (uint64_t)(((__uint128_t)elapsed * d + d - 1 - clock->phase) / units);
        const __uint128_t carry = clock->phase + (__uint128_t)missed * clock->remainder;
        const uint64_t lost = missed * p + (uint64_t)(carry / d);
        clock->phase = (uint64_t)(carry % d);
        clock->skipped += missed;
        clock->skipped_time += lost;
        place += lost;
    }
    clock->phase += clock->remainder;
    const uint64_t step = p + (clock->phase >= d);
    if (clock->phase >= d) clock->phase -= d;
    const uint64_t debt = now - place;
    clock->behind = debt > p / 8 ? debt - p / 8 : 0;
    clock->last = now;
    clock->release = place + step + clock->behind;
    return clock->release;
}

/* The worker owns a single, non-renewable allowance. A return reduces net
 * displacement but never restores spent time. Only the timer changes either. */
enum { PC_FRAME_SHIFT_PERIODS = 6 };
static _Atomic int64_t pc_frame_shift, pc_frame_spent;
static _Atomic uint64_t pc_frame_generation, pc_frame_resume;
static _Atomic uint64_t pc_frame_epoch;

/* One renderer writer. A concurrent invalidation changes the generation,
 * even if no further image reaches the renderer. Never wait on this writer. */
typedef struct {
    uint64_t generation, expires;
    int64_t wanted;
} PcFrameTarget;
static _Atomic uint64_t pc_target_version, pc_target_generation, pc_target_expires;
static _Atomic int64_t pc_target_wanted;

static inline void pc_frame_request(PcFrameTarget target)
{
    ++pc_target_version;
    pc_target_generation = target.generation;
    pc_target_expires = target.expires;
    pc_target_wanted = target.wanted;
    ++pc_target_version;
}

static inline PcFrameTarget pc_frame_target(void)
{
    const uint64_t version = pc_target_version;
    PcFrameTarget target = { pc_target_generation, pc_target_expires, pc_target_wanted };
    if ((version & 1) || version != pc_target_version) target.expires = 0;
    return target;
}

/* Apply steering after recovery, with the same minimum spacing. */
static inline void pc_frame_advance(PcFrameClock *clock, uint64_t now, uint64_t due,
                                    PcFrameTarget target, int64_t *shift, int64_t *spent)
{
    const uint64_t next = pc_frame_clock_next(clock, now, due);
    if (now >= target.expires || target.generation != pc_frame_generation) return;
    const int64_t limit = (int64_t)clock->period * PC_FRAME_SHIFT_PERIODS;
    int64_t step = (target.wanted > 0 ? target.wanted : 0) - *shift;
    const int64_t later = (int64_t)(clock->period / 32), earlier = (int64_t)(clock->period / 64);
    if (step > later) step = later;
    if (step > limit - *spent) step = limit - *spent;
    if (step < -earlier) step = -earlier;
    const int64_t room = (int64_t)(next - now) - (int64_t)(clock->period - clock->period / 8);
    if (step < -room) step = -room;
    if (step > 0) *spent += step;
    *shift += step;
    clock->release += (uint64_t)step;
}

/* Single timer writer. Atomic fields also keep a racing, discarded read
 * well-defined in C11. Readers take a bounded number of attempts. */
static struct {
    _Atomic uint64_t version, epoch, ticks, first, last, skipped, skipped_time;
    _Atomic uint64_t period, phase, remainder, denominator, behind, release;
} pc_frame_report;

static inline uint64_t pc_frame_clock_tick(PcFrameClock *clock, uint64_t now, uint64_t due)
{
    int64_t shift = pc_frame_shift, spent = pc_frame_spent;
    /* A second without service is a discontinuity, as is an explicit
     * resume. Do not replay sleep time or spend an old target on resume. */
    const int resume = atomic_exchange(&pc_frame_resume, 0) != 0;
    if (!clock->ticks || resume || now - clock->last >= clock->frequency) {
        ++pc_frame_generation;
        clock->epoch = ++pc_frame_epoch;
        clock->first = due = now;
        clock->phase = clock->behind = clock->skipped = clock->skipped_time = clock->ticks = 0;
    }
    pc_frame_advance(clock, now, due, pc_frame_target(), &shift, &spent);
    ++clock->ticks;
    ++pc_frame_report.version;
    pc_frame_report.epoch = clock->epoch;
    pc_frame_report.ticks = clock->ticks;
    pc_frame_report.first = clock->first;
    pc_frame_report.last = now;
    pc_frame_report.skipped = clock->skipped;
    pc_frame_report.skipped_time = clock->skipped_time;
    pc_frame_report.period = clock->period;
    pc_frame_report.phase = clock->phase;
    pc_frame_report.remainder = clock->remainder;
    pc_frame_report.denominator = clock->denominator;
    pc_frame_report.behind = clock->behind;
    pc_frame_report.release = clock->release;
    pc_frame_shift = shift;
    pc_frame_spent = spent;
    ++pc_frame_report.version;
    return clock->release;
}
#endif
