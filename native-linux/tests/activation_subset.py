#!/usr/bin/env python3
"""Build an isolated test unit from a local Menu translation. djultra64.

Only the input routines are copied into the private build directory. No
game image or disc is opened. Do not package the resulting source or binary.
"""
import argparse
import re
from pathlib import Path

# Initial enumeration, hotplug, pad reader, per-slot state and UI dispatcher.
ROUTINES = (
    "0009E1D0", "0009E330", "0009E4E0", "0009B830", "0009BA90", "0009B9E0",
    "00098DD0", "00098DE0", "000990A0", "00099240", "00099260", "00099280",
    "000995D0", "0009BAD0", "00098E20", "00098FD0", "000BBC10", "000AFDE0",
    "000AFD70", "000B24F0", "000B2AF0",
)
DEFINITION = re.compile(
    r"^void sub_(" + "|".join(ROUTINES) + r")\(void\)\n\{\n.*?^\}\n",
    re.MULTILINE | re.DOTALL,
)


def subset(directory: Path) -> str:
    functions = {}
    for file in sorted(directory.glob("recomp_[0-9]*.c")):
        for match in DEFINITION.finditer(file.read_text(encoding="utf-8")):
            address = match[1]
            if address in functions:
                raise ValueError(f"Duplicate Menu routine {address}")
            functions[address] = match[0]
    missing = set(ROUTINES) - functions.keys()
    if missing:
        raise ValueError(f"Missing USA Menu routines {sorted(missing)}")
    return ('#define RECOMP_GENERATED_CODE\n#include "recomp_funcs.h"\n#include <math.h>\n'
            + "\n".join(functions[x] for x in ROUTINES))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.write_bytes(subset(args.directory).encode("utf-8"))
