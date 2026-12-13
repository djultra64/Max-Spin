"""Verify the seven direct music call sites in the unstripped PC programs. djultra64."""
import argparse
import json
from pathlib import Path
import re

from check_native_display_links import CONFIG, function


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path, help="directory containing the unstripped images")
    args = parser.parse_args()
    profiles = json.loads((CONFIG / "music-streams.json").read_bytes())
    expected = set(json.loads((CONFIG / "images.json").read_bytes())) - {"boot", "stop"}
    if profiles.keys() != expected:
        raise RuntimeError("unexpected set of music loaders")
    for name, entry in profiles.items():
        exe = args.build / ("topspin_" + name)
        if not exe.is_file():
            exe = exe.with_suffix(".exe")
        copy = "sub_" + entry["copy"]
        wrapper = "__wrap_" + copy
        producer = function(exe, "sub_" + entry["caller"])
        if producer.count("<" + wrapper + ">") != 1 or "<" + copy + ">" in producer:
            raise RuntimeError(f"{exe.name}: missing unique music routing")
        if "<pc_music_init>" not in function(exe, "run_guest"):
            raise RuntimeError(f"{exe.name}: unverified music activation")
        adapter = function(exe, wrapper)
        if "<" + copy + ">" not in adapter:
            raise RuntimeError(f"{exe.name}: missing original copy path")
        if not re.search(r"\$0x0*" + entry["site"].lstrip("0") + r"\b", adapter, re.I):
            # Some compilers emit the stack check as a separate function.
            if not re.search(r"\$0x0*" + entry["site"].lstrip("0") + r"\b",
                             function(exe, "use_installed_bank"), re.I):
                raise RuntimeError(f"{exe.name}: unexpected stream return site")
        print("PASS", exe.name, "installed music", entry["site"], "with fallback")


if __name__ == "__main__":
    main()
