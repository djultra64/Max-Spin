"""Exercise the event adapter with synthetic kernel calls. Own work: djultra64."""
import os
from pathlib import Path
import shutil
import subprocess

import pytest


BRIDGE = Path(__file__).resolve().parents[1] / 'vendor/xboxrecomp/src/kernel/kernel_bridge.c'


def test_menu_event_successes_obey_diagnostic_budget_and_errors_always_survive(tmp_path):
    compiler = shutil.which(os.environ.get('CC', 'clang' if os.name == 'nt' else 'cc'))
    if not compiler:
        pytest.skip('C compiler required')
    source = BRIDGE.read_text(encoding='utf-8')
    # Keep the actual logging policy and guest adapter. Replace only the OS
    # event allocator and the four register arguments.
    budget = source[source.index('static long kernel_log_budget(void)'):source.index('/* Read Xbox stack arg')]
    start = source.index('static void bridge_create_unnamed_event(void)')
    event = source[start:source.index('\n}', start) + 2]
    unit = tmp_path / 'events.c'
    unit.write_text(r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef void *HANDLE;
typedef int32_t NTSTATUS;
static uint32_t g_eax, stored;
static long long g_kernel_call_count;
static int fail;
static const uint32_t args[] = { 42, 0, 1, 0 };
#define STACK_ARG(i) args[i]
#define XBOX_TO_NATIVE(ptr) ((void *)(uintptr_t)(ptr))
static void bridge_write_handle(uint32_t address, HANDLE h) {
    if (address != 42) abort();
    stored = (uint32_t)(uintptr_t)h;
}
static NTSTATUS xbox_NtCreateEvent(HANDLE *out, void *obj, uint32_t type, uint32_t init) {
    if (obj || type!=1 || init) abort();
    *out = fail ? NULL : (HANDLE)(uintptr_t)99;
    return fail ? (NTSTATUS)0xC000009Au : 0;
}
''' + budget + event + r'''
int main(void) {
    if (kernel_log_budget() < 0) return 2;
    for (g_kernel_call_count = 1; g_kernel_call_count <= 14700; ++g_kernel_call_count) {
        bridge_create_unnamed_event();
        if (stored != 99 || g_eax) return 1;
    }
    fail = 1;
    bridge_create_unnamed_event();
    return stored || g_eax != 0xC000009Au;
}
''', encoding='utf-8')
    binary = tmp_path / ('events.exe' if os.name == 'nt' else 'events')
    subprocess.run([compiler, '-std=c11', '-Wall', '-Wextra', '-Werror', unit, '-o', binary], check=True)
    for quiet, limit, successes in (('1', None, 0), ('0', None, 200), ('1', '2', 2), ('0', '0', 0)):
        env = dict(os.environ, RECOMP_RUNTIME_QUIET=quiet)
        env.pop('RECOMP_KERNEL_LOG_BUDGET', None)
        if limit is not None:
            env['RECOMP_KERNEL_LOG_BUDGET'] = limit
        result = subprocess.run([binary], capture_output=True, check=True, env=env)
        assert result.stderr.count(b'NtCreateEvent:') == successes + 1
        assert result.stderr.count(b'0xC000009A') == 1
