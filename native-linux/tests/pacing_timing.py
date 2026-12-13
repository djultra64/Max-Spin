"""Build and run the host pacing checks. No game, GPU or audio.

Usage: python native-linux/tests/pacing_timing.py  (CC selects the compiler)
On Windows the host timer check opens its own small minimized test window.
Own work: djultra64.
"""
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CHECKS = ("game_frame_wait", "host_timing", "pc_flip_wait", "pc_present_stats")
if os.name == "nt":
    CHECKS += ("pc_deadline_wait",)

compiler = os.environ.get("CC") or next(filter(None, map(shutil.which, ("cc", "gcc", "clang"))), None)
if not compiler:
    sys.exit("No C compiler found; set CC")
flags = ["-std=gnu11", "-D_GNU_SOURCE", "-O1", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT / "src")]
libraries = ["-luser32"] if os.name == "nt" else []
failed = []
with tempfile.TemporaryDirectory(prefix="pacing-timing-") as temporary:
    for name in CHECKS:
        binary = Path(temporary) / (name + (".exe" if os.name == "nt" else ""))
        extra = []
        if name == "pc_present_stats":
            extra = ["-I", str(ROOT.parent / "vendor/xboxrecomp/src/d3d")]
        if name == "pc_deadline_wait":
            extra = ["-I", str(ROOT.parent / "vendor/xboxrecomp/src/kernel")]
        if name == "pc_flip_wait":
            sdk = ROOT.parent / "vendor/xboxrecomp/src"
            extra = ["-I", str(sdk), "-I", str(sdk / "kernel"), "-Wno-comment",
                     str(sdk/"kernel/nv2a_flip.c")]
            if os.name == "nt":
                extra += ["-DGUEST_TURN_NO_WRAPPERS", "-include",
                          str(ROOT.parent/"windows/native/runtime/guest_turn_windows.h"),
                          "-lwinmm", "-lsynchronization"]
            else:
                extra += ["-pthread"]
        build = subprocess.run([compiler, *flags, str(ROOT / "tests" / f"{name}.c"),
                                *extra, "-o", str(binary), *libraries])
        if build.returncode or subprocess.run([str(binary)], timeout=60).returncode:
            failed.append(name)
if failed:
    sys.exit("FAILED: " + ", ".join(failed))
print(f"All {len(CHECKS)} pacing checks passed with {Path(compiler).name}")
