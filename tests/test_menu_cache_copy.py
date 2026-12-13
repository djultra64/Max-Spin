"""CopyFileEx onto an existing music cache through the native file API. djultra64."""
import os
from pathlib import Path
import shutil
import subprocess
import sys

import pytest


ROOT = Path(__file__).resolve().parents[1]
WINDOWS = ROOT / 'windows/native'
VENDOR = ROOT / 'vendor/xboxrecomp'


def test_existing_cache_destination_reports_already_exists(tmp_path):
    windows = sys.platform == 'win32'
    compiler = shutil.which(os.environ.get('CC', 'clang' if windows else 'cc'))
    if compiler is None:
        pytest.skip('Native C compiler required for the file I/O fixture')

    configured_sdk = os.environ.get('TOPSPIN_SDK_ROOT')
    sdk = Path(configured_sdk).resolve() if configured_sdk else VENDOR
    executable = tmp_path / ('menu-cache-copy.exe' if windows else 'menu-cache-copy')
    fixture = ROOT / 'tests/menu_cache_copy_cpu.c'
    sources = [fixture, sdk / 'src/kernel/kernel_file.c']
    options = ['-std=c11', '-I', str(sdk / 'src')]
    if windows:
        options += ['-I', str(WINDOWS / 'runtime')]
        if configured_sdk:
            sources.append(WINDOWS / 'runtime/guest_turn_windows.c')
    else:
        options += ['-D_GNU_SOURCE', '-pthread', '-ffunction-sections', '-fdata-sections']
        sources.extend((sdk / 'src/kernel/kernel_path.c', sdk / 'src/platform/win32_compat.c'))

    link = [] if windows else ['-Wl,--gc-sections', '-Wl,--wrap=xbox_translate_path', '-lm', '-ldl']
    subprocess.run([
        compiler, *options, *map(str, sources), *link, '-o', str(executable),
    ], check=True, timeout=60)
    result = subprocess.run(
        [str(executable)], cwd=tmp_path, check=False, capture_output=True, text=True, timeout=15,
    )
    assert result.returncode == 0, result.stdout + result.stderr
