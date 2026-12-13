"""Verify all USA Boot video calls and dispatch pointers offline. djultra64."""
import argparse
from pathlib import Path

from check_native_input_links import inspect


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path, help="directory with the unstripped Boot executable")
    args = parser.parse_args()
    boot = args.build / "topspin_boot"
    if not boot.is_file():
        boot = boot.with_suffix(".exe")
    # Return addresses, including the shutdown call outside the video loop.
    inspect(boot, {
        "00064420": ["00032FD9"],
        "000645A0": ["00032E42", "00032E85", "0002AE52"],
    })


if __name__ == "__main__":
    main()
