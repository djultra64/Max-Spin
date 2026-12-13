"""Music stream ABI and PC file tests with disposable data only. djultra64."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import zlib

import pytest

ROOT = Path(__file__).resolve().parents[1]
NATIVE = ROOT / "native-linux"
BANKS = ("Music Menu.xwb", "Music WorldMap.xwb", "MusicOnLine-Win.xwb",
         "Music Salon.xwb", "MusicPlyrCreate.xwb")


def compiler():
    cc = shutil.which(os.environ.get("CC", "clang" if os.name == "nt" else "cc"))
    if not cc:
        pytest.skip("native compiler required")
    return cc


def test_exact_music_calls():
    modes = json.loads((NATIVE / "config/images.json").read_bytes())
    profiles = json.loads((NATIVE / "config/music-streams.json").read_bytes())
    assert profiles.keys() == set(modes) - {"boot", "stop"}
    command = [sys.executable, NATIVE / "tests/check_pc_music.py", "--cc", compiler()]
    subprocess.run(command, check=True, timeout=120)
    if path := os.getenv("TOPSPIN_INPUT_GENERATED"):
        subprocess.run(command + ["--generated", path], check=True, timeout=180)


def check_files(tmp_path, real=None):
    sdk = Path(os.getenv("TOPSPIN_SDK_ROOT", ROOT / "vendor/xboxrecomp")).resolve()
    exe = tmp_path / ("sound.exe" if os.name == "nt" else "sound")
    sources = [ROOT / "tests/pc_music_files.c", sdk / "src/kernel/kernel_file.c",
               sdk / "src/kernel/kernel_path.c"]
    flags = ["-std=c11", "-I", sdk / "src"]
    if os.name == "nt":
        win = ROOT / "windows/native/runtime"
        flags += ["-I", win]
        if "TOPSPIN_SDK_ROOT" in os.environ:
            sources.append(win / "guest_turn_windows.c")
        libs = ["-lshell32"]
    else:
        flags += ["-D_GNU_SOURCE", "-pthread", "-ffunction-sections", "-fdata-sections"]
        sources.append(sdk / "src/platform/win32_compat.c")
        libs = ["-Wl,--gc-sections", "-lm", "-ldl"]
    # The MinGW linker accepts fewer characters in output paths than Win32.
    # Keep its command line independent of the runtime directory under test.
    subprocess.run([compiler(), *flags, *sources, *libs, "-o", exe.name],
                   cwd=tmp_path, check=True, timeout=90)
    tmp_path = tmp_path / "Instalación de prueba ñ"
    tmp_path.mkdir()
    data = tmp_path / "game/Media/Sounds/Data"
    cache = tmp_path / "state/Cache"
    for d in data, cache:
        d.mkdir(parents=True)
    for i, name in enumerate(BANKS):
        if real is not None:
            shutil.copyfile(real / name, data / name)
        else:
            (data / name).write_bytes(bytes((j + i) & 255 for j in range(70321 + i)))
        old = cache / f"{zlib.crc32(name.encode('ascii'))}.xwb"
        old.write_bytes(b"stale partial bank")
        old.with_suffix(".xwb.sig").write_bytes(b"old signature")

    def watched():
        return {p: hashlib.sha256(p.read_bytes()).digest() for d in (data, cache)
                for p in d.rglob("*") if p.is_file()}

    before = watched()
    result = subprocess.run([exe], cwd=tmp_path, timeout=60, capture_output=True, text=True)
    assert not result.returncode, result.stdout + result.stderr
    assert result.stdout.count("PASS ") == 2 * len(BANKS)
    assert watched() == before
    print(result.stdout)


def test_disk_and_cache_paths(tmp_path):
    check_files(tmp_path)


@pytest.mark.skipif(not os.getenv("TOPSPIN_MUSIC_DIR"), reason="private USA bank directory required")
def test_installed_music_streams(tmp_path):
    check_files(tmp_path, Path(os.environ["TOPSPIN_MUSIC_DIR"]))
