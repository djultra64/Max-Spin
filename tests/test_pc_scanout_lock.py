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
#define CHANCE(n) ((uint64_t)rand() * (n) / RAND_MAX)
#include "d3d/pc_scanout_lock.h"
#include "kernel/pc_frame_clock.h"

/* scene: 0 one image too many in the queue, 1 images that take a time of their
 * own after a refresh, 2 no fixed refresh, 3 images shown as soon as they are ready,
 * 4 half the rate for a while, with some times reported too early or late, as a driver did */
int main(int argc, char **argv) {
    const int scene = atoi(argv[1]), depth = atoi(argv[3]);
    const double refresh = atof(argv[2]);
    (void)argc;
    enum { IMAGES = 3600, LATE = 3 };
    static struct { double flip, real; uint64_t ready; int64_t shift; } image[IMAGES];
    PcScanoutLock lock;
    PcFrameClock clock;
    pc_scanout_begin(&lock, (uint64_t)refresh, 0);
    pc_frame_clock_init(&clock, 1000000000, 60);
    uint64_t due = 1000000000;
    double last = 0;
    unsigned doubled = 0, slow = 0;
    int64_t slack = 0;
    for (int i = 0; i < IMAGES; ++i) {
        const int64_t shift = pc_frame_shift;
        const uint64_t ready = due + 3000000 + (uint64_t)(i % 5) * 200000;
        double earliest = (double)ready + 1200000, flip;
        if (scene == 2 || scene == 3) flip = earliest + (scene == 2 ? (double)CHANCE(9000000) : 0);
        else {
            flip = ((double)(uint64_t)(earliest / refresh) + 1) * refresh;
            if (scene == 1) flip += refresh;
            if (i < 60 && flip < last + refresh / 2) flip = last + refresh;
            if (i == (scene == 4 ? 2000 : 60)) flip += depth * refresh;           /* a stall filled the queue */
            else while (flip < last + refresh / 2) flip += refresh;
        }
        const int half = scene == 4 && i > 200 && i < 2000;
        if (i > 60 && flip > last + 1.5 * refresh && !half && i != 2000) ++doubled;
        last = flip;
        image[i].flip = flip;
        if (scene == 4 && i > 200 && i < 1990 && i % 4 < 2) image[i].flip -= refresh / (i % 4 ? 2 : 3);
        else if (scene == 4 && i > 200 && i < 1990 && i % 8 == 7) image[i].flip += refresh / 5;
        image[i].real = flip;
        image[i].ready = ready;
        image[i].shift = shift;
        slack = (int64_t)flip - (int64_t)ready;
        if (i > (scene == 4 ? 2180 : 240) && slack > (int64_t)refresh) ++slow;
        /* The result of an image arrives a few images later. */
        if (i >= LATE) {
            int wrong;
            const uint64_t shown = pc_scanout_grid(&lock, (uint64_t)image[i - LATE].flip, image[i - LATE].ready, &wrong);
            const double error = (double)shown - image[i - LATE].real;
            if (scene == 4 && (error > 1e5 || error < -1e5)) return 1;
            if (!wrong || lock.state == PC_SCANOUT_VARIABLE)
                pc_frame_shift_wanted = pc_scanout_flip(&lock, shown, image[i - LATE].ready, image[i - LATE].shift, shift);
        }
        due = pc_frame_clock_next(&clock, due, due) + pc_frame_clock_steer(&clock);
        if (half) due = pc_frame_clock_next(&clock, due, due) + pc_frame_clock_steer(&clock);
    }
    printf("%s %u %u %.3f %.3f %u\n", pc_scanout_state(lock.state), doubled, slow, (double)slack / 1e6,
           (double)pc_frame_shift / 1e6, lock.corrections);
    return 0;
}
'''


@pytest.fixture(scope='module')
def simulate(tmp_path_factory):
    compiler = shutil.which(os.environ.get('CC', 'clang' if os.name == 'nt' else 'cc'))
    if compiler is None:
        pytest.skip('C compiler required')
    directory = tmp_path_factory.mktemp('scanout')
    source = directory / 'scanout.c'
    source.write_text(SOURCE, encoding='utf-8')
    binary = directory / ('scanout.exe' if os.name == 'nt' else 'scanout')
    subprocess.run([compiler, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror', '-I', SDK,
                    source, '-o', binary], check=True)

    def run(scene, refresh, depth=0):
        raw = subprocess.check_output([binary, str(scene), str(refresh), str(depth)], text=True).split()
        return raw[0], int(raw[1]), int(raw[2]), float(raw[3]), float(raw[4]), int(raw[5])
    return run


@pytest.mark.parametrize('refresh', [1e9 / 60, 1e9 / 59.94, 1e9 / 60.05, 1e9 / 120])
@pytest.mark.parametrize('depth', [0, 1, 2])
def test_a_full_queue_empties_without_a_repeated_image(simulate, refresh, depth):
    state, doubled, slow, slack, _, corrections = simulate(0, refresh, depth)
    assert state == 'steering'
    assert slow == 0
    assert doubled <= (0 if refresh > 1e7 else 3600)   # two refreshes for each image at 120 Hz
    assert 1.2 < slack < 6
    assert corrections <= 3


@pytest.mark.parametrize('refresh', [1e9 / 50, 1e9 / 75, 1e9 / 144, 1e9 / 59])
def test_other_refresh_rates_leave_the_clock_alone(simulate, refresh):
    state, _, _, _, shift, _ = simulate(0, refresh)
    assert (state, shift) == ('rate', 0)


def test_images_without_a_fixed_refresh_stop_it(simulate):
    state, _, _, _, shift, _ = simulate(2, 1e9 / 60)
    assert state == 'variable'
    assert abs(shift) < 34


def test_a_path_that_always_adds_a_refresh_stops_it(simulate):
    state, _, _, _, shift, _ = simulate(1, 1e9 / 60)
    assert state in ('no_effect', 'paused')
    # Three attempts, each stopped by the budget of recent movement.
    assert abs(shift) < 20 * 1000 / 60


def test_a_display_that_follows_the_images_stops_it(simulate):
    state, _, _, _, shift, _ = simulate(3, 1e9 / 60)
    assert state == 'no_effect'
    assert abs(shift) < 34


@pytest.mark.parametrize('depth', [0, 1, 2])
def test_times_that_cannot_be_true_do_not_stop_it(simulate, depth):
    state, doubled, slow, slack, _, _ = simulate(4, 1e9 / 60, depth)
    assert (state, slow) == ('steering', 0)
    assert doubled == 0
    assert 1.2 < slack < 6
