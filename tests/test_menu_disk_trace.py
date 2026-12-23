"""Check the Menu Disk linker wrapper with synthetic guest state. djultra64."""
import os
from pathlib import Path
import shutil
import subprocess
import sys

import pytest


ROOT = Path(__file__).resolve().parents[1]
ABC_SHA256 = 'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad'


def test_menu_disk_trace_preserves_original_call(tmp_path):
    windows = sys.platform == 'win32'
    compiler = shutil.which(os.environ.get('CC', 'clang' if windows else 'cc'))
    if compiler is None:
        pytest.skip('Native C compiler required for the Menu Disk fixture')

    source = ROOT / 'native-linux/src'
    executable = tmp_path / ('menu-disk-trace.exe' if windows else 'menu-disk-trace')
    subprocess.run([
        compiler, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
        '-I', str(source), '-DTOPSPIN_MENU_XBE_SHA256="' + ABC_SHA256 + '"',
        str(ROOT / 'tests/menu_disk_trace_cpu.c'),
        str(ROOT / 'tests/menu_disk_trace_guest.c'),
        str(source / 'menu_disk_trace.c'),
        '-Wl,--wrap=sub_0001DBC0', '-lm', '-o', str(executable),
    ], check=True, timeout=45)
    result = subprocess.run(
        [str(executable)], cwd=tmp_path, check=False, capture_output=True, text=True, timeout=10,
    )
    assert result.returncode == 0, result.stderr
    last = '; last failed or empty read: '
    read = last + 'error=5 offset=2048 wanted=512 file=TEST.DAT'
    assert result.stderr.splitlines() == [
        '[MENU-DISK] caller_return=0x000f9cef code=2 attempts=4: a stream read failed' + last + 'none',
        '[MENU-DISK] caller_return=0x00097fcb code=4 attempts=-1: a copy to the cache failed' + read,
        '[MENU-DISK] caller_return=0x0009a10e code=5 attempts=8: a data file read failed' + read,
        '[MENU-DISK] caller_return=0x000f775b code=7 attempts=2147483647: a file is missing' + read,
    ]
