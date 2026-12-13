"""Deterministic timing of the real timer service adapter. Own work: djultra64."""
import os
from pathlib import Path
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
    assert 14_500_000 <= gap <= 16_666_667, gap
    if late_ms == 1:
        assert gap == 15_666_666  # normal jitter keeps the previous absolute phase


def test_fractional_display_diagnostic_and_invalid_rates(tick):
    assert tick(10_000_000, 5994, rate=59.94)[0] == 1_010_000_000
    for rate in ('nan', 'inf', 'bad', '0', '-1'):
        assert tick(10_000_000, 60, rate=rate)[0] == 20_000_000
