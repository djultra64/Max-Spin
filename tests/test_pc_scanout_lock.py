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
 * the driver keeps too many after each of them, and a word for special cases.
 * Every time is also compared with a clock that nothing moves. */
int main(int argc, char **argv) {
    if (argc != 6) return 2;
    const double hz = atof(argv[1]), refresh = 1e9 / hz;
    const long ticks = atol(argv[2]) * 60, stall = atol(argv[3]) * 60;
    const int depth = atoi(argv[4]);
    const char *const word = argv[5];
#define IS(name) (!strcmp(word, name))
    enum { LATE = 3 };
    struct { double flip, real; uint64_t called, done; int certain; } image[LATE + 1] = {{0}};
    PcScanoutLock lock = {0};
    PcFrameClock clock, plain;
    const uint64_t begin = 1000000000, told = (uint64_t)refresh;
    pc_scanout_begin(&lock, "start");
    if (!IS("silent")) pc_scanout_mode(&lock, told, IS("variable") ? told * 2 : told);
    if (!pc_frame_clock_init(&clock, 1000000000, 60) || !pc_frame_clock_init(&plain, 1000000000, 60)) return 2;
    uint64_t due = begin, plain_due = begin, stalls = 0;
    double last = 0, loss = 0, worst = 0, error_low = 0, error_high = 0;
    long repeated = 0, replaced = 0, slow = 0, quiet = 0, wrong = 0;
    int64_t highest = 0;
    unsigned extra = 0, settle = 0;
    double slack = 0;
    for (long i = 0; i < ticks; ++i) {
        uint64_t now = due + (uint64_t)chance(200000);
        const int stopped = stall && i % stall == stall - 1;
        if (stopped) {
            now += (uint64_t)(5e6 + chance(400e6));
            stalls += now - due;
        }
        /* What the clock drops by its own rules, whatever else happens. */
        const uint64_t late = now - due, eighth = clock.period / 8;
        loss += late >= clock.period ? (double)late : late > eighth ? (double)(late - eighth) : 0;
        plain_due = pc_frame_clock_next(&plain, plain_due + late, plain_due);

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
        const double apart = fabs((double)due - (double)plain_due - (double)pc_frame_shift);
        if (apart > worst) worst = apart;
        if (pc_frame_shift > highest) highest = pc_frame_shift;
        if (half && i % 2) continue;

        const uint64_t called = now + 1000000 + (uint64_t)chance(500000), done = called + 1500000;
        double flip = (double)done + 900000;
        int answered = 1;
        if (IS("loose")) flip += chance(9e6);
        else {
            flip = (floor(flip / refresh) + 1) * refresh;
            if (stopped) extra = (unsigned)depth;
            if (IS("always")) flip += refresh;          /* it has room, and takes the time */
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
           " 'returns': %u, 'wrong': %ld, 'slack': %.3f, 'changes': %u}\n", pc_scanout_state(lock.state),
           (double)pc_frame_shift / 1e6, (double)highest / 1e6, error_low / 1e6, error_high / 1e6, worst / 1e6,
           loss / 1e6, (double)stalls / 1e6, slow, quiet, repeated, replaced, lock.corrections, lock.returns,
           wrong, slack / 1e6, lock.changes);
    return 0;
}
'''
LIMIT = 1000 / 60 * 6       # ms, how far the clock may ever be behind its own schedule
FLIGHT = r'''
#include <stdio.h>
#include "d3d/pc_scanout_lock.h"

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
    CHECK(lock.state == PC_SCANOUT_DRAINING && pc_scanout_pace(&lock, 0, now, &target) && target == 16666667);
    CHECK(pc_scanout_pace(&lock, 5000000, now + 200000000, &target) && target == 16666667);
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
    pc_scanout_mode(&lock, 20000000, 20000000);
    CHECK(lock.state == PC_SCANOUT_RATE && !pc_scanout_pace(&lock, 0, now, &target));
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

    def run(hz, seconds=60, stall=0, depth=0, word='-'):
        raw = subprocess.check_output([binary, str(hz), str(seconds), str(stall), str(depth), word], text=True)
        result = eval(raw)
        # Whatever the display does: the clock is never ahead of its own
        # schedule, and never more than six periods behind it.
        assert 0 <= result['shift'] <= result['highest'] <= LIMIT
        assert result['low'] >= -0.001
        assert result['high'] <= LIMIT + 0.001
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
    assert 1 <= result['corrections'] <= (1 if hz == 60 else 3)
    assert result['highest'] <= (depth + abs(hz - 60) * 90) * 1000 / 60 + 0.1
    assert result['state'] == 'watching'
    assert result['slow'] <= (0 if hz == 60 else result['quiet'] / 25)
    assert result['repeated'] + result['replaced'] <= 3
    assert result['slack'] < 1000 / 60 + 1


def test_the_displacement_ends_at_its_limit(simulate):
    # Without scenes at half the rate nothing is ever given back.
    result = simulate(60, 600, 10, 2)
    assert result['state'] == 'limit'
    assert result['highest'] > LIMIT - 2


def test_scenes_at_half_the_rate_give_it_back(simulate):
    # Half of the times are reported wrongly there, as a driver did.
    result = simulate(60, 600, 50, 1, 'half')
    assert result['returns'] >= 3
    assert result['corrections'] >= 3
    assert result['highest'] < LIMIT / 2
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
