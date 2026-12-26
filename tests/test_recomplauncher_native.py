"""Windows entry-point protocol with an inert helper, no game. djultra64."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

from check_native_mode_supervisor import build_fixture_launcher


@unittest.skipUnless(sys.platform == 'win32' and shutil.which('clang'), 'Windows Clang fixture')
class NativePreparation(unittest.TestCase):
    def test_windowless_setup_and_play_keep_arguments_and_exit_codes(self):
        with tempfile.TemporaryDirectory() as temporary:
            work = Path(temporary).resolve()
            launch, _ = build_fixture_launcher('clang', work)
            runtime = work/'portable-runtime/MaxSpin-Setup.exe'
            runtime.parent.mkdir()
            source = work/'helper.c'
            source.write_text(r'''
#include <windows.h>
#include <stdio.h>
int wmain(int argc, wchar_t **argv) {
    if (argc == 2 && !wcscmp(argv[1], L"--play"))
        return GetConsoleWindow() ? 92 : 38;
    if (argc != 3 || wcscmp(argv[1], L"--prepare") ||
        wcscmp(argv[2], L"--game=D:\\Mi carpeta\\Tenis \u00f1.iso")) return 91;
    Sleep(40);
    puts("progress 1 Already built");
    fputs("helper diagnostic\n", stderr);
    return 37;
}
''', encoding='ascii')
            subprocess.run(['clang', '-municode', str(source), '-o', str(runtime)], check=True)
            run = subprocess.run([str(launch), '--prepare', '--game=D:\\Mi carpeta\\Tenis ñ.iso'],
                                 env={**os.environ, 'RECOMPLAUNCHER': '1'},
                                 cwd=runtime.parent, capture_output=True, text=True, timeout=10)
            self.assertEqual(run.returncode, 37, run.stderr)
            self.assertEqual(run.stdout.strip(), 'progress 1 Already built')
            self.assertEqual(run.stderr.strip(), 'helper diagnostic')
            play = subprocess.run([str(launch), '--play'], env={**os.environ, 'RECOMPLAUNCHER': '1'},
                                  cwd=runtime.parent, capture_output=True, text=True, timeout=10)
            self.assertEqual(play.returncode, 38, play.stderr)
            self.assertFalse((work/'Cache').exists())
