"""Validate motor callbacks from the headless SDL3 fixture. Own work: djultra64."""
from pathlib import Path
import re
import subprocess
import sys


def main():
    fixture = Path(sys.argv[1]).resolve()
    result = subprocess.run([str(fixture)], capture_output=True, text=True, timeout=12)
    sys.stderr.write(result.stderr)
    result.check_returncode()
    expected = {
        "unfocused": [],
        "ports": [(1, 655, 999), (2, 111, 444)],
        "game_stop": [(2, 0, 0)],
        "focus_loss": [(1, 0, 0)],
        "ui_enter": [(1, 511, 611), (1, 0, 0)],
        "detach": [(1, 555, 777)],
        "replacement": [],
        "handoff": [(3, 222, 123), (3, 0, 0)],
        "next_mode": [],
        "all_ports": [(pad, 999 + pad, 799 + pad) for pad in range(1, 5)]
                     + [(pad, 0, 0) for pad in range(1, 5)],
    }
    callbacks = {}
    for line in result.stderr.splitlines():
        if line.startswith("CASE "):
            callbacks[line[5:]] = []
        match = re.fullmatch(r"\[INPUT\] virtual pad (\d+) rumble: (\d+) (\d+)", line)
        if match:
            callbacks[next(reversed(callbacks))].append(tuple(map(int, match.groups())))
    # SDL versions can emit a final zero as part of virtual device removal.
    if callbacks.get("detach", [])[-1:] == [(1, 0, 0)]:
        callbacks["detach"].pop()
    if callbacks != expected:
        raise SystemExit(f"Unexpected motor callbacks\nactual {callbacks}\nexpected {expected}")
    print("PASS: per-port levels, explicit stop, focus, UI, unplug, replacement and handoff.")


if __name__ == "__main__":
    main()
