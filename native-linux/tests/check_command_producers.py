#!/usr/bin/env python3
"""Compare isolated USA submissions and the configured PC producers. djultra64.

No executable from the game is started. Only the three reviewed routines per
image are compiled with synthetic registers, memory, queue and busy response.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
KERNEL = ROOT.parent / "vendor/xboxrecomp/src/kernel"
ROLES = ("flush", "submit", "drain")


def routines(text, profile):
    result = []
    for key in ROLES:
        matches = re.findall(r"^void sub_" + profile[key] + r"\(void\)\n\{\n.*?^}\n",
                             text, re.M | re.S)
        if len(matches) != 1:
            raise ValueError(f"Expected one {key} body")
        result.append(matches[0])
    return result


def select(directory, profile):
    entry = f"void sub_{profile['flush']}(void)\n{{".encode()
    candidates = [p for p in directory.glob("recomp_0*.c")
                  if entry in p.read_bytes().replace(b"\r\n", b"\n")]
    if len(candidates) != 1:
        raise ValueError(f"Expected one source for {directory.name}")
    return candidates[0]


def extract(path, profile, transformed):
    original = routines(path.read_text(encoding="utf-8"), profile)
    digest = hashlib.sha256("".join(original).encode()).hexdigest()
    if digest != profile["sha256"]:
        raise ValueError("Unreviewed producer")
    target = routines(transformed.read_text(encoding="utf-8"), profile)
    (device,) = re.findall(r"eax = MEM32\((0x[0-9A-F]+)\);", original[0])
    (_, busy) = re.findall(r"eax = MEM32\((0x[0-9A-F]+)\);", original[1])
    (dummy,) = re.findall(r"ecx = (0x[0-9A-F]+);", original[1])
    tagged = int("topspin_pb_lineage_put_store" in original[1])
    defs = (f"#define DEVICE_PTR {device}u\n#define BUSY_PTR {busy}u\n"
            f"#define DUMMY_PTR {dummy}u\n#define TAGGED {tagged}\n")
    for group, bodies in [("original", original), ("native", target)]:
        for key, body in zip(ROLES, bodies):
            defs += body.replace("sub_"+profile[key], group+"_"+key, 1)
    return defs


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--generated", type=Path, required=True)
    parser.add_argument("--cc", default=os.environ.get("CC", "cc"))
    parser.add_argument("--reference-only", action="store_true",
                        help="use the original twice, the fast-path check must fail")
    parser.add_argument("--image")
    args = parser.parse_args()
    profiles = json.loads((ROOT / "config/command-producers.json").read_bytes())
    if args.image:
        profiles = {args.image: profiles[args.image]}
    with tempfile.TemporaryDirectory(prefix="submit-") as tmp:
        root = Path(tmp)
        # Use the actual CMake transformation, including its digest check.
        script = root / "transform.cmake"
        script.write_text('cmake_minimum_required(VERSION 3.20)\n'
                          'include("' + (ROOT/"cmake/CommandProducers.cmake").as_posix() + '")\n'
                          'topspin_command_producers("\x24{image}" inputs)\n'
                          'file(WRITE "output.txt" "\x24{inputs}")\n', encoding="utf-8")
        for image, profile in profiles.items():
            path = select(args.generated.resolve()/image, profile)
            target = path
            if not args.reference_only:
                subprocess.run(["cmake", "-Dimage="+image, "-Dinputs="+path.as_posix(),
                                "-P", str(script)], check=True, cwd=root)
                target = Path((root/"output.txt").read_text(encoding="utf-8"))
            (root/"producers.inc").write_text(extract(path, profile, target), encoding="utf-8")
            exe = root/(image + (".exe" if os.name == "nt" else ""))
            sources = [str(ROOT/"tests/command_producer.c")]
            if args.reference_only:
                sources.append("-DREFERENCE_ONLY=1")
            else:
                sources.append(str(KERNEL/"pc_commands.c"))
            if os.name == "nt":
                sources.append("-lsynchronization")
            subprocess.run([args.cc, "-std=gnu11", "-O2", "-I"+str(root), "-I"+str(KERNEL),
                            *sources, "-o", str(exe)], check=True)
            print(image, end=" ", flush=True)
            subprocess.run([str(exe)], check=True, timeout=20,
                           env=dict(os.environ, TOPSPIN_NATIVE_SUBMIT="1"))


if __name__ == "__main__":
    main()
