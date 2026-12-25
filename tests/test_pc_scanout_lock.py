"""The 60 Hz clock against a simulated display queue. Own work: djultra64."""
import os
from pathlib import Path
import shutil
import subprocess
import pytest


SDK = Path(__file__).resolve().parents[1] / 'vendor/xboxrecomp/src'
SOURCE = r'''
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "d3d/pc_scanout_lock.h"
#include "kernel/pc_frame_clock.h"

static uint32_t seed = 1;
static double chance(double n) { return n * ((seed = seed * 1103515245u + 12345u) >> 16 & 32767) / 32768; }

/* argv: display Hz, seconds, seconds between stalls of the host (0 none), images
 * the driver keeps too many after each of them, a word for special cases and
 * where in a refresh the clock begins, in ms. Every time is also compared with a
 * clock that nothing moves. */
int main(int argc, char **argv) {
    if (argc != 7) return 2;
    const double hz = atof(argv[1]), refresh = 1e9 / hz;
    const long ticks = atol(argv[2]) * 60, stall = atol(argv[3]) * 60;
    const int depth = atoi(argv[4]);
    const char *const word = argv[5];
#define IS(name) (!strcmp(word, name))
    enum { LATE = 3 };
    struct { double flip, real; uint64_t called, done; int certain; } image[LATE + 1] = {{0}};
    PcScanoutLock lock = {0};
    PcFrameClock clock, plain;
    const uint64_t begin = (uint64_t)(ceil(1e9 / refresh) * refresh + atof(argv[6]) * 1e6), told = (uint64_t)refresh;
    pc_scanout_begin(&lock, "start");
    if (!IS("silent")) pc_scanout_mode(&lock, told, IS("variable") ? told * 2 : told);
    if (!pc_frame_clock_init(&clock, 1000000000, 60) || !pc_frame_clock_init(&plain, 1000000000, 60)) return 2;
    uint64_t due = begin, plain_due = begin, stalls = 0;
    double last = 0, loss = 0, worst = 0, error_low = 0, error_high = 0, over = 0, delay = 0;
    long repeated = 0, replaced = 0, slow = 0, quiet = 0, wrong = 0, missed = 0;
    int64_t highest = 0;
    unsigned extra = 0, settle = 0;
    double slack = 0;
    for (long i = 0; i < ticks; ++i) {
        uint64_t now = due + (uint64_t)chance(200000);
        const int due_stop = stall && i % stall == stall - 1, stopped = due_stop && !IS("ticks");
        if (due_stop) {
            now += (uint64_t)(IS("ticks") ? 3e6 + chance(40e6) : 5e6 + chance(400e6));
            stalls += now - due + clock.period * 5 / 8;
        }
        /* What the clock drops by its own rules, whatever else happens. */
        plain_due = pc_frame_clock_next(&plain, plain_due + (now - due), plain_due);
        loss = (double)plain_due - (double)begin - (double)(i + 1) * 1e9 / 60;

        int64_t target;
        const int64_t shift = pc_frame_shift;
        const int moves = pc_scanout_pace(&lock, shift, now, &target);
        if (moves) pc_frame_shift_wanted = target;
        pc_frame_shift_lease = moves ? PC_FRAME_SHIFT_LEASE : 0;
        due = pc_frame_clock_tick(&clock, now, due);

        /* Two ticks for each image in a scene at half the rate. */
        const int half = IS("half") && i % 7200 >= 3600;
        const double error = (double)due - (double)begin - (double)(i + 1) * 1e9 / 60 - loss;
        if (error < error_low) error_low = error;
        if (error > error_high) error_high = error;
        /* Six periods, and what its own schedule can have taken over by now. */
        const double most = (double)clock.period * (6 + (double)(i + 1) / PC_FRAME_SHIFT_SETTLE);
        if (error - most > over) over = error - most;
        const double apart = fabs((double)due - (double)plain_due - (double)(pc_frame_shift + pc_frame_settled));
        if (apart > worst) worst = apart;
        if (pc_frame_shift > highest) highest = pc_frame_shift;
        if (half && i % 2) continue;

        const uint64_t called = now + 1000000 + (uint64_t)chance(500000)
            + (IS("work") && i % 1200 == 1199 ? (uint64_t)(4e6 + chance(12e6)) : 0), done = called + 1500000;
        double flip = (double)done + 900000;
        int answered = 1;
        if (IS("loose")) flip += chance(9e6);
        else {
            flip = (floor(flip / refresh) + 1) * refresh;
            if (stopped) extra = (unsigned)depth;
            if (IS("always")) flip += refresh;          /* it has room, and takes the time */
            /* An image less than 5 ms before a refresh does not always get it. */
            if (IS("latch") && flip >= last + refresh / 2 && flip - (double)done < 5e6 && chance(300) < 1) {
                flip += refresh;
                ++missed;
            }
            while (flip < last + refresh / 2) flip += refresh;
            if (extra && flip < last + 1.5 * refresh) {
                flip += refresh * extra;
                extra = 0;
            }
            if (flip > (double)done + 3.2 * refresh) {     /* no room: it is replaced */
                ++replaced;
                answered = 0;
            }
        }
        if (answered) {
            if (last && !half && !stopped && i > 60 && flip > last + 1.5 * refresh) ++repeated;
            last = flip;
            slack = flip - (double)done;
        }
        settle = stopped ? 0 : settle + 1;
        if (settle > 240 && answered && !half) {
            ++quiet;
            slow += slack > refresh + 1e6;
            delay += flip - (double)called;
        }
        double reported = flip;
        if (IS("half") && half && i % 8 < 4) reported -= refresh / (i % 8 ? 2 : 3);
        else if (IS("half") && half && i % 16 == 14) reported += refresh / 5;
        /* Results come some images later, and in one case no more at all. */
        for (int k = 0; k < LATE; ++k) image[k] = image[k + 1];
        image[LATE].flip = reported;
        image[LATE].real = flip;
        image[LATE].called = called;
        image[LATE].done = done;
        image[LATE].certain = answered;
        pc_scanout_queued(&lock, called + 100000);
        if (i < 60 || (IS("deaf") && i > 1200)) continue;
        const uint64_t f = (uint64_t)image[0].flip;
        const int certain = image[0].certain
            && pc_scanout_certain(&lock, f, image[0].called, image[0].done, now + (uint64_t)(4 * refresh));
        wrong += certain && fabs(image[0].flip - image[0].real) > 1.1e6;
        pc_scanout_image(&lock, certain, image[0].called + 100000,
                         certain && f > image[0].done ? (int64_t)(f - image[0].done) : 0, pc_frame_shift, now);
        if (IS("moved") && i % 1800 == 1799) pc_scanout_reset(&lock, "test");
    }
    printf("{'state': '%s', 'shift': %.6f, 'highest': %.6f, 'low': %.6f, 'high': %.6f, 'apart': %.6f, 'loss': %.6f,"
           " 'stalls': %.6f, 'slow': %ld, 'quiet': %ld, 'repeated': %ld, 'replaced': %ld, 'corrections': %u,"
           " 'returns': %u, 'wrong': %ld, 'slack': %.3f, 'changes': %u, 'over': %.6f, 'settled': %.6f, 'missed': %ld,"
           " 'misses': %u, 'rest': %.3f, 'delay': %.3f}\n", pc_scanout_state(lock.state),
           (double)pc_frame_shift / 1e6, (double)highest / 1e6, error_low / 1e6, error_high / 1e6, worst / 1e6,
           loss / 1e6, (double)stalls / 1e6, slow, quiet, repeated, replaced, lock.corrections, lock.returns,
           wrong, slack / 1e6, lock.changes, over / 1e6, (double)pc_frame_settled / 1e6, missed, lock.misses,
           (double)lock.rest / 1e6, quiet ? delay / quiet / 1e6 : 0);
    return 0;
}
'''
LIMIT = 1000 / 60 * 6       # ms, how far the clock may be behind its own schedule
SETTLE = 1000 / 60 / 20     # ms, what that schedule takes over of it in a second
FLIGHT = r'''
#include <stdio.h>
#include "d3d/pc_scanout_lock.h"

/* So many images with this wait, the last of them judged. */
static void images(PcScanoutLock *lock, uint64_t *now, int count, uint64_t gap, int64_t wait) {
    for (int i = 0; i < count; ++i) {
        *now += gap;
        pc_scanout_queued(lock, *now);
        (void)pc_scanout_certain(lock, *now + 2000000 + (uint64_t)wait, *now, *now + 2000000, *now + 100000000);
        pc_scanout_image(lock, 1, *now, wait, 0, *now);
    }
}

/* 24 images that wait too long begin a movement. What stops it? */
static void begin(PcScanoutLock *lock, uint64_t *now) {
    const uint64_t refresh = 16666667;
    pc_scanout_begin(lock, "start");
    pc_scanout_mode(lock, refresh, refresh);
    int64_t target;
    for (int i = 0; i < 40 && lock->state != PC_SCANOUT_DRAINING; ++i, *now += refresh) {
        pc_scanout_queued(lock, *now);
        pc_scanout_image(lock, pc_scanout_certain(lock, *now + 30000000, *now, *now + 2000000, *now + 40000000),
                         *now, 28000000, 0, *now);
        (void)pc_scanout_pace(lock, 0, *now, &target);
    }
}
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main(void) {
    PcScanoutLock lock = {0};
    uint64_t now = 1000000000;
    int64_t target = -1;
    begin(&lock, &now);
    CHECK(lock.state == PC_SCANOUT_DRAINING && pc_scanout_pace(&lock, 0, now, &target) && target == 19000000);
    CHECK(pc_scanout_pace(&lock, 5000000, now + 200000000, &target) && target == 19000000);
    /* No display time for a quarter of a second. */
    CHECK(!pc_scanout_pace(&lock, 5000000, now + 300000000, &target) && lock.state == PC_SCANOUT_WAITING);
    CHECK(!lock.run && !lock.good && !pc_scanout_pace(&lock, 5000000, now + 300000000, &target));

    begin(&lock, &now);                         /* the window or its display changed */
    pc_scanout_reset(&lock, "changed");
    CHECK(!pc_scanout_pace(&lock, 5000000, now, &target) && lock.state == PC_SCANOUT_WAITING);

    begin(&lock, &now);                         /* the refresh changed: 60 to 59.94 is close, 50 is not */
    pc_scanout_mode(&lock, 16683350, 16683350);
    CHECK(lock.state == PC_SCANOUT_WAITING && !pc_scanout_pace(&lock, 0, now, &target));
    begin(&lock, &now);
    /* Only once the images are shown 20 ms apart. */
    pc_scanout_mode(&lock, 20000000, 20000000);
    CHECK(!pc_scanout_pace(&lock, 0, now, &target) && lock.refresh == 16666667);
    images(&lock, &now, 20, 16666667, 8000000);
    CHECK(lock.mode == PC_SCANOUT_WAITING && lock.refresh == 16666667);
    images(&lock, &now, 7, 20000000, 8000000);
    CHECK(lock.mode == PC_SCANOUT_WAITING);
    images(&lock, &now, 1, 20000000, 8000000);
    CHECK(lock.state == PC_SCANOUT_RATE && lock.refresh == 20000000 && !pc_scanout_pace(&lock, 0, now, &target));
    /* A conflicting declaration is enough, even when the votes tie. */
    for (unsigned i = 0; i < 2; ++i) {
        begin(&lock, &now);
        const uint64_t period = i ? 8333333 : 17000000;
        pc_scanout_mode(&lock, period, period);
        CHECK(!pc_scanout_pace(&lock, 0, now, &target));
        images(&lock, &now, 120, i ? 16666667 : period, 28000000);
        CHECK(!pc_scanout_pace(&lock, 0, now, &target) && lock.offered);
        pc_scanout_mode(&lock, 16666667, 16666667);
        CHECK(!pc_scanout_pace(&lock, 0, now, &target) && !lock.run);
    }
    pc_scanout_begin(&lock, "start");
    pc_scanout_mode(&lock, 17000000, 17000000);
    pc_scanout_mode(&lock, 16666667, 16666667);
    images(&lock, &now, 120, 16666667, 26000000);
    CHECK(!pc_scanout_pace(&lock, 0, now, &target));
    /* At once if the display itself changed. */
    begin(&lock, &now);
    pc_scanout_forget(&lock, "changed");
    pc_scanout_mode(&lock, 20000000, 20000000);
    CHECK(lock.state == PC_SCANOUT_RATE && !pc_scanout_pace(&lock, 0, now, &target));

    /* A miss at an even beat: more is left the next time. Not after a late image. */
    pc_scanout_begin(&lock, "start");
    pc_scanout_mode(&lock, 16666667, 16666667);
    images(&lock, &now, 30, 16666667, 9500000);
    CHECK(lock.state == PC_SCANOUT_WATCHING && !lock.misses);
    images(&lock, &now, 1, 27000000, 15800000);
    images(&lock, &now, 1, 6333334, 26100000);
    CHECK(!lock.misses && !lock.rest);
    images(&lock, &now, 3, 16666667, 9500000);
    images(&lock, &now, 60, 16666667, 26166667);
    CHECK(lock.misses == 1 && lock.state == PC_SCANOUT_DRAINING && lock.target == 26166667 - 12500000);

    /* A correction that changes nothing is not repeated for ten seconds. */
    const unsigned made = lock.corrections;
    CHECK(pc_scanout_pace(&lock, 0, now, &target) && !pc_scanout_pace(&lock, target, now, &target));
    images(&lock, &now, 25, 16666667, 26166667);
    CHECK(lock.state == PC_SCANOUT_NO_EFFECT && lock.corrections == made);
    images(&lock, &now, 560, 16666667, 26166667);
    CHECK(lock.state == PC_SCANOUT_NO_EFFECT && lock.corrections == made);
    images(&lock, &now, 80, 16666667, 26166667);
    CHECK(lock.corrections == made + 1);
    /* Unless something came late while it was at it: that says nothing. */
    CHECK(pc_scanout_pace(&lock, 0, now, &target) && !pc_scanout_pace(&lock, target, now, &target));
    images(&lock, &now, 1, 40000000, 26166667);
    images(&lock, &now, 26, 16666667, 26166667);
    CHECK(lock.corrections == made + 2 && lock.state == PC_SCANOUT_DRAINING);

    /* One that stopped short, because of an image that took long, gets another. */
    pc_scanout_begin(&lock, "start");
    pc_scanout_mode(&lock, 16666667, 16666667);
    images(&lock, &now, 10, 16666667, 48000000);
    images(&lock, &now, 1, 16666667, 40000000);
    images(&lock, &now, 13, 16666667, 48000000);
    CHECK(lock.state == PC_SCANOUT_DRAINING && lock.target == 31000000);
    CHECK(pc_scanout_pace(&lock, 0, now, &target) && !pc_scanout_pace(&lock, target, now, &target));
    images(&lock, &now, 122, 16666667, 17000000);
    CHECK(lock.state == PC_SCANOUT_DRAINING && lock.target == 8000000);
    CHECK(pc_scanout_pace(&lock, 0, now, &target) && !pc_scanout_pace(&lock, target, now, &target));
    images(&lock, &now, 26, 16666667, 9000000);
    images(&lock, &now, 200, 16666667, 16000000);   /* the display is a little slower */
    CHECK(lock.state == PC_SCANOUT_WATCHING);

    /* As seen after a replay: refreshes pass although the images are there. One
     * in the middle of a run: the clock goes as far as it has to now. */
    pc_scanout_begin(&lock, "start");
    pc_scanout_mode(&lock, 16666667, 16666667);
    images(&lock, &now, 12, 16666667, 31000000);
    images(&lock, &now, 23, 16666667, 47000000);
    CHECK(lock.state != PC_SCANOUT_DRAINING);
    images(&lock, &now, 1, 16666667, 47000000);
    CHECK(lock.state == PC_SCANOUT_DRAINING && lock.target == 38000000 && lock.before == 47000000);
    CHECK(pc_scanout_pace(&lock, 0, now, &target) && !pc_scanout_pace(&lock, target, now, &target));
    images(&lock, &now, 14, 16666667, 9000000);     /* another one right after it */
    images(&lock, &now, 24, 16666667, 25666667);
    CHECK(lock.state == PC_SCANOUT_DRAINING && !lock.failures);
    CHECK(pc_scanout_pace(&lock, 0, now, &target) && !pc_scanout_pace(&lock, target, now, &target));
    images(&lock, &now, 14, 16666667, 9000000);     /* undone again: it does not help here */
    images(&lock, &now, 60, 16666667, 25666667);
    CHECK(lock.state == PC_SCANOUT_NO_EFFECT && lock.failures == 1);

    /* Silence and variable timing cannot erase an absolute retry or stop. */
    const uint64_t retry = lock.resume;
    now += 2000000000;
    CHECK(!pc_scanout_pace(&lock, 0, now, &target));
    pc_scanout_reset(&lock, "silent");
    images(&lock, &now, 80, 16666667, 28000000);
    CHECK(lock.resume == retry && !pc_scanout_pace(&lock, 0, now, &target));
    now = retry;
    pc_scanout_in_vain(&lock, now);
    CHECK(lock.resume == now + 2 * PC_SCANOUT_PAUSE);
    now = lock.resume;
    pc_scanout_in_vain(&lock, now);
    CHECK(lock.disabled && lock.failures == 3);
    for (unsigned i = 0; i < 80; ++i) pc_scanout_in_vain(&lock, now);
    now += 4 * PC_SCANOUT_PAUSE;
    pc_scanout_mode(&lock, 16666667, 20000000);
    pc_scanout_mode(&lock, 16666667, 16666667);
    images(&lock, &now, 120, 16666667, 28000000);
    CHECK(lock.disabled && lock.failures == 3 && !pc_scanout_pace(&lock, 0, now, &target));
    begin(&lock, &now);
    CHECK(!lock.disabled && pc_scanout_pace(&lock, 0, now, &target));

    /* A time that is missing now and then. Every other one is too many. */
    for (int every = 15; every >= 2; every -= 13) {
        pc_scanout_begin(&lock, "start");
        pc_scanout_mode(&lock, 16666667, 16666667);
        for (int i = 1; i <= 400 && lock.state != PC_SCANOUT_DRAINING; ++i, now += 16666667) {
            pc_scanout_queued(&lock, now);
            pc_scanout_image(&lock, i % every != 0, now, i % every ? 16000000 : 0, 0, now);
        }
        CHECK((lock.state == PC_SCANOUT_DRAINING) == (every == 15));
    }

    begin(&lock, &now);
    pc_scanout_mode(&lock, 16666700, 16666700); /* the driver improved its figure */
    CHECK(lock.state == PC_SCANOUT_DRAINING);
    pc_scanout_mode(&lock, 16666700, UINT64_MAX);
    CHECK(lock.state == PC_SCANOUT_VARIABLE && !pc_scanout_pace(&lock, 0, now, &target));
    pc_scanout_mode(&lock, 0, 0);
    CHECK(lock.state == PC_SCANOUT_UNKNOWN && !pc_scanout_pace(&lock, 0, now, &target));

    begin(&lock, &now);                         /* new window images */
    pc_scanout_begin(&lock, "new");
    CHECK(!pc_scanout_pace(&lock, 0, now, &target) && lock.state == PC_SCANOUT_UNKNOWN);

    /* Times that cannot be true, or whose work was not measured, move nothing. */
    pc_scanout_mode(&lock, 16666667, 16666667);
    for (int i = 0; i < 400; ++i, now += 16666667) {
        pc_scanout_queued(&lock, now);
        pc_scanout_image(&lock, 0, now, 40000000, 0, now);
        CHECK(!pc_scanout_pace(&lock, 0, now, &target));
    }
    CHECK(!pc_scanout_certain(&lock, now - 1, now, now, now));
    puts("ok");
    return 0;
}
'''


@pytest.fixture(scope='module')
def build(tmp_path_factory):
    compiler = shutil.which(os.environ.get('CC', 'clang' if os.name == 'nt' else 'cc'))
    if compiler is None:
        pytest.skip('C compiler required')
    directory = tmp_path_factory.mktemp('scanout')

    def run(name, text):
        source = directory / f'{name}.c'
        source.write_text(text, encoding='utf-8')
        binary = directory / (name + ('.exe' if os.name == 'nt' else ''))
        subprocess.run([compiler, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror', '-I', SDK,
                        source, '-o', binary, '-lm'], check=True)
        return binary
    return run


@pytest.fixture(scope='module')
def simulate(build):
    binary = build('simulate', SOURCE)

    def run(hz, seconds=60, stall=0, depth=0, word='-', begin=6):
        raw = subprocess.check_output([binary, str(hz), str(seconds), str(stall), str(depth), word, str(begin)], text=True)
        result = eval(raw)
        # Whatever the display does: the clock is never ahead of its own
        # schedule, never more than six periods behind it, and all movements
        # together never exceed these and one period in 20 s. Checked at every
        # tick against the time that has passed by then.
        assert 0 <= result['shift'] <= result['highest'] <= LIMIT
        assert result['low'] >= -0.001
        assert result['over'] <= 0.001
        assert result['high'] <= LIMIT + SETTLE * seconds + 0.001
        # It is the clock that nothing moves, and that displacement. The other
        # losses are those of stalls, as without any of this.
        assert result['apart'] < 0.001
        assert result['loss'] <= result['stalls'] + 0.001
        assert result['wrong'] == 0
        return result
    return run


@pytest.mark.parametrize('stall,depth', [(0, 0), (20, 1), (7, 2), (1, 1)])
@pytest.mark.parametrize('hz', [59.94, 60, 60.05, 119.88, 144])
def test_an_hour_of_the_game_is_an_hour(simulate, hz, stall, depth):
    """Delivered ticks against elapsed time, with the bounds checked at every tick."""
    result = simulate(hz, 3600, stall, depth)
    if not stall:
        assert result['loss'] == 0
    if hz > 100:
        assert (result['state'], result['highest'], result['corrections']) == ('rate', 0, 0)


@pytest.mark.parametrize('hz', [59.98, 60, 60.02])
@pytest.mark.parametrize('depth', [1, 2])
def test_an_image_too_many_leaves_without_a_repeated_one(simulate, hz, depth):
    # One stall. Before and after it, each image is shown for one refresh,
    # except where the display itself gains or loses one in a while.
    result = simulate(hz, 90, 60, depth)
    assert 1 <= result['corrections'] <= (1 if hz == 60 else 5)
    assert result['highest'] <= (depth + abs(hz - 60) * 90 + 1) * 1000 / 60 + 0.1
    assert result['state'] == 'watching'
    assert result['slow'] <= (0 if hz == 60 else result['quiet'] / 25)
    assert result['repeated'] + result['replaced'] <= 3
    assert result['slack'] < 1000 / 60 + 1


def test_the_displacement_ends_at_its_limit(simulate):
    # Two images too many every 10 s are more than its schedule takes over. An
    # image that cannot be taken back as a whole costs nothing.
    result = simulate(60, 600, 10, 2)
    assert result['state'] == 'limit'
    assert LIMIT / 2 < result['highest'] <= LIMIT
    assert result['settled'] <= SETTLE * 600


def test_an_image_too_many_twice_a_minute_never_reaches_the_limit(simulate):
    # As often as in the menus. An hour of that is 2 s longer. Few of them need
    # a second, short movement.
    result = simulate(60, 3600, 30, 1)
    assert result['state'] == 'watching'
    assert result['highest'] < LIMIT / 2
    assert result['slow'] == 0 and 110 <= result['corrections'] <= 125


def test_images_are_not_left_where_they_miss_refreshes(simulate):
    # The driver that was seen in the menus. Each correction used to leave the
    # images 4 ms before a refresh, and one of the next few hundred missed it.
    for begin in range(0, 16, 2):
        result = simulate(60, 300, 0, 0, 'latch', begin)
        assert result['corrections'] <= 1, result
        assert result['missed'] <= 1
        assert result['highest'] < 1000 / 60


def test_late_work_is_taken_back_once_each_time(simulate):
    result = simulate(60, 600, 0, 0, 'work')
    assert result['state'] == 'watching'
    assert result['corrections'] <= 31 and result['highest'] < LIMIT / 2


def test_late_ticks_leave_no_image_too_many(simulate):
    # 3 to 43 ms late, every other second: the clock keeps its beat.
    for begin in range(0, 16, 2):
        result = simulate(60, 300, 2, 0, 'ticks', begin)
        assert result['corrections'] <= 1, result
        assert result['slow'] < 60


def test_the_usual_delay_does_not_depend_on_where_the_clock_began(simulate):
    delays = [simulate(60, 120, 0, 0, '-', begin)['delay'] for begin in range(0, 16, 1)]
    assert max(delays) < 17


def test_a_faster_display_does_not_repeat_more_images(simulate):
    # It shows an image twice now and then, for want of another one.
    result = simulate(60.05, 600)
    assert result['repeated'] <= 0.05 * 600 * 1.6


def test_scenes_at_half_the_rate_give_it_back(simulate):
    # Half of the times are reported wrongly there, as a driver did.
    result = simulate(60, 600, 11, 1, 'half')
    assert result['returns'] >= 3
    assert result['corrections'] >= 3
    assert result['highest'] < LIMIT * 2 / 3
    assert result['slow'] < result['quiet'] / 20


@pytest.mark.parametrize('hz', [50, 59, 61, 75, 144])
def test_other_refresh_rates_leave_the_clock_alone(simulate, hz):
    result = simulate(hz, 60, 7, 1)
    assert (result['state'], result['highest']) == ('rate', 0)


@pytest.mark.parametrize('word,state', [('variable', 'variable'), ('silent', 'unknown')])
def test_a_refresh_that_is_not_known_to_be_fixed_leaves_it_alone(simulate, word, state):
    result = simulate(60, 60, 7, 1, word)
    assert (result['state'], result['highest']) == (state, 0)


def test_times_off_any_fixed_refresh_stop_it(simulate):
    result = simulate(60, 60, 7, 1, 'loose')
    assert result['state'] == 'variable'
    assert result['highest'] < 34


def test_a_path_that_always_keeps_an_image_stops_it(simulate):
    result = simulate(60, 60, 0, 0, 'always')
    assert result['state'] in ('no_effect', 'limit')
    assert result['corrections'] <= 6


def test_without_display_times_it_stays_where_it_is(simulate):
    result = simulate(60, 60, 25, 2, 'deaf')
    assert (result['state'], result['highest']) == ('waiting', 0)


def test_changes_of_the_window_only_cost_time(simulate):
    result = simulate(60, 600, 110, 1, 'moved')
    assert result['slow'] < result['quiet'] / 20


def test_what_stops_a_movement(build):
    assert subprocess.check_output([build('flight', FLIGHT)], text=True).split() == ['ok']
