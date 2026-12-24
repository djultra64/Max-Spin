"""Check the Vulkan image and reported render path without starting a game. djultra64."""
import argparse
import os
import struct
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

# Also find the sibling helper under python -I / -P.
sys.path.insert(0, str(Path(__file__).resolve().parent))
try:
    from gpu_evidence import hardware
finally:
    sys.path.pop(0)


def check(binary, name, expected):
    with TemporaryDirectory(prefix="raster-") as directory:
        env = os.environ.copy()
        if name == "native-canvas":
            env.update(MAXSPIN_VERIFY_CAPTURE="1", TOPSPIN_CAPTURE_FRAMES="2",
                       TOPSPIN_CAPTURE_PREFIX="screen", TOPSPIN_BLACK_WATCH_PREFIX="watch",
                       TOPSPIN_BLACK_WATCH_START="0", TOPSPIN_BLACK_WATCH_END="1")
        result = subprocess.run([binary, name], cwd=directory, capture_output=True,
                                text=True, errors="replace", timeout=90, env=env)
        if name == "native-canvas" and not result.returncode:
            for path, bgra in (
                ("screen-frame00000002.bmp", b"\xff\0\0\xff"),
                ("watch-before-100-ns-f2.bmp", b"\xff\0\0\xff"),
                ("watch-dark-200-ns-f3.bmp", b"\0\0\0\xff"),
                ("watch-after-300-ns-f4.bmp", b"\0\0\xff\xff"),
            ):
                image = Path(directory)/path
                if not image.is_file():
                    raise SystemExit(f"Missing {path}\n{result.stderr}")
                data = image.read_bytes()
                if (data[:2] != b"BM" or struct.unpack_from("<ii", data, 18) != (2560, -1440)
                        or data[54:] != bgra * (2560 * 1440)):
                    raise SystemExit(f"Unexpected frame in {path}")
    actual = [line.split("[RASTER] ", 1)[1].strip()
              for line in result.stderr.splitlines() if "[RASTER] " in line]
    if result.returncode or len(actual) != len(expected) or any(
            token not in line for line, token in zip(actual, expected)):
        raise SystemExit(f"{name} exit={result.returncode}\n{result.stdout}{result.stderr}\n"
                         f"Expected changes {expected!r}, got {actual!r}")
    print(hardware(name, result.stdout + result.stderr)[0])
    print(f"PASS {name} ({len(actual)} unique transitions)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("--wsi", action="store_true", help="include hidden SDL window cases")
    args = parser.parse_args()
    binary = args.binary.resolve(strict=True)
    for aa, resolutions in (("guest", (720, 900, 1080, 1440, 1800, 2160)),
                            ("ssaa", (720, 900, 1080, 1440, 1800, 2160))):
        for height in resolutions:
            h = height * (2 if aa == "ssaa" else 1)
            w = h * 16 // 9
            scene = f"source=target logical=1280x720 raster={w}x{h} canvas={w}x{h}"
            check(binary, f"{aa}{height}", [
                scene,
                f"source=target logical=640x480 raster={w}x{h} canvas={w}x{h}",
                f"source=target logical=1280x720 raster={w*2}x{h} canvas={w}x{h}",
                scene,
            ])
    check(binary, "fractional-clip", ["logical=362x160 raster=453x200 canvas=1600x900"])
    check(binary, "native-canvas", [
        "source=main logical=1280x720 raster=2560x1440 canvas=2560x1440",
        "source=target logical=128x64 raster=256x128 canvas=2560x1440",
    ])
    if args.wsi:
        for name, w, h in (("limit-width", 1920, 1080), ("limit-ssaa", 1920, 1080),
                            ("limit-height", 1600, 900), ("limit-same", 3840, 2160),
                            ("limit-budget", 1920, 1080)):
            check(binary, name, [
                f"source=target logical=1280x720 raster={2*w}x{h} canvas={w}x{h}",
            ])
        check(binary, "limit-unsupported", [])
        check(binary, "limit-minimum", [])
        check(binary, "window-fit", ["window=321x300 viewport=321x181+0+59"])
        check(binary, "window-tiny", ["window=1x91 viewport=1x1+0+45"])
        check(binary, "window-4x3", ["logical=640x480 raster=1280x720 canvas=1280x720 window=320x240"])
        check(binary, "window-ssaa", ["raster=2560x1440 canvas=2560x1440 window=1280x720 viewport=1280x720+0+0"])
        check(binary, "window-changes", [
            "window=320x180", "window=480x270", "window=321x300", "window=2560x1440", "window=640x360",
        ])
        check(binary, "window-init-loss", [])
        check(binary, "window-host-wait", ["window=320x180"])


if __name__ == "__main__":
    main()
