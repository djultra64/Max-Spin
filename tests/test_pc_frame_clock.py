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
#include <stdatomic.h>
static _Atomic(void (*)(void)) display_pump;
static int display_due;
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
    if (!strcmp(argv[3], "alternate")) {
        const LONGLONG start = now;
        for (int i=0; i<6000; ++i) {
            const LONGLONG prior = count, last = pc_frame_report.last;
            now = g_vblank_wait_deadline + (i % 2 ? 0 : frequency / 200);
            kernel_vblank_tick();
            if (count == prior) {
                if (g_vblank_wait_deadline <= now) return 4;
                now = g_vblank_wait_deadline;
                kernel_vblank_tick();
            }
            if (count != prior + 1 || now - last < frequency/60 - frequency/60/8) return 5;
        }
        printf("%lld %lld %lld\n", start, g_vblank_wait_deadline, (long long)pc_frame_report.skipped);
        return 0;
    }
    now += atoll(argv[3]);
    LONGLONG before=count;
    kernel_vblank_tick();
    LONGLONG next=pc_frame_report.release;
    if (g_vblank_wait_deadline < next) {
        now = g_vblank_wait_deadline;
        kernel_vblank_tick();
        if (g_vblank_wait_deadline != next) return 3;
        now = pc_frame_report.last;
    }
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


@pytest.mark.parametrize('frequency', [10_000_000, 1_000_000_000])
def test_alternating_primary_wakes_in_timer_adapter(tick, frequency):
    first, next_beat, skipped = tick(frequency, 60, 'alternate')
    assert next_beat == first + 100 * frequency
    assert skipped == 0


@pytest.mark.parametrize('late_ms', [1, 4, 13, 16, 17, 33, 50, 75, 250, 2000])
def test_loading_pause_never_emits_catchup_bursts(tick, late_ms):
    now, deadline, count = tick(1_000_000_000, 60, late_ms * 1_000_000)
    assert count == 1
    gap = deadline - now
    assert 14_583_333 <= gap <= 16_666_667, gap


BEAT = r'''
#include <stdio.h>
#include <stdlib.h>
#include "pc_frame_clock.h"
/* One error per requested beat. The same service thread handles earlier
 * wakes without dispatch and waits out any remaining guard. */
int main(int argc, char **argv) {
    PcFrameClock clock;
    if (!pc_frame_clock_init(&clock, 1000000000, 60)) return 1;
    uint64_t due = 1000000000;
    for (long late; scanf("%ld", &late) == 1;) {
        const uint64_t wake = clock.ticks ? pc_frame_wake(&clock) : due;
        uint64_t now = wake + (uint64_t)late * 1000;
        if (now < due) now = due;
        if (argc > 1) {
            const int64_t target = (clock.ticks / 9) % 2 ? 0 : atoll(argv[1]);
            pc_frame_request((PcFrameTarget){pc_frame_generation, now+100000000, target});
        }
        due = pc_frame_clock_tick(&clock, now, due);
        PcFrameClock prediction = clock;
        const uint64_t second = pc_frame_clock_next(&prediction, due, due);
        printf("%llu %llu %llu %llu\n", (unsigned long long)now, (unsigned long long)due,
               (unsigned long long)second, (unsigned long long)clock.skipped);
    }
    /* At 10 MHz one hour of floored periods is almost a beat short. */
    pc_frame_clock_init(&clock, 10000000, 60);
    pc_frame_clock_next(&clock, UINT64_C(36000000000)-1, 0);
    if (clock.skipped != 215999) return 2;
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

    def run(late_ms, steer=False):
        text = ' '.join(str(round(x * 1000)) for x in late_ms)
        args = [binary, '5000000'] if steer else [binary]
        raw = subprocess.check_output(args, input=text, text=True)
        rows = [tuple(map(int, line.split())) for line in raw.splitlines()]
        assert len(rows) == len(late_ms)
        return tuple(zip(*rows))
    return run


def previous(errors):
    """Independent integer reference for c80e929, in ns."""
    due = 1_000_000_000
    period = due // 60
    for i, ms in enumerate(errors):
        late = round(ms * 1000) * 1000
        now = due + late
        yield now
        step = (i + 1) * 1_000_000_000 // 60 - i * 1_000_000_000 // 60
        due = now + step - (min(period // 8, late) if late < period else 0)


@pytest.mark.parametrize('late,skipped', [(1, 0), (3, 0), (5, 0), (6.2, 0), (6.3, 0), (13, 0),
                                          (20, 1), (50, 3), (500, 30)])
def test_a_late_tick_leaves_the_beat_where_it_was(beat, late, skipped):
    times, dues, told, lost = beat([0] * 60 + [late] + [0] * 60)
    assert lost[-1] == lost[60] == skipped
    assert dues[-1] == 1_000_000_000 + (len(times) + skipped) * 1_000_000_000 // 60
    assert told[60:-1] == dues[61:]


@pytest.mark.parametrize('interval', [1, 2])
@pytest.mark.parametrize('errors', [[x] for x in (1, 3, 5, 6.3, 13, 20, 50, 500)] +
                         [[5, 5, 0], [5, 0] * 3000, [4] * 600, [3] * 600, [.2] * 600],
                         ids=lambda e: str(e[:3]))
def test_wakes_and_a_twelve_ms_consumer(beat, interval, errors):
    errors = [0] * 60 + errors + [0] * 60
    baseline = list(previous(errors))
    period = 1_000_000_000 // 60
    floor = period - period // 8
    for steer in (False, True):
        times, dues, _, lost = beat(errors, steer)
        assert min(b - a for a, b in zip(times, times[1:])) >= floor
        assert all(due - now >= floor for now, due in zip(times, dues))
        if not steer:
            # By every previous dispatch time we have delivered at least
            # as many ticks, allowing a counter unit for fractional carry.
            assert all(now <= old + 1 for now, old in zip(times, baseline))
            if max(errors) < PERIOD:
                assert lost[-1] == 0
                assert times[-1] == times[0] + (len(times)-1) * 1_000_000_000 // 60
        for stream in (times, baseline):
            ready = 0
            for now in stream[::interval]:
                assert now >= ready
                ready = now + 12_000_000


def test_many_late_ticks_never_move_the_beat(beat):
    chance = random.Random(60)
    late = [0] + [chance.choice((0, 0, 0, chance.uniform(0, 8), chance.uniform(0, 60))) for _ in range(6000)] + [0] * 10
    times, dues, _, lost = beat(late)
    assert dues[-1] == times[0] + (len(times)+lost[-1]) * 1_000_000_000 // 60
    assert all(14_583_333 <= due - now <= 16_666_667 for now, due in zip(times, dues))
    assert all(now <= old + 1 for now, old in zip(times, previous(late)))
    assert 0 < lost[-1] <= sum(int(x / PERIOD) for x in late)


def test_fractional_display_diagnostic_and_invalid_rates(tick):
    assert tick(10_000_000, 5994, rate=59.94)[0] == 1_010_000_000
    for rate in ('nan', 'inf', 'bad', '0', '-1'):
        assert tick(10_000_000, 60, rate=rate)[0] == 20_000_000
