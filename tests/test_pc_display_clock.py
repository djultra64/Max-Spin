"""Run the real host display clock and event code on synthetic state. djultra64."""
import os
from pathlib import Path
import shutil
import subprocess
import unittest


ROOT = Path(__file__).resolve().parents[1]


def functions(source, *names):
    result = []
    for name in names:
        start = source.index(name)
        result.append(source[start:source.index('\n}', start)+2])
    return '\n'.join(result)


def kernel_units(sdk):
    bridge = (sdk/'src/kernel/kernel_bridge.c').read_text(encoding='utf-8')
    hal = (sdk/'src/kernel/kernel_hal.c').read_text(encoding='utf-8')
    return '\n'.join((
        bridge[bridge.index('#define XBOX_NV2A_REG_BASE'):bridge.index('#define NV2A_VECTOR')].rstrip(),
        '#define NV2A_VECTOR 3u',
        hal[hal.index('static CRITICAL_SECTION g_dispatch_cs'):hal.index('static void dispatch_lock(void)')],
        functions(hal, 'static void dispatch_unlock(void)', 'int xbox_DispatchLockTry(void)',
                  'void xbox_DispatchLockLeave(void)'),
        '#define QueryPerformanceFrequency observe_frequency',
        hal[hal.index('#define XBOX_TSC_HZ'):hal.index('uint64_t xbox_ReadTimeStampCounter(void)')],
        functions(hal, 'uint64_t xbox_ReadTimeStampCounter(void)'),
        '#undef QueryPerformanceFrequency',
        '#define InitializeCriticalSection observe_init',
        bridge[bridge.index('#define KE_SHADOW_SIZE'):bridge.index('/* Insert a mapping guest_va')],
        '#undef InitializeCriticalSection',
        functions(bridge, 'static HANDLE ke_guest_event(uint32_t guest_va, int *type)\n{',
                  'static uint32_t kernel_set_event(uint32_t guest_va)\n{',
                  'static HANDLE ke_guest_event_prepare(uint32_t va, int *type)\n{',
                  'static uint32_t nv2a_rd(uint32_t off)\n{',
                  'static void nv2a_wr(uint32_t off, uint32_t v)\n{',
                  'static uint32_t nv2a_intr_summary(void)\n{',
                  'void xbox_Nv2aIntrUpdate(void)\n{',
                  'static void nv2a_latch(uint32_t off, uint32_t bits)\n{'),
        '#include "kernel/pc_frame_clock.h"',
        'static LONGLONG g_vblank_wait_deadline;',
        functions(bridge, 'static void kernel_vblank_tick(void)\n{'),
        bridge[bridge.index('#define PGRAPH_SWM_QUEUE'):bridge.index('#include "pc_display_service.inc"')],
        '#include "kernel/pc_display_service.inc"',
        '#include "kernel/pc_frame_dispatch.inc"',
        '#include "kernel/interrupt_service.inc"',
        functions(bridge, 'static int kernel_nv2a_deliver(void)\n{'),
    )) + '\n'


def test_display_clock_delivery_and_first_use(tmp_path):
    compiler = os.environ.get('CC') or ('clang' if os.name == 'nt' else 'cc')
    if not shutil.which(compiler):
        raise unittest.SkipTest('native compiler required')
    sdk = Path(os.environ.get('TOPSPIN_SDK_ROOT', ROOT/'vendor/xboxrecomp')).resolve()
    (tmp_path/'host_clock.h').write_text(kernel_units(sdk), encoding='utf-8')
    binary = tmp_path/('clock.exe' if os.name == 'nt' else 'clock')
    args = [compiler, '-std=gnu11', '-O2', '-pthread', '-I'+str(tmp_path),
            '-I'+str(sdk/'src'), '-I'+str(ROOT/'native-linux/src'),
            '-DTOPSPIN_DISPLAY_HANDLER=0x00110000u', '-DTOPSPIN_DISPLAY_ADDRESS=0x00100000u',
            str(ROOT/'tests/pc_display_clock.c'), str(ROOT/'native-linux/src/pc_frame_queue.c')]
    if os.name != 'nt':
        args.extend(['-D_GNU_SOURCE', '-ffunction-sections', '-fdata-sections',
                     str(sdk/'src/platform/win32_compat.c'),
                     str(sdk/'src/platform/scheduler_observer.c'),
                     '-Wl,--gc-sections', '-ldl', '-lm'])
    subprocess.run(args+['-o', str(binary)], cwd=tmp_path, check=True, timeout=60)
    env = dict(os.environ, RECOMP_TITLE_KEVENTS='1', RECOMP_VBLANK='1', RECOMP_VBLANK_HZ='60',
               TOPSPIN_NATIVE_VBLANK='1', TOPSPIN_NATIVE_SCANOUT='1',
               TOPSPIN_NATIVE_FRAME_REQUESTS='1')
    result = subprocess.run([str(binary)], cwd=tmp_path, capture_output=True, text=True,
                            timeout=15, env=env)
    assert result.returncode == 0, result.stdout+result.stderr
    assert 'PASS 24 direct wakes' in result.stdout
    assert 'PC frame requests delivered 1 directly' in result.stderr
