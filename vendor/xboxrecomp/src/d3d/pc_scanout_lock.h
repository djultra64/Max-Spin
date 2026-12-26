/* Finds an image that waits in the graphics driver for no use, from the times
 * at which images really left for the display, and asks for the small delay of
 * the 60 Hz host clock that takes it back. Own work: djultra64.
 *
 * The host clock runs on its own. An image that comes late, or that the driver
 * does not show at the next refresh, leaves one image more in the driver than it
 * needs. It shows them all, but each one a refresh late, and since the game and
 * the display run at the same rate that never ends by itself. If the clock falls
 * back, the driver catches up.
 *
 * How far it falls back decides whether that lasts. An image ready 2 to 5 ms
 * before a refresh now and then misses it, with nothing late anywhere: once in
 * about 900 images on Windows with an RTX 2060, and not once in 44000 that had
 * 7 to 16 ms. So images are left a wait of PC_SCANOUT_REST, and more if one with
 * that much missed its refresh too. Images that wait for most of a refresh, only
 * because of where the clock began, are brought there as well, once: that
 * shortens their way to the display.
 *
 * This is not a lock to the display. While images wait for less than that, the
 * clock is left alone. How far it may be from its own schedule is limited here
 * and, whatever is asked, by the timer (pc_frame_clock.h), which caps total forward
 * movement for the worker. In scenes at half the rate, where each image has
 * a refresh to spare, the clock is moved back by a whole one.
 *
 * Only arithmetic here, in nanoseconds. No device, clock or thread. */
#ifndef MAXSPIN_PC_SCANOUT_LOCK_H
#define MAXSPIN_PC_SCANOUT_LOCK_H
#include <stdint.h>
#include <string.h>

enum {
    PC_SCANOUT_NOMINAL = 1000000000 / 60,
    PC_SCANOUT_TOLERANCE = PC_SCANOUT_NOMINAL / 400,  /* 0.25%, including 60000/1001 Hz */
    PC_SCANOUT_RUN = 24,            /* images in a row before a judgement */
    PC_SCANOUT_LONG_RUN = 120,      /* the same if none of them waits for a second refresh */
    PC_SCANOUT_HALF_RUN = 8,        /* images at half the rate before giving back */
    PC_SCANOUT_REST = 9000000,      /* the wait that a correction leaves */
    PC_SCANOUT_REST_MOST = 12500000,    /* the same after images with that much missed a refresh */
    PC_SCANOUT_LONG = 14600000,     /* a wait that is worth a correction */
    PC_SCANOUT_EXTRA = 1000000,     /* ready so long before a refresh that did not show it */
    PC_SCANOUT_FRESH = 250000000,   /* age of the last good time while the clock moves */
    PC_SCANOUT_VOTES = 8            /* images that must fit a new refresh, and not the old one */
};
#define PC_SCANOUT_PAUSE UINT64_C(10000000000)  /* after a correction without effect, doubled each time */
#define PC_SCANOUT_LIMIT (INT64_C(1000000000) / 60 * 6)

typedef enum {
    PC_SCANOUT_OFF,
    PC_SCANOUT_WAITING,             /* no judgement yet */
    PC_SCANOUT_WATCHING,            /* nothing to do */
    PC_SCANOUT_DRAINING,            /* the clock falls back */
    PC_SCANOUT_RETURNING,           /* one refresh is given back */
    PC_SCANOUT_LIMITED,             /* an image waits, but the clock may not go further */
    PC_SCANOUT_UNKNOWN,             /* the driver does not say what refresh this is */
    PC_SCANOUT_RATE,                /* fixed, but not close to 60 Hz */
    PC_SCANOUT_VARIABLE,            /* no fixed refresh */
    PC_SCANOUT_NO_EFFECT            /* moving the clock does not help */
} PcScanoutState;

typedef struct {
    int64_t refresh;                /* of a display with a fixed one, or 0 */
    int64_t spent;                  /* positive steps taken in this worker */
    int64_t target, origin;         /* of a movement, and where it began */
    int64_t low, before;            /* shortest wait of this run, and before a correction */
    int64_t rest;                   /* the wait that the next correction leaves, 0 for the usual one */
    int64_t wait;                   /* of the last image, 0 if not certain, */
    uint64_t beat;                  /* and when it was handed over */
    int64_t offered;                /* another refresh that the driver tells now */
    uint64_t resume, flip;          /* end of a pause, last display time */
    uint64_t queued, settled;       /* last image, and the first one that counts */
    uint64_t good;                  /* when the last certain time was taken */
    uint64_t grid, other;           /* a refresh, and one off that grid */
    uint32_t off_grid;              /* one bit for each of the last images */
    unsigned agree, run, unknown, half, failures, undone, corrections, returns, misses;
    int disabled;
    int votes, judging, placed;     /* placed: brought to that wait before */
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
    lock->wait = 0;
    pc_scanout_set(lock, lock->mode, reason);
}

/* A late batch breaks the control run. Keep the independent diagnostic
 * grid so a dubious first result after the gap cannot anchor a new one. */
static inline void pc_scanout_expire(PcScanoutLock *lock)
{
    lock->run = lock->half = lock->unknown = 0;
    lock->queued = lock->good = lock->settled = 0;
    lock->judging = 0;
    lock->wait = 0;
    pc_scanout_set(lock, lock->mode, "no recent display times");
}

static inline void pc_scanout_begin(PcScanoutLock *lock, const char *reason)
{
    const unsigned changes = lock->changes, corrections = lock->corrections, returns = lock->returns,
                   misses = lock->misses;
    memset(lock, 0, sizeof *lock);
    lock->changes = changes + 1u;
    lock->corrections = corrections;
    lock->returns = returns;
    lock->misses = misses;
    lock->mode = lock->state = PC_SCANOUT_UNKNOWN;
    lock->reason = reason;
}

/* The active display, in Hz as reported by the window system. The same
 * tolerance as below, but only slower displays have too few refreshes.
 * Zero in either field means unknown. Neither product can exceed 2^62. */
static inline int pc_scanout_slow_mode(uint32_t num, uint32_t den)
{
    return num && den && UINT64_C(1000000000) * den >
           (uint64_t)(PC_SCANOUT_NOMINAL + PC_SCANOUT_TOLERANCE) * num;
}

/* What the driver says of the refresh: its length, and the same number again if
 * it is a fixed one (VkSwapchainTimingPropertiesEXT). The clock is only moved
 * for a fixed refresh within 0.25 % of 60 Hz. A faster display has a refresh to
 * spare for each image and empties the driver by itself. */
static inline void pc_scanout_take_mode(PcScanoutLock *lock, uint64_t duration_ns, uint64_t interval_ns)
{
    PcScanoutState mode = PC_SCANOUT_WAITING;
    int64_t refresh = 0;
    if (!duration_ns || !interval_ns || duration_ns > 100000000) mode = PC_SCANOUT_UNKNOWN;
    else if (interval_ns != duration_ns) mode = PC_SCANOUT_VARIABLE;
    else {
        refresh = (int64_t)duration_ns;
        const int64_t off = refresh > PC_SCANOUT_NOMINAL ? refresh - PC_SCANOUT_NOMINAL : PC_SCANOUT_NOMINAL - refresh;
        if (off > PC_SCANOUT_TOLERANCE) mode = PC_SCANOUT_RATE;
    }
    const int64_t change = refresh > lock->refresh ? refresh - lock->refresh : lock->refresh - refresh;
    const int other = mode != lock->mode || change > PC_SCANOUT_NOMINAL / 2000;
    lock->refresh = refresh;        /* drivers keep improving their figure a little */
    const int conflict = lock->offered != 0;
    lock->offered = 0;
    if (!other && !conflict) return;
    lock->mode = mode;
    pc_scanout_reset(lock, mode == PC_SCANOUT_WAITING ? "fixed refresh close to 60 Hz" :
        mode == PC_SCANOUT_RATE ? "not close to 60 Hz" :
        mode == PC_SCANOUT_VARIABLE ? "variable refresh" : "refresh not known");
}

/* A driver was seen to tell 17.1 or 17.5 ms for half a minute at the start of a
 * program that began with a few uneven images, on a display that kept its 60 Hz.
 * So another fixed refresh is only believed once the display times agree. */
static inline void pc_scanout_mode(PcScanoutLock *lock, uint64_t duration_ns, uint64_t interval_ns)
{
    const int64_t refresh = duration_ns < 100000000 && duration_ns == interval_ns ? (int64_t)duration_ns : 0;
    const int64_t change = refresh > lock->refresh ? refresh - lock->refresh : lock->refresh - refresh;
    if (!refresh || !lock->refresh || change <= lock->refresh / 64) {
        pc_scanout_take_mode(lock, duration_ns, interval_ns);
        return;
    }
    const int64_t apart = refresh > lock->offered ? refresh - lock->offered : lock->offered - refresh;
    if (apart > refresh / 64) lock->votes = 0;
    if (!lock->offered || apart > refresh / 64)
        pc_scanout_reset(lock, "conflicting refresh reported");
    lock->offered = refresh;
}

/* The display itself changed. Whatever the driver tells next is taken. */
static inline void pc_scanout_forget(PcScanoutLock *lock, const char *reason)
{
    lock->mode = PC_SCANOUT_UNKNOWN;
    lock->votes = 0;
    lock->refresh = lock->offered = 0;
    lock->rest = 0;
    lock->flip = 0;
    lock->placed = 0;
    pc_scanout_reset(lock, reason);
}

/* From the refresh at one time to the one closest to another. */
static inline int64_t pc_scanout_off(uint64_t grid, uint64_t time, int64_t refresh)
{
    const int64_t rest = (int64_t)(time - grid) % refresh;
    return rest > refresh / 2 ? rest - refresh : rest < -(refresh / 2) ? rest + refresh : rest;
}

/* Which of the two refreshes the time between two images is a multiple of. */
static inline void pc_scanout_vote(PcScanoutLock *lock, uint64_t flip)
{
    const uint64_t last = lock->flip;
    lock->flip = flip;
    if (!lock->offered || !last || flip <= last || flip - last > 200000000) return;
    const int64_t a = pc_scanout_off(last, flip, lock->refresh), b = pc_scanout_off(last, flip, lock->offered);
    const int old = a < lock->refresh / 32 && a > -(lock->refresh / 32),
              other = b < lock->offered / 32 && b > -(lock->offered / 32);
    lock->votes += other - old;
    if (lock->votes < 0) lock->votes = 0;
    if (lock->votes >= PC_SCANOUT_VOTES)
        pc_scanout_take_mode(lock, (uint64_t)lock->offered, (uint64_t)lock->offered);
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
    if (flip >= done) pc_scanout_vote(lock, flip);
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
    /* An image came late, which can leave one too many. That is not the fault
     * of the correction before it. */
    if (gap > period * 5 / 4) lock->judging = 0;
    if (gap < period * 3 / 2) lock->half = 0;
    else {
        lock->run = 0;
        lock->half = gap < period * 5 / 2 ? lock->half + 1u : 0;
    }
}

/* The clock has moved and the wait has not. The next one would not do better
 * by itself. */
static inline void pc_scanout_in_vain(PcScanoutLock *lock, uint64_t now)
{
    lock->run = lock->undone = 0;
    if (lock->failures < 3) ++lock->failures;
    lock->disabled = lock->failures == 3;
    const uint64_t pause = lock->failures == 1 ? PC_SCANOUT_PAUSE : 2 * PC_SCANOUT_PAUSE;
    lock->resume = now > UINT64_MAX - pause ? UINT64_MAX : now + pause;
    pc_scanout_set(lock, PC_SCANOUT_NO_EFFECT, lock->disabled ? "three corrections changed nothing"
                                                             : "the correction changed nothing");
}

/* An image that waits a refresh longer than the one before it, with the same
 * time between them: the driver let a refresh pass although the image was
 * there. The next correction leaves clearly more than that was not enough.
 *
 * After a passage at half the rate a driver did so three times in two seconds.
 * How long images waited before it says nothing of how far the clock has to
 * go now, nor whether the last correction worked, unless each is undone. */
static inline void pc_scanout_compare(PcScanoutLock *lock, int certain, uint64_t queued, int64_t wait_ns, uint64_t now)
{
    const int64_t period = 1000000000 / 60, gap = (int64_t)(queued - lock->beat), more = wait_ns - lock->wait;
    if (certain && lock->wait > 0 && gap > period * 7 / 8 && gap < period * 9 / 8 && more > lock->refresh * 3 / 4) {
        lock->misses++;
        const int64_t rest = lock->wait + lock->refresh / 4;
        if (rest > PC_SCANOUT_REST && rest > lock->rest && lock->wait < PC_SCANOUT_REST_MOST)
            lock->rest = rest < PC_SCANOUT_REST_MOST ? rest : PC_SCANOUT_REST_MOST;
        lock->run = 0;
        if (lock->judging && ++lock->undone >= 2) pc_scanout_in_vain(lock, now);
        lock->judging = 0;
    }
    lock->wait = certain ? wait_ns : 0;
    lock->beat = queued;
}

/* The next result, in the order of the images. certain: the time was not
 * doubtful and the end of the image's work was measured, so that wait_ns is how
 * long it waited at least. shift: where the clock is now. */
static inline void pc_scanout_image(PcScanoutLock *lock, int certain, uint64_t queued, int64_t wait_ns,
                                    int64_t shift, uint64_t now)
{
    if (lock->offered || lock->disabled || now < lock->resume) return;
    if (now > queued && now - queued >= PC_SCANOUT_FRESH) {
        pc_scanout_expire(lock);
        return;
    }
    if (certain) lock->good = queued;
    if (lock->refresh) pc_scanout_compare(lock, certain, queued, wait_ns, now);
    if (lock->state == PC_SCANOUT_NO_EFFECT && lock->failures < 3 && now >= lock->resume)
        pc_scanout_set(lock, PC_SCANOUT_WAITING, "another try after a pause");
    if (lock->mode != PC_SCANOUT_WAITING || pc_scanout_moving(lock) || lock->state == PC_SCANOUT_NO_EFFECT
        || lock->state == PC_SCANOUT_VARIABLE) return;
    /* A driver leaves out the time of an image now and then. With pictures in
     * between, every other one is not measured: nothing is judged then. */
    if (!certain && !lock->half && ++lock->unknown * 8 <= lock->run) return;
    if (!certain || lock->half || wait_ns > 5 * lock->refresh) {
        lock->run = 0;
        return;
    }
    if (queued < lock->settled) return;
    if (!lock->run) lock->unknown = 0;
    lock->low = !lock->run || wait_ns < lock->low ? wait_ns : lock->low;
    lock->run++;
    const int64_t least = lock->low;
    if (lock->judging && lock->run == PC_SCANOUT_RUN) {
        lock->judging = 0;
        const int64_t moved = lock->target - lock->origin;
        if (least <= lock->before - moved / 2) {
            lock->failures = lock->undone = 0;
            lock->resume = 0;
            /* One image that took long can hide how long the others waited. */
            lock->placed = least <= PC_SCANOUT_LONG;
        } else {
            pc_scanout_in_vain(lock, now);
            return;
        }
    }
    const int extra = least > lock->refresh + PC_SCANOUT_EXTRA, slow = extra || (!lock->placed && least > PC_SCANOUT_LONG);
    if (lock->run < (extra || !slow ? PC_SCANOUT_RUN : PC_SCANOUT_LONG_RUN)) return;
    lock->run = 0;
    if (!slow) {
        pc_scanout_set(lock, PC_SCANOUT_WATCHING, "no image waits longer than it has to");
        return;
    }
    /* On a display a little faster than the clock the wait shrinks by itself. */
    const int fast = lock->refresh + 5000 < 1000000000 / 60;
    const int64_t left = PC_SCANOUT_LIMIT - (lock->spent > shift ? lock->spent : shift);
    const int64_t rest = fast ? PC_SCANOUT_REST_MOST : lock->rest ? lock->rest : PC_SCANOUT_REST;
    int64_t amount = least - rest;
    if (amount > left) amount = left;
    /* Part of the way does not help and would be lost. */
    if (amount <= 1000 || least - amount > PC_SCANOUT_REST_MOST) {
        pc_scanout_set(lock, extra ? PC_SCANOUT_LIMITED : PC_SCANOUT_WATCHING, "the clock is as far back as it may be");
        return;
    }
    lock->before = least;
    lock->origin = shift;
    lock->target = shift + amount;
    lock->judging = lock->placed = 1;
    lock->corrections++;
    pc_scanout_set(lock, PC_SCANOUT_DRAINING, extra ? "images wait for a second refresh" : "images wait for most of a refresh");
}

/* Before a present. Returns 1 with the target if the clock has to move. */
static inline int pc_scanout_pace(PcScanoutLock *lock, int64_t shift, uint64_t now, int64_t *target)
{
    if (lock->mode != PC_SCANOUT_WAITING || lock->offered || lock->disabled || now < lock->resume) return 0;
    const uint64_t age = lock->good && now > lock->good ? now - lock->good : 0;
    if (age >= PC_SCANOUT_FRESH) {
        if (lock->state == PC_SCANOUT_RETURNING) lock->placed = 0;  /* somewhere on the way */
        pc_scanout_expire(lock);
        return 0;
    }
    if (pc_scanout_moving(lock) && lock->target > shift + 1000 && lock->spent >= PC_SCANOUT_LIMIT - 1000) {
        pc_scanout_set(lock, PC_SCANOUT_LIMITED, "worker allowance spent");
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
