"""Test the disk routing used on the first launch and on restart. djultra64."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class TitleRoots(unittest.TestCase):
    def test_bare_title_and_user_directories_never_map_to_the_disc(self):
        cc = shutil.which(os.environ.get("CC", "clang" if os.name == "nt" else "cc"))
        if not cc:
            self.skipTest("A native C compiler is required")
        sdk = ROOT / "vendor/xboxrecomp/src"
        with tempfile.TemporaryDirectory() as d:
            base = Path(d)
            (base / "disc").mkdir()
            (base / "saves").mkdir()
            exe = base / ("roots.exe" if os.name == "nt" else "roots")
            cmd = [cc, "-std=gnu11", "-O2", "-ffunction-sections", "-fdata-sections",
                   "-Wl,--gc-sections", "-I", str(sdk), "-I", str(sdk / "kernel"),
                   str(ROOT / "native-linux/tests/title_roots.c"),
                   str(sdk / "kernel/kernel_path.c"), "-o", str(exe)]
            if os.name == "nt":
                cmd.extend(["-DWIN32_LEAN_AND_MEAN", "-DNOMINMAX", "-lshell32"])
            else:
                cmd += [str(sdk / "platform/win32_compat.c"), "-pthread"]
            subprocess.run(cmd, cwd=d, check=True)
            result = subprocess.run([exe], cwd=d, capture_output=True, text=True, timeout=20)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(list((base / "disc").iterdir()), [])
            for sub in ("TitleData", "UserData"):
                self.assertTrue((base / "saves" / sub).is_dir())
