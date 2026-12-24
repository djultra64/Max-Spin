"""Deterministic timing of the real timer service adapter. Own work: djultra64."""
import os
from pathlib import Path
import random
import shutil
import subprocess
import pytest


KERNEL = Path(__file__).resolve().parents[1] / 'vendor/xboxrecomp/src/kernel'


@pytest.fixture(scope='module')
def tick(tmp_path_factory):
    compiler = shutil.which(os.environ.get('CC', 'clang' if os.name == 'nt' else 'cc'))
    if compiler is None:
        pytest.skip('C compiler required')
    directory = tmp_path_factory.mktemp('clock')
    code = (KERNEL / 'kernel_bridge.c').read_text(encoding='utf-8')
    start = code.index('static LONGLONG g_vblank_wait_deadline')
    adapter = code[start:code.index('\n}', start) + 2]
    path = directory / 'timer.c'
    path.write_text(r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pc_frame_clock.h"
typedef long long LONGLONG;
typedef struct { LONGLONG QuadPart; } LARGE_INTEGER;
#define NV2A_PCRTC_INTR_0 4
#define NV2A_PCRTC_INTR_VBLANK 1
static LONGLONG now, frequency, count;
static int QueryPerformanceFrequency(LARGE_INTEGER *f) { f->QuadPart=frequency; return 1; }
static int QueryPerformanceCounter(LARGE_INTEGER *q) { q->QuadPart=now; return 1; }
static void w32_sched_observer_vblank(uint64_t value,uint64_t due,uint64_t period,int fired) {
    if (!period || fired != (value >= due)) abort();
}
static void nv2a_latch(unsigned addr,unsigned flag) {
    if(addr != 4 || flag != 1) abort();
    count++;
}
''' + adapter + r'''
int main(int argc, char **argv) {
    if (argc != 4) return 1;
    frequency = atoll(argv[1]);
    now = frequency;
    for (unsigned i = 0; i < (unsigned)atoi(argv[2]); ++i) {
        kernel_vblank_tick();
        if (g_vblank_wait_deadline <= now || count != (LONGLONG)i+1) return 2;
        now = g_vblank_wait_deadline;
    }
    now += atoll(argv[3]);
    LONGLONG before=count;
    kernel_vblank_tick();
    LONGLONG next=g_vblank_wait_deadline;
    kernel_vblank_tick();
    printf("%lld %lld %lld\n", now, next, count-before);
    return 0;
}
''', encoding='utf-8')
    binary = directory / ('timer.exe' if os.name == 'nt' else 'timer')
    subprocess.run([compiler, '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I', KERNEL,
                    path, '-o', binary], check=True)

    def run(frequency, frames, late=0, rate=60):
        env = dict(os.environ, RECOMP_VBLANK='1', RECOMP_VBLANK_HZ=str(rate))
        raw = subprocess.check_output([binary, str(frequency), str(frames), str(late)], env=env)
        return tuple(map(int, raw.split()))
    return run


@pytest.mark.parametrize('frequency', [10_000_000, 1_000_000_000, 3_579_545])
def test_ten_minutes_without_integer_period_drift(tick, frequency):
    now, deadline, count = tick(frequency, 36000)
    assert count == 1
    assert now == frequency * 601
    assert 0 < deadline - now <= frequency // 60 + 1


@pytest.mark.parametrize('late_ms', [1, 4, 13, 16, 17, 33, 50, 75, 250, 2000])
def test_loading_pause_never_emits_catchup_bursts(tick, late_ms):
    now, deadline, count = tick(1_000_000_000, 60, late_ms * 1_000_000)
    assert count == 1
    gap = deadline - now
    assert 14_500_000 <= gap <= 27_083_334, gap
    if late_ms != 4:        # that one is made up for in two steps
        beat = (deadline - 1_000_000_000) % (1_000_000_000 / 60)
        assert min(beat, 1_000_000_000 / 60 - beat) < 200


BEAT = r'''
#include <stdio.h>
#include <stdlib.h>
#include "pc_frame_clock.h"
/* The lateness of each tick in microseconds -> its time, the next deadline and
 * what is told of the one after that, in nanoseconds. */
int main(void) {
    PcFrameClock clock;
    if (!pc_frame_clock_init(&clock, 1000000000, 60)) return 1;
    uint64_t due = 1000000000;
    for (long late; scanf("%ld", &late) == 1;) {
        const uint64_t now = due + (uint64_t)late * 1000;
        due = pc_frame_clock_tick(&clock, now, due);
        printf("%llu %llu %llu\n", (unsigned long long)now, (unsigned long long)due,
               (unsigned long long)(due + clock.period - pc_frame_made_up(1)));
    }
    return 0;
}
'''
PERIOD = 1000 / 60


@pytest.fixture(scope='module')
def beat(tmp_path_factory):
    compiler = shutil.which(os.environ.get('CC', 'clang' if os.name == 'nt' else 'cc'))
    if compiler is None:
        pytest.skip('C compiler required')
    directory = tmp_path_factory.mktemp('beat')
    (directory / 'beat.c').write_text(BEAT, encoding='utf-8')
    binary = directory / ('beat.exe' if os.name == 'nt' else 'beat')
    subprocess.run([compiler, '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-I', KERNEL,
                    directory / 'beat.c', '-o', binary], check=True)

    def run(late_ms):
        text = ' '.join(str(round(x * 1000)) for x in late_ms)
        rows = [tuple((int(x) - 1_000_000_000) / 1e6 for x in line.split()) for line in
                subprocess.check_output([binary], input=text, text=True).splitlines()]
        assert len(rows) == len(late_ms)
        return tuple(zip(*rows))
    return run


def off(deadline):
    """ms from the closest beat of a clock that nothing disturbs"""
    return (deadline / PERIOD + .5) % 1 * PERIOD - PERIOD / 2


@pytest.mark.parametrize('late,left_out,ticks', [(1, 0, 1), (3, 0, 2), (5, 0, 3), (6.2, 0, 3), (6.3, 1, 1), (13, 1, 1),
                                                 (20, 1, 2), (50, 3, 1), (500, 30, 1)])
def test_a_late_tick_leaves_the_beat_where_it_was(beat, late, left_out, ticks):
    # Made up for within three ticks, or the whole beats it missed are left out.
    times, dues, told = beat([0] * 60 + [late] + [0] * 60)
    assert all(abs(off(t)) < .001 for t in dues[:60] + dues[60 + ticks - 1:])
    assert round(dues[-1] / PERIOD) == len(dues) + left_out
    gaps = [b - a for a, b in zip(times[60:], times[61:])]
    assert min(gaps) >= PERIOD * 7 / 8 - .001 and max(gaps) <= PERIOD * 13 / 8 + .001
    # The deadline told for the tick after the next one comes true.
    assert all(abs(a - b) < .001 for a, b in zip(told[60:], dues[61:]))


@pytest.mark.parametrize('late', [.2, 1, 2, 3, 4])
def test_a_timer_that_is_always_late_by_the_same_keeps_the_rate(beat, late):
    times, dues, _ = beat([0] * 10 + [late] * 600)
    assert round(dues[-1] / PERIOD) == len(dues) and abs(off(dues[-1])) < .001
    assert min(b - a for a, b in zip(times, times[1:])) >= PERIOD * 7 / 8 - .001


def test_many_late_ticks_never_move_the_beat(beat):
    chance = random.Random(60)
    late = [chance.choice((0, 0, 0, chance.uniform(0, 8), chance.uniform(0, 60))) for _ in range(6000)] + [0] * 3
    times, dues, _ = beat(late)
    assert abs(off(dues[-1])) < .001
    # No tick comes right after another one, and none waits longer than for the
    # beat after the one it missed.
    waits = [due - time for time, due in zip(times, dues)]
    assert min(waits) >= PERIOD * 5 / 8 - .001 and max(waits) <= PERIOD * 13 / 8 + .001
    # The time lost is that of the late ticks, up to a beat at most.
    lost = dues[-1] - len(dues) * PERIOD
    assert 0 < lost <= sum(x + PERIOD * 5 / 8 for x in late if x > 2)


def test_fractional_display_diagnostic_and_invalid_rates(tick):
    assert tick(10_000_000, 5994, rate=59.94)[0] == 1_010_000_000
    for rate in ('nan', 'inf', 'bad', '0', '-1'):
        assert tick(10_000_000, 60, rate=rate)[0] == 20_000_000
