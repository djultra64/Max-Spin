"""Compositor timeout regression; real owner/IPC, no window or game. djultra64."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


@unittest.skipIf(sys.platform == 'win32', 'POSIX X11 owner; Windows uses its native owner')
class FullscreenStartup(unittest.TestCase):
    def test_sync_timeout_does_not_reject_a_valid_native_window(self):
        candidates = [Path(os.environ.get('TOPSPIN_SDL_HEADERS', '/usr/include')),
                      ROOT / 'deps/SDL/include', ROOT.parents[1] / 'deps/SDL/include']
        headers = next((p for p in candidates if (p / 'SDL3/SDL.h').is_file()), None)
        if headers is None:
            self.skipTest('SDL3 development headers required for native owner CPU fixture')
        with tempfile.TemporaryDirectory() as temporary:
            binary = Path(temporary) / 'fullscreen-startup'
            subprocess.run(['cc', '-D_GNU_SOURCE', '-std=c11', '-Wall', '-Wextra', '-Werror',
                            '-ffunction-sections', '-fdata-sections', '-I' + str(headers),
                            '-I' + str(ROOT / 'native-linux/src'),
                            str(ROOT / 'tests/window_fullscreen_startup.c'),
                            str(ROOT / 'native-linux/src/window_host.c'),
                            '-Wl,--gc-sections', '-o', str(binary)], check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
