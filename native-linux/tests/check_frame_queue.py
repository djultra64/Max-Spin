#!/usr/bin/env python3
"""Compare the PC queue with the three translated functions using fixture memory.

This does not load or start a game image. The lifted code is private, read from
the user's generated files and compiled only in a temporary folder. djultra64.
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


def extract(path, profile):
    expected = {"sub_" + profile[key] for key in ("handler", "output", "palette")}
    functions = {}
    handlers = []
    for file in sorted(path.glob("recomp_0*.c")):
        source = file.read_text(encoding="utf-8")
        for name in expected:
            if "void " + name + "(void)\n{" not in source:
                continue
            match = re.search(r"^void " + name + r"\(void\)\n\{\n.*?^\}\n", source, re.M | re.S)
            if not match or name in functions:
                raise ValueError("Unexpected definition of " + name)
            functions[name] = match.group()
        calls = re.findall(r"PUSH32\(esp, 0x([A-F0-9]+)u\); RECOMP_ABI_CALL\(0x" +
                           profile["handler"] + r"u, sub_" + profile["handler"] + r"\);", source)
        handlers.extend(calls)
    if functions.keys() != expected or sorted(handlers) != sorted(profile["sites"]):
        raise ValueError(f"Unverified display functions or call sites in {path}: {handlers}")
    digest = hashlib.sha256(functions["sub_" + profile["handler"]].encode()).hexdigest()
    if digest != profile["source_sha256"]:
        raise ValueError("Unreviewed queue body in " + str(path))
    header = [
        "#define RECOMP_GENERATED_CODE",
        '#include "recomp_types.h"',
        "extern void *fixture_address(uint32_t va);",
        "#undef MEM32",
        "#undef MEM8",
        "#define MEM32(va) (*(volatile uint32_t *)fixture_address((uint32_t)(va)))",
        "#define MEM8(va) (*(volatile uint8_t *)fixture_address((uint32_t)(va)))",
    ]
    return "\n".join(header + ["void "+n+"(void);" for n in sorted(expected)] + list(functions.values()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generated", type=Path, default=ROOT/"src/recomp")
    parser.add_argument("--cc", default="clang" if os.name == "nt" else "cc")
    parser.add_argument("--image")
    args = parser.parse_args()
    profiles = json.loads((ROOT/"config/frame-queues.json").read_bytes())
    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp)
        for name in ([args.image] if args.image else profiles):
            profile = profiles[name]
            directory = args.generated / name
            source = root / "original.c"
            exe = root / (name + "-queue" + (".exe" if os.name == "nt" else ""))
            source.write_text(extract(directory, profile), encoding="utf-8")
            subprocess.run([args.cc, "-std=gnu11", "-pthread", "-O2",
                            "-DORIGINAL_QUEUE=sub_" + profile["handler"],
                            "-DCURRENT_VA=0x" + profile["current"] + "u",
                            "-I"+str(ROOT/"src"), "-I"+str(directory),
                            str(ROOT/"src/pc_frame_queue.c"), str(ROOT/"tests/frame_queue.c"),
                            str(source), "-o", str(exe)], check=True)
            print(name, end=" ", flush=True)
            subprocess.run([str(exe)], check=True, timeout=25,
                           env=dict(os.environ, TOPSPIN_NATIVE_SCANOUT="1"))


if __name__ == "__main__":
    main()
