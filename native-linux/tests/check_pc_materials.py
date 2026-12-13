"""Compare fresh Vulkan processes, including their complete material snapshots.

No game or display is started. Times are host times for synthetic work only.
Own work by djultra64.
"""
import argparse
import hashlib
import os
from pathlib import Path
import re
import statistics
import subprocess
import sys
import tempfile

# Also find the sibling helper under python -I / -P.
sys.path.insert(0, str(Path(__file__).resolve().parent))
try:
    from gpu_evidence import hardware
finally:
    sys.path.pop(0)


def run(probe, work, reference):
    path = work / ("translated" if reference else "native")
    path.mkdir()
    pixels = path / "image.rgba"
    flag = "--materials-reference" if reference else "--materials"
    env = os.environ.copy()
    for name in ("RECOMP_COMBINER_DUMP", "RECOMP_SHADER_CACHE", "RECOMP_FLIP_HZ"):
        env.pop(name, None)
    result = subprocess.run([probe, flag, pixels], cwd=path, env=env, timeout=120,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    text = result.stdout.decode(errors="replace")
    print(text, end="", flush=True)
    if result.returncode:
        raise RuntimeError(f"Vulkan probe failed ({flag}, exit {result.returncode})")
    hardware(flag, text)
    frames = re.search(r"Material frames=(\d+) generated=(\d+)", text)
    state = re.search(r"Material state=([0-9a-f]+) mutations=(\d+) rejected=(\d+)", text)
    times = re.search(r"Material bindings_ns=(\d+) draw_read_ns=(\d+)", text)
    if not frames or tuple(map(int, frames.groups())) != (27, 9 if reference else 0):
        raise RuntimeError(f"unexpected number of frames or runtime translations ({flag})")
    if not state or not times or state[2] != state[3] or int(state[2]) != 3584:
        raise RuntimeError(f"missing or incomplete material controls ({flag})")
    data = pixels.read_bytes()
    if len(data) != 27 * 64 * 32 * 4:
        raise RuntimeError("truncated RGBA sequence")
    print(f"{flag} sha256={hashlib.sha256(data).hexdigest()}", flush=True)
    return data, state[1], int(times[1]), int(times[2])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("probe", type=Path, help="path to topspin_vulkan_pc_draw")
    parser.add_argument("--pairs", type=int, default=1)
    args = parser.parse_args()
    if not 1 <= args.pairs <= 100:
        parser.error("expected 1 to 100 pairs")
    probe = args.probe.resolve(strict=True)
    times = {True: [], False: []}
    for i in range(args.pairs):
        with tempfile.TemporaryDirectory(prefix="maxspin-materials-") as directory:
            order = (False, True) if i % 2 else (True, False)
            pair = {mode: run(probe, Path(directory), mode) for mode in order}
        if pair[False][1] != pair[True][1]:
            raise RuntimeError("full material state differs after deferred expansion")
        if pair[False][0] != pair[True][0]:
            first = next(j for j, (a, b) in enumerate(zip(pair[False][0], pair[True][0])) if a != b)
            frame, offset = divmod(first, 64 * 32 * 4)
            raise RuntimeError(f"first different byte in material {frame // 3}, pass {frame % 3}, byte {offset}")
        for mode, sample in pair.items():
            times[mode].append(sample[2:])
    for mode, rows in times.items():
        label = "reference" if mode else "native"
        binding, frames = (statistics.median(values) / 1_000_000 for values in zip(*rows))
        print(f"Median {label} bindings_ms={binding:.3f} draw_and_read_ms={frames:.3f}")
    print(f"PASS {args.pairs} pairs, 27 identical frames per pair, matching state and controls")


if __name__ == "__main__":
    main()
