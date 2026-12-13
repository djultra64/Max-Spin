"""Shared worker startup policy. No actual window or original title. djultra64."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class WindowCanvas(unittest.TestCase):
    def test_first_frame_and_client_sizes(self):
        cc = os.environ.get("CC") or shutil.which("cc") or shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("Requires a C compiler")
        with tempfile.TemporaryDirectory() as directory:
            probe = Path(directory) / ("startup.exe" if os.name == "nt" else "startup")
            subprocess.run([cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-I", str(ROOT / "native-linux/src"),
                            "-I", str(ROOT / "vendor/xboxrecomp/src/d3d"),
                            str(ROOT / "tests/window_canvas.c"), "-o", str(probe)], check=True)
            subprocess.run([str(probe)], check=True, timeout=10)
