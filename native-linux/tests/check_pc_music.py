"""Check each known music stream call in isolation using synthetic memory.

The private option reads one translated function per image. No title is
loaded, linked or run. File system and sound engine calls are test doubles.
Own work by djultra64.
"""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def caller(directory, profile, temp):
    name = "sub_" + profile["caller"]
    pattern = re.compile(r"void " + name + r"\(void\)\n\{.*?\n\}\n", re.S)
    target = "void sub_" + profile["copy"] + "(void)\n{"
    function = source_path = copy_path = None
    for path in directory.glob("recomp_0*.c"):
        data = path.read_text(encoding="utf-8")
        if target in data:
            if copy_path:
                raise ValueError(f"duplicate definition in {directory}")
            copy_path = path
        if match := pattern.search(data):
            if source_path:
                raise ValueError(f"duplicate caller in {directory}")
            function = match[0]
            source_path = path
    if not source_path or not copy_path or source_path == copy_path:
        raise ValueError(f"unverified link boundary in {directory}")
    calls = re.findall(r"PUSH32\(esp, 0x([A-F0-9]+)u\); RECOMP_ABI_CALL\(0x([A-F0-9]+)u", function)
    if len(calls) != 21 or calls[8] != (profile["site"], profile["copy"]):
        raise ValueError(f"unknown caller in {directory}")
    roles = ("NAME", "PROBE", "CLOSE", "NAME", "CRC", "FORMAT", "BASE", "FORMAT",
             "COPY", "OPEN", "STREAM")
    helpers = dict(zip(roles, (target for _, target in calls)))
    if len(set(helpers.values())) != len(helpers) or any(
            helpers[role] != addr for role, (_, addr) in zip(roles, calls)):
        raise ValueError("unrecognized helper layout")
    pointer = re.findall(r"\w+ = MEM32\(0x([A-F0-9]+)\);", function)
    if not pointer or len(set(pointer)) != 1:
        raise ValueError("unrecognized XACT object")
    (temp / "music_roles.h").write_text(
        "#define ENGINE_VA 0x" + pointer[0] + "u\n" +
        "".join(f"#define ROLE_{role} 0x{target}u\n" for role, target in helpers.items()),
        encoding="utf-8")
    path = temp / "caller.c"
    path.write_text("\n".join([
        "#define RECOMP_GENERATED_CODE", '#include "recomp_types.h"', "#include <stdlib.h>",
        "extern void *fixture_address(uint32_t va);", "extern void stream_call(uint32_t);",
        "#undef MEM32", "#undef MEM8",
        "#define MEM32(va) (*(volatile uint32_t *)fixture_address((uint32_t)(va)))",
        "#define MEM8(va) (*(volatile uint8_t *)fixture_address((uint32_t)(va)))",
        "#undef RECOMP_ABI_CALL", "#define RECOMP_ABI_CALL(va,fn) stream_call(va)",
        "#undef RECOMP_ICALL_SAFE_AT", "#define RECOMP_ICALL_SAFE_AT(...) abort()",
        function.replace("void " + name + "(void)", "void fixture_load(void)")]), encoding="utf-8")
    return path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generated", type=Path, help="private translated sources for a caller comparison")
    parser.add_argument("--cc", default="clang" if os.name == "nt" else "cc")
    parser.add_argument("--image")
    args = parser.parse_args()
    profiles = json.loads((ROOT / "config/music-streams.json").read_bytes())
    if args.image and args.image not in profiles:
        parser.error("unknown image")
    with tempfile.TemporaryDirectory() as directory:
        temp = Path(directory)
        for name, profile in profiles.items():
            if args.image and name != args.image:
                continue
            exe = temp / (name + (".exe" if os.name == "nt" else ""))
            cmd = [args.cc, "-O2", "-std=gnu11", "-I" + str(ROOT / "src"),
                   "-DTOPSPIN_MUSIC_WRAPPER=handle_request", "-DTOPSPIN_MUSIC_ORIGINAL=test_copy",
                   "-DTOPSPIN_MUSIC_RETURN=0x" + profile["site"] + "u",
                   str(ROOT / "tests/pc_music.c"), str(ROOT / "src/pc_music.c")]
            if args.generated:
                generated = args.generated / name
                cmd += ["-DPRIVATE_CALLER", "-I" + str(temp), "-I" + str(generated),
                        str(caller(generated, profile, temp))]
            subprocess.run(cmd + ["-o", str(exe)], check=True)
            print(name, end=" ", flush=True)
            env = os.environ.copy()
            env.pop("TOPSPIN_NATIVE_MUSIC", None)
            subprocess.run([str(exe)], env=env, check=True, timeout=20)
            if not args.generated:
                subprocess.run([str(exe)], env=dict(env, TOPSPIN_NATIVE_MUSIC="0"),
                               check=True, timeout=20)


if __name__ == "__main__":
    main()
