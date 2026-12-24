/* Finds an image that waits in the graphics driver for no use, from the times
 * at which images really left for the display, and asks for the small delay of
 * the 60 Hz host clock that takes it back. Own work: djultra64.
 *
 * The host clock runs on its own. After a stall the driver can hold one image
 * more than it needs. It shows them all, but each one a refresh late, and since
 * the game and the display run at the same rate that never ends by itself. If
 * the clock falls back by one refresh, the driver catches up.
 *
 * This is not a lock to the display. Without such an image the clock is left
 * alone. How far it may be from its own schedule is limited here and, whatever
 * is asked, by the timer (pc_frame_clock.h). The delay is given back during
 * scenes at half the rate, where each image has a refresh to spare.
 *
 * Only arithmetic here, in nanoseconds. No device, clock or thread. */
#ifndef MAXSPIN_PC_SCANOUT_LOCK_H
#define MAXSPIN_PC_SCANOUT_LOCK_H
#include <stdint.h>
#include <string.h>

enum {
    PC_SCANOUT_RUN = 24,            /* images in a row before a judgement */
    PC_SCANOUT_HALF_RUN = 8,        /* images at half the rate before giving back */
    PC_SCANOUT_NEAR = 4000000,      /* the shortest wait that a correction leaves */
    PC_SCANOUT_EXTRA = 1000000,     /* ready so long before a refresh that did not show it */
    PC_SCANOUT_FRESH = 250000000    /* age of the last good time while the clock moves */
};
#define PC_SCANOUT_LIMIT (INT64_C(1000000000) / 60 * 6)

typedef enum {
    PC_SCANOUT_OFF,
    PC_SCANOUT_WAITING,             /* no judgement yet */
    PC_SCANOUT_WATCHING,            /* nothing to do */
    PC_SCANOUT_DRAINING,            /* the clock falls back, up to one refresh for each image */
    PC_SCANOUT_RETURNING,           /* one refresh is given back */
    PC_SCANOUT_LIMITED,             /* an image waits, but the clock may not go further */
    PC_SCANOUT_UNKNOWN,             /* the driver does not say what refresh this is */
    PC_SCANOUT_RATE,                /* fixed, but not close to 60 Hz */
    PC_SCANOUT_VARIABLE,            /* no fixed refresh */
    PC_SCANOUT_NO_EFFECT            /* moving the clock does not help */
} PcScanoutState;

typedef struct {
    int64_t refresh;                /* of a display with a fixed one, or 0 */
    int64_t target, origin;         /* of a movement, and where it began */
    int64_t low, before;            /* shortest wait of this run, and before a correction */
    uint64_t queued, settled;       /* last image, and the first one that counts */
    uint64_t good;                  /* when the last certain time was taken */
    uint64_t grid, other;           /* a refresh, and one off that grid */
    uint32_t off_grid;              /* one bit for each of the last images */
    unsigned agree, run, half, failures, corrections, returns;
    int judging;
    PcScanoutState mode;            /* WAITING if the refresh is suitable, else why not */
    PcScanoutState state;
    const char *reason;             /* of the last change */
    unsigned changes;
} PcScanoutLock;

static inline const char *pc_scanout_state(PcScanoutState state)
{
    static const char *const names[] = {
        "off", "waiting", "watching", "draining", "returning", "limit", "unknown", "rate", "variable", "no_effect"
    };
    return (unsigned)state < sizeof names / sizeof names[0] ? names[state] : "off";
}

static inline void pc_scanout_set(PcScanoutLock *lock, PcScanoutState state, const char *reason)
{
    if (lock->state == state) return;
    lock->state = state;
    lock->reason = reason;
    lock->changes++;
}

static inline int pc_scanout_moving(const PcScanoutLock *lock)
{
    return lock->state == PC_SCANOUT_DRAINING || lock->state == PC_SCANOUT_RETURNING;
}

/* Nothing seen so far counts any more. The clock stays where it is. */
static inline void pc_scanout_reset(PcScanoutLock *lock, const char *reason)
{
    lock->run = lock->half = lock->agree = 0;
    lock->off_grid = 0;
    lock->grid = lock->queued = lock->good = lock->settled = 0;
    lock->judging = 0;
    pc_scanout_set(lock, lock->mode, reason);
}

static inline void pc_scanout_begin(PcScanoutLock *lock, const char *reason)
{
    const unsigned changes = lock->changes, corrections = lock->corrections, returns = lock->returns;
    memset(lock, 0, sizeof *lock);
    lock->changes = changes + 1u;
    lock->corrections = corrections;
    lock->returns = returns;
    lock->mode = lock->state = PC_SCANOUT_UNKNOWN;
    lock->reason = reason;
}

/* What the driver says of the refresh: its length, and the same number again if
 * it is a fixed one (VkSwapchainTimingPropertiesEXT). The clock is only moved
 * for a fixed refresh within 0.25 % of 60 Hz. A faster display has a refresh to
 * spare for each image and empties the driver by itself. */
static inline void pc_scanout_mode(PcScanoutLock *lock, uint64_t duration_ns, uint64_t interval_ns)
{
    const int64_t nominal = 1000000000 / 60;
    PcScanoutState mode = PC_SCANOUT_WAITING;
    int64_t refresh = 0;
    if (!duration_ns || !interval_ns || duration_ns > 100000000) mode = PC_SCANOUT_UNKNOWN;
    else if (interval_ns != duration_ns) mode = PC_SCANOUT_VARIABLE;
    else {
        refresh = (int64_t)duration_ns;
        const int64_t off = refresh > nominal ? refresh - nominal : nominal - refresh;
        if (off > nominal / 400) mode = PC_SCANOUT_RATE;
    }
    const int64_t change = refresh > lock->refresh ? refresh - lock->refresh : lock->refresh - refresh;
    const int other = mode != lock->mode || change > nominal / 2000;
    lock->refresh = refresh;        /* drivers keep improving their figure a little */
    if (!other) return;
    lock->mode = mode;
    lock->failures = 0;
    pc_scanout_reset(lock, mode == PC_SCANOUT_WAITING ? "fixed refresh close to 60 Hz" :
        mode == PC_SCANOUT_RATE ? "not close to 60 Hz" :
        mode == PC_SCANOUT_VARIABLE ? "variable refresh" : "refresh not known");
}

/* From the refresh at one time to the one closest to another. */
static inline int64_t pc_scanout_off(uint64_t grid, uint64_t time, int64_t refresh)
{
    const int64_t rest = (int64_t)(time - grid) % refresh;
    return rest > refresh / 2 ? rest - refresh : rest < -(refresh / 2) ? rest + refresh : rest;
}

/* Whether a reported time can be true. A driver was seen to report images at 30
 * per second up to half a refresh off, some before they were presented, and to
 * tell another length of the refresh for a moment then.
 * called is when the present call began, done when the work had finished at the
 * latest, now when the report was read. With a fixed refresh, times also have
 * to fall on it. Nothing is corrected. */
static inline int pc_scanout_certain(PcScanoutLock *lock, uint64_t flip, uint64_t called, uint64_t done, uint64_t now)
{
    if (flip < called || flip > now + 50000000) return 0;
    if (!lock->refresh) return 1;   /* nothing to compare it with */
    if (!lock->grid) {
        if (flip >= done) lock->grid = flip;
        return flip >= done;
    }
    const int64_t inside = lock->refresh / 16, off = pc_scanout_off(lock->grid, flip, lock->refresh);
    const int away = off > inside || off < -inside;
    if (!away) {
        if (flip > lock->grid) lock->grid = flip;
        lock->agree = 0;
    } else if (flip >= done) {      /* a new grid, after a change of the display mode */
        const int64_t apart = lock->agree ? pc_scanout_off(lock->other, flip, lock->refresh) : 0;
        lock->agree = apart <= inside && apart >= -inside ? lock->agree + 1u : 1u;
        lock->other = flip;
        if (lock->agree == 12) {
            lock->grid = flip;
            lock->agree = 0;
            lock->off_grid = 0;
            return 1;
        }
    }
    /* A time that cannot be true says nothing about the display. */
    if (!away || flip >= done) lock->off_grid = lock->off_grid << 1 | (uint32_t)away;
    unsigned count = 0;
    for (uint32_t bits = lock->off_grid; bits; bits &= bits - 1u) ++count;
    if (lock->mode == PC_SCANOUT_WAITING) {
        if (count > 20 && lock->state != PC_SCANOUT_VARIABLE) {
            lock->run = 0;
            lock->judging = 0;
            pc_scanout_set(lock, PC_SCANOUT_VARIABLE, "times fall on no fixed refresh");
        } else if (count <= 4 && lock->state == PC_SCANOUT_VARIABLE)
            pc_scanout_set(lock, PC_SCANOUT_WAITING, "times fall on a fixed refresh again");
    }
    return !away;
}

/* An image was handed to the driver. */
static inline void pc_scanout_queued(PcScanoutLock *lock, uint64_t queued)
{
    const uint64_t gap = lock->queued ? queued - lock->queued : 0;
    const uint64_t period = 1000000000 / 60;
    lock->queued = queued;
    if (gap < period * 3 / 2) lock->half = 0;
    else {
        lock->run = 0;
        lock->half = gap < period * 5 / 2 ? lock->half + 1u : 0;
    }
}

/* The next result, in the order of the images. certain: the time was not
 * doubtful and the end of the image's work was measured, so that wait_ns is how
 * long it waited at least. shift: where the clock is now. */
static inline void pc_scanout_image(PcScanoutLock *lock, int certain, uint64_t queued, int64_t wait_ns,
                                    int64_t shift, uint64_t now)
{
    if (certain) lock->good = now;
    if (lock->mode != PC_SCANOUT_WAITING || pc_scanout_moving(lock) || lock->state == PC_SCANOUT_NO_EFFECT
        || lock->state == PC_SCANOUT_VARIABLE) return;
    if (!certain || lock->half || wait_ns > 4 * lock->refresh) {
        lock->run = 0;
        return;
    }
    if (queued < lock->settled) return;
    lock->low = !lock->run || wait_ns < lock->low ? wait_ns : lock->low;
    if (++lock->run < PC_SCANOUT_RUN) return;
    lock->run = 0;

    const int64_t least = lock->low;
    const int extra = least > lock->refresh + PC_SCANOUT_EXTRA;
    if (lock->judging) {
        lock->judging = 0;
        const int64_t moved = lock->target - lock->origin;
        lock->failures = extra && least > lock->before - moved / 2 ? lock->failures + 1u : 0;
        if (lock->failures >= 3) {
            pc_scanout_set(lock, PC_SCANOUT_NO_EFFECT, "three corrections changed nothing");
            return;
        }
    }
    if (!extra) {
        pc_scanout_set(lock, PC_SCANOUT_WATCHING, "no image waits for a second refresh");
        return;
    }
    /* As many refreshes as there are images too many. The phase stays as it was,
     * unless images would then be ready too close to a refresh. */
    int64_t amount = (least - PC_SCANOUT_EXTRA) / lock->refresh * lock->refresh;
    if (amount > least - PC_SCANOUT_NEAR) amount = least - PC_SCANOUT_NEAR;
    if (amount > PC_SCANOUT_LIMIT - shift) amount = PC_SCANOUT_LIMIT - shift;
    if (amount < 1000000) {
        pc_scanout_set(lock, PC_SCANOUT_LIMITED, "the clock is as far back as it may be");
        return;
    }
    lock->before = least;
    lock->origin = shift;
    lock->target = shift + amount;
    lock->judging = 1;
    lock->corrections++;
    pc_scanout_set(lock, PC_SCANOUT_DRAINING, "images wait for a second refresh");
}

/* Before a present. Returns 1 with the target if the clock has to move. */
static inline int pc_scanout_pace(PcScanoutLock *lock, int64_t shift, uint64_t now, int64_t *target)
{
    if (lock->mode != PC_SCANOUT_WAITING) return 0;
    const uint64_t age = lock->good && now > lock->good ? now - lock->good : 0;
    if (pc_scanout_moving(lock) ? age > PC_SCANOUT_FRESH : age > 4u * (uint64_t)PC_SCANOUT_FRESH) {
        pc_scanout_reset(lock, "no display times lately");
        return 0;
    }
    if (lock->state == PC_SCANOUT_RETURNING && !lock->half && lock->target < lock->origin) {
        /* Full rate again. Halfway, images would wait longer than before. */
        lock->target = lock->origin;
        lock->reason = "back at full rate";
    }
    if (pc_scanout_moving(lock)) {
        const int64_t left = lock->target - shift;
        if (left > 1000 || left < -1000) {
            *target = lock->target;
            return 1;
        }
        lock->returns += lock->state == PC_SCANOUT_RETURNING && lock->target < lock->origin;
        lock->run = lock->half = 0;
        lock->settled = now;        /* judge only images made with the clock here */
        pc_scanout_set(lock, PC_SCANOUT_WATCHING, "the clock has arrived");
        return 0;
    }
    if ((lock->state == PC_SCANOUT_WATCHING || lock->state == PC_SCANOUT_LIMITED || lock->state == PC_SCANOUT_WAITING)
        && lock->half >= PC_SCANOUT_HALF_RUN && lock->good && shift >= lock->refresh) {
        lock->origin = shift;
        lock->target = shift - lock->refresh;
        lock->judging = 0;
        *target = lock->target;
        pc_scanout_set(lock, PC_SCANOUT_RETURNING, "scene at half the rate");
        return 1;
    }
    return 0;
}
#endif
