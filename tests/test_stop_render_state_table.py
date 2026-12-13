"""Stop's biased render-state table must be recompiled in full. djultra64.

The call at 0x52E62 is ``call dword ptr [esi*4 + 0x5DEC8]`` for esi >= 0x88, so
the live entries begin at 0x5E0E8, inside the D3D code section. Two of them,
0x53600 and 0x54460, start right after a ``ret 4`` that ends on a 16-byte
boundary: no padding, no prologue and no reference the detector reads. Only
config/stop-seeds.json turns them into functions.
"""
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys

import pytest

pytest.importorskip("capstone")

ROOT = Path(__file__).resolve().parents[1]
SDK = Path(os.environ.get("TOPSPIN_SDK_ROOT", ROOT / "vendor/xboxrecomp")).resolve()
CONFIG = ROOT / "native-linux/config"
SEEDS = CONFIG / "stop-seeds.json"
IMAGE = "TopSpin(Stop).xbe"
TABLE_BASE = 0x5DEC8
INDICES = range(0x88, 0xA6)  # 30 entries; the next word is float data
# table index -> (preceding function, seeded target)
SEEDED = {0x89: (0x53580, 0x53600), 0x9E: (0x54410, 0x54460)}


def detect(xbe, work, seeds=None):
    """Run the two SDK stages the pipeline uses to decide function starts."""
    work.mkdir()
    env = dict(os.environ, PYTHONDONTWRITEBYTECODE="1", PYTHONUTF8="1")

    def run(*arguments):
        result = subprocess.run([sys.executable, "-m", *map(str, arguments)], cwd=SDK,
                                env=env, capture_output=True, text=True,
                                encoding="utf-8", errors="replace", timeout=600)
        assert result.returncode == 0, result.stdout + result.stderr

    run("tools.xbe_parser", xbe, "--json", work / "xbe.json")
    options = ["tools.disasm", xbe, "--analysis-json", work / "xbe.json",
               "-o", work / "disasm", "--force"]
    if seeds:
        options += ["--seed-functions", seeds]
    run(*options)
    rows = json.loads((work / "disasm/functions.json").read_text(encoding="utf-8"))
    return {int(row["start"], 16): int(row["end"], 16) for row in rows}


def synthetic_stop_shape():
    """Original x86 laid out like the failing part of Stop; no game bytes."""
    base, text_va, d3d_va, d3d_end = 0x10000, 0x11000, 0x52E00, 0x5E170
    text = b"\xc3".ljust(16, b"\xcc")
    d3d = bytearray(b"\xcc" * (d3d_end - d3d_va))

    def put(va, code):
        d3d[va - d3d_va:va - d3d_va + len(code)] = code

    def frameless(size):
        # mov eax, [esp+4]; nop...; ret 4
        return b"\x8b\x44\x24\x04".ljust(size - 3, b"\x90") + b"\xc2\x04\x00"

    put(0x52E10, bytes.fromhex(
        "56"              # push esi
        "8b742408"        # mov esi, [esp+8]
        "81fe88000000"    # cmp esi, 0x88
        "7c10"            # jl low
        "8b54240c"        # mov edx, [esp+0xc]
        "52"              # push edx
        "ff14b5") + struct.pack("<I", TABLE_BASE) + bytes.fromhex(  # call [esi*4+base]
        "5e"              # pop esi
        "c20800"          # ret 8
        "5e"              # low: pop esi
        "c20800"))        # ret 8
    put(0x53580, frameless(0x80))  # ends exactly at 0x53600
    put(0x53600, frameless(7))
    put(0x54410, frameless(0x50))  # ends exactly at 0x54460
    put(0x54460, frameless(7))

    entries = [0x53580] * len(INDICES)
    for index, (preceding, target) in SEEDED.items():
        entries[index - INDICES[0]] = target
    entries[0x99 - INDICES[0]] = 0x54410
    put(TABLE_BASE + 4 * INDICES[0], struct.pack("<%dIf" % len(entries), *entries, -8.0))

    header = bytearray(0x1000)
    header[:4] = b"XBEH"
    struct.pack_into("<9I", header, 0x104, base, len(header), d3d_end - base, 0x178, 0,
                     base + 0x300, 2, base + 0x200, 0)
    struct.pack_into("<I", header, 0x128, text_va ^ 0xA8FC57AB)
    struct.pack_into("<I", header, 0x158, (base + 0x800) ^ 0x5B6D40B6)
    # flags, VA, virtual size, raw offset, raw size, name address
    struct.pack_into("<6I", header, 0x200, 0x16, text_va, len(text), 0x1000,
                     len(text), base + 0x280)
    struct.pack_into("<6I", header, 0x238, 0x07, d3d_va, len(d3d), 0x2000,
                     len(d3d), base + 0x288)
    header[0x280:0x286] = b".text\0"
    header[0x288:0x28C] = b"D3D\0"
    struct.pack_into("<I", header, 0x300, 0x1D0)
    return bytes(header) + text.ljust(0x1000, b"\0") + bytes(d3d)


def read_words(image, va, count):
    base = struct.unpack_from("<I", image, 0x104)[0]
    sections, headers = struct.unpack_from("<2I", image, 0x11C)
    for number in range(sections):
        _, start, _, raw, size, _ = struct.unpack_from(
            "<6I", image, headers - base + 56 * number)
        if start <= va < start + size:
            return struct.unpack_from("<%dI" % count, image, raw + va - start)
    raise AssertionError(f"0x{va:X} is not in a section")


def test_seeds_recover_the_table_targets_the_detector_cannot(tmp_path):
    xbe = tmp_path / "synthetic-stop.xbe"
    xbe.write_bytes(synthetic_stop_shape())

    # Control: the shape is invisible on its own, so the seeds are what is tested.
    unaided = detect(xbe, tmp_path / "unaided")
    for preceding, target in SEEDED.values():
        assert preceding in unaided
        assert target not in unaided

    seeded = detect(xbe, tmp_path / "seeded", SEEDS)
    for preceding, target in SEEDED.values():
        assert target in seeded, f"stop-seeds.json no longer recovers 0x{target:05X}"
        assert seeded[preceding] == target, "preceding function must end where the seed starts"


def test_every_entry_of_the_private_stop_table_is_recompiled(tmp_path):
    xbe = Path(os.environ.get("TOPSPIN_STOP_XBE", ROOT / "assets" / IMAGE))
    if not xbe.is_file():
        pytest.skip("private Stop XBE not available; set TOPSPIN_STOP_XBE")
    image = xbe.read_bytes()
    admitted = json.loads((CONFIG / "original-images.json").read_text())[IMAGE]
    if hashlib.sha256(image).hexdigest() != admitted:
        pytest.skip("Stop XBE is not the admitted image")

    *table, following = read_words(image, TABLE_BASE + 4 * INDICES[0], len(INDICES) + 1)
    assert following == 0xC1000000, "expected -8.0f data right after the table"
    for index, (_, target) in SEEDED.items():
        assert table[index - INDICES[0]] == target

    functions = detect(xbe, tmp_path / "stop", SEEDS)
    missing = [f"0x{index:02X} -> 0x{target:05X}"
               for index, target in zip(INDICES, table) if target not in functions]
    assert not missing
    for preceding, target in SEEDED.values():
        assert functions[preceding] == target
