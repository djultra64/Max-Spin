"""Check the PC executor / clock hand-off at each publication point. djultra64."""
import os
from pathlib import Path
import shutil
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]


def test_graphics_notifications(tmp_path):
    cc = os.environ.get("CC", "clang" if os.name == "nt" else "cc")
    if not shutil.which(cc):
        pytest.skip("native compiler required")
    sdk = Path(os.getenv("TOPSPIN_SDK_ROOT", ROOT / "vendor/xboxrecomp")).resolve()
    bridge = (sdk / "src/kernel/kernel_bridge.c").read_text(encoding="utf-8")
    start = bridge.index("static int kernel_nv2a_swm_waiting(void)\n{")
    kernel = "\n".join((
        bridge[bridge.index("#define XBOX_NV2A_REG_BASE"):bridge.index("#define NV2A_VECTOR")],
        bridge[bridge.index("#define PGRAPH_SWM_QUEUE"):bridge.index('#include "pc_display_service.inc"')],
        bridge[start:bridge.index("\n}", start) + 2],
    ))
    (tmp_path / "notifications.h").write_text(kernel, encoding="utf-8")
    exe = tmp_path / ("notifications.exe" if os.name == "nt" else "notifications")
    subprocess.run([cc, "-std=gnu11", "-O2", "-pthread", "-I", sdk / "src",
                    "-I", tmp_path, ROOT / "tests/graphics_notifications.c",
                    "-o", exe], check=True, timeout=60)
    subprocess.run([exe], check=True, timeout=45)
