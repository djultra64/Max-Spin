/* Keeps the 60 Hz host clock at a fixed distance before the refreshes of the
 * display, from the times at which images really reached it. djultra64.
 *
 * The clock runs on its own. Every stall moves it against the display, and an
 * image that comes too late can leave one more image waiting in the driver. The
 * queue then never empties by itself: the screen still shows every image, one
 * refresh later than it could. A clock that runs a little slower for a moment
 * takes that refresh back without leaving out or repeating an image.
 *
 * Only arithmetic here, in nanoseconds. No device, clock or thread. */
#ifndef MAXSPIN_PC_SCANOUT_LOCK_H
#define MAXSPIN_PC_SCANOUT_LOCK_H
#include <stdint.h>
#include <string.h>

enum { PC_SCANOUT_WINDOW = 8 };
typedef enum {
    PC_SCANOUT_OFF,                 /* no window chain yet */
    PC_SCANOUT_WAITING,             /* not enough images yet */
    PC_SCANOUT_STEERING,
    PC_SCANOUT_PAUSED,              /* moved too much in a short time */
    PC_SCANOUT_RATE,                /* the display is not at a multiple of 60 Hz */
    PC_SCANOUT_VARIABLE,            /* images do not fall on a fixed refresh */
    PC_SCANOUT_NO_EFFECT            /* moving the clock does not bring them closer */
} PcScanoutState;

typedef struct {
    int64_t refresh;                /* length of one refresh */
    int64_t base[PC_SCANOUT_WINDOW];/* waiting time each image would have with the clock unmoved */
    int64_t wanted;                 /* where the clock should be, from its start */
    int64_t spent;                  /* recent movement, forgotten slowly */
    uint64_t last_flip, resume;
    uint64_t grid, other;           /* a refresh, and one off that grid */
    unsigned agree;                 /* images in a row on the grid of the other */
    uint32_t off_grid;              /* one bit for each of the last images */
    unsigned samples, settled, failures, pauses, corrections;
    int64_t correction;             /* the last one, until its effect has been seen */
    PcScanoutState state;
} PcScanoutLock;

static inline const char *pc_scanout_state(PcScanoutState state)
{
    static const char *const names[] = {
        "off", "waiting", "steering", "paused", "rate", "variable", "no_effect"
    };
    return (unsigned)state < sizeof names / sizeof names[0] ? names[state] : "off";
}

/* The time an image should be ready before its refresh. Drivers need a little
 * over 1 ms of it, and the work of two images in a row is never the same. */
static inline int64_t pc_scanout_margin(const PcScanoutLock *lock)
{
    const int64_t half = lock->refresh / 2;
    return half < 3500000 ? half : 3500000;
}

/* A new window chain. The clock stays where it is. */
static inline void pc_scanout_begin(PcScanoutLock *lock, uint64_t refresh_ns, int64_t shift_ns)
{
    memset(lock, 0, sizeof *lock);
    lock->wanted = shift_ns;
    lock->state = PC_SCANOUT_RATE;
    for (int64_t k = 1; k <= 4; ++k) {
        const int64_t base = 1000000000 / 60 / k, off = (int64_t)refresh_ns - base;
        if (refresh_ns < 100000000 && (off < 0 ? -off : off) <= base / 200) {
            lock->refresh = (int64_t)refresh_ns;
            lock->state = PC_SCANOUT_WAITING;
        }
    }
}

static inline int64_t pc_scanout_stop(PcScanoutLock *lock, PcScanoutState state, int64_t shift_ns)
{
    lock->state = state;
    lock->samples = lock->settled = 0;
    lock->correction = 0;
    return lock->wanted = shift_ns;
}

/* From the refresh at one time to the one closest to another. */
static inline int64_t pc_scanout_off(uint64_t grid, uint64_t time, int64_t refresh)
{
    const int64_t rest = (int64_t)(time - grid) % refresh;
    return rest > refresh / 2 ? rest - refresh : rest < -(refresh / 2) ? rest + refresh : rest;
}

/* The refresh that showed an image. A driver was seen to report one image in
 * eight 1/2 or 1/3 of a refresh too early at 30 images per second, most of them
 * before the image was even finished, and fewer up to 1/3 too late. The
 * refresh meant is the one just before if the image was ready for it, and
 * otherwise the next. *wrong tells such a time from a good one. Without a fixed refresh
 * most times are off any grid. Then they are taken as they are, and the clock
 * is left alone until that is over. */
static inline uint64_t pc_scanout_grid(PcScanoutLock *lock, uint64_t flip, uint64_t ready, int *wrong)
{
    *wrong = flip < ready;
    if (!lock->refresh) return flip;
    if (!lock->grid) {
        if (!*wrong) lock->grid = flip;
        return flip;
    }
    const int64_t inside = lock->refresh / 16, off = pc_scanout_off(lock->grid, flip, lock->refresh);
    const int away = off > inside || off < -inside;
    /* A time that cannot be true says nothing about the display. */
    if (!*wrong) lock->off_grid = lock->off_grid << 1 | (uint32_t)away;
    if (!away) {
        if (flip > lock->grid) lock->grid = flip;
        lock->agree = 0;
    } else if (!*wrong) {           /* a new grid, after a change of the display mode */
        const int64_t apart = lock->agree ? pc_scanout_off(lock->other, flip, lock->refresh) : 0;
        lock->agree = apart <= inside && apart >= -inside ? lock->agree + 1 : 1;
        lock->other = flip;
        if (lock->agree == 12) {
            lock->grid = flip;
            lock->agree = 0;
            lock->off_grid = 0;
            return flip;
        }
    }
    unsigned count = 0;
    for (uint32_t bits = lock->off_grid; bits; bits &= bits - 1u) ++count;
    if (count > 20 && lock->state > PC_SCANOUT_OFF && lock->state <= PC_SCANOUT_PAUSED) {
        lock->state = PC_SCANOUT_VARIABLE;
        lock->samples = lock->settled = 0;
        lock->correction = 0;
    } else if (count <= 4 && lock->state == PC_SCANOUT_VARIABLE) lock->state = PC_SCANOUT_WAITING;
    if (!away || lock->state == PC_SCANOUT_VARIABLE) return flip;
    *wrong = 1;
    if (off > 0 && off < lock->refresh * 2 / 5 && flip - (uint64_t)off >= ready) return flip - (uint64_t)off;
    return flip + (uint64_t)(off < 0 ? -off : lock->refresh - off);
}

/* One image that reached the display. ready is when it could have been shown,
 * image_shift how far the clock had been moved when it was presented and shift
 * how far it is now. Returns where the clock should go. */
static inline int64_t pc_scanout_flip(PcScanoutLock *lock, uint64_t flip, uint64_t ready,
                                      int64_t image_shift, int64_t shift)
{
    if (lock->state == PC_SCANOUT_VARIABLE) return lock->wanted = shift;
    if (lock->state == PC_SCANOUT_OFF || lock->state > PC_SCANOUT_PAUSED) return lock->wanted;
    if (flip <= lock->last_flip) return lock->wanted;   /* reported out of order */
    const int64_t gap = lock->last_flip ? (int64_t)(flip - lock->last_flip) : 0;
    lock->last_flip = flip;
    lock->spent -= gap / 100;
    if (lock->spent < 0) lock->spent = 0;
    if (lock->state == PC_SCANOUT_PAUSED) {
        if (flip < lock->resume) return lock->wanted;
        lock->state = PC_SCANOUT_WAITING;
        lock->spent = 0;
    }

    const int64_t slack = flip > ready ? (int64_t)(flip - ready) : 0;
    if (slack > 6 * lock->refresh) return lock->wanted; /* the window was not being shown */
    lock->base[lock->samples++ % PC_SCANOUT_WINDOW] = slack + image_shift;
    const int64_t left = image_shift - lock->wanted;    /* clock units are not whole nanoseconds */
    lock->settled = left < 1000 && left > -1000 ? lock->settled + 1 : 0;
    /* Judge a correction only from images made after all of it. While the
     * clock still slows down, a queue that grows again can add to it. */
    if (lock->samples < PC_SCANOUT_WINDOW || (lock->settled && lock->settled < PC_SCANOUT_WINDOW))
        return lock->wanted;
    lock->state = PC_SCANOUT_STEERING;

    /* The image of the last eight that came closest to missing its refresh. */
    int64_t low = lock->base[0];
    for (unsigned i = 1; i < PC_SCANOUT_WINDOW; ++i)
        if (lock->base[i] < low) low = lock->base[i];
    const int64_t error = low - lock->wanted - pc_scanout_margin(lock);
    const int64_t size = error < 0 ? -error : error;
    if (lock->correction && lock->settled) {
        const int64_t before = lock->correction < 0 ? -lock->correction : lock->correction;
        const int same = (error < 0) == (lock->correction < 0);
        const int failed = size > 1000000 && same && (size > before / 2 || size > lock->refresh / 2);
        lock->correction = 0;
        lock->failures = failed ? lock->failures + 1 : 0;
        if (!failed) lock->pauses = 0;
        if (lock->failures == 3) return pc_scanout_stop(lock, PC_SCANOUT_NO_EFFECT, shift);
    }
    if (size <= 1000000 || (lock->correction < 0 && error < 0)) return lock->wanted;

    lock->spent += size;
    if (lock->spent > 5 * lock->refresh) {
        if (++lock->pauses == 3) return pc_scanout_stop(lock, PC_SCANOUT_NO_EFFECT, shift);
        lock->resume = flip + UINT64_C(5000000000);
        return pc_scanout_stop(lock, PC_SCANOUT_PAUSED, shift);
    }
    if (error > lock->refresh / 2) ++lock->corrections;
    lock->correction = error;
    lock->settled = 0;
    return lock->wanted += error;
}
#endif
