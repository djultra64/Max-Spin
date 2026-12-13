"""Check all linked, unstripped USA display consumers and the loading ball. djultra64."""
import argparse
import json
from pathlib import Path
import re
import subprocess
import sys

from check_native_input_links import CONFIG, inspect

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
try:
    from pack_release import check_graphics_backend
finally:
    sys.path.pop(0)


def function(exe, symbol):
    listing = subprocess.check_output(["objdump", "-d", "--disassemble="+symbol, exe],
                                      text=True, errors="replace")
    if f"<{symbol}>:" not in listing:
        raise RuntimeError(f"{exe.name}: missing symbol {symbol}")
    return listing


def check_producers(exe, name, producers):
    for role in ("flush", "submit", "drain"):
        dispatch = function(exe, "sub_" + producers[role])
        if "<pc_commands_fence>" not in dispatch:
            raise RuntimeError(f"{exe.name}: missing {role} PC command fence")
        if role == "flush":
            continue
        if name == "game" and role == "submit":
            if "<topspin_pb_lineage_put_store>" not in dispatch:
                raise RuntimeError(f"{exe.name}: bypassed the scene observer")
            dispatch = function(exe, "original_store")
        if "<pc_commands_publish>" not in dispatch:
            raise RuntimeError(f"{exe.name}: missing {role} publication")
    owner = function(exe, "nv2a_ack_thread")
    for call in ("pc_commands_position", "pc_commands_ticket", "pc_commands_wait"):
        if f"<{call}>" not in owner:
            raise RuntimeError(f"{exe.name}: missing command owner call {call}")
    startup = function(exe, "run_guest")
    for call in ("pc_geometry_install", "pc_textures_install", "pc_material_state_install",
                 "pc_vk_set_raster_fit"):
        if f"<{call}>" not in startup:
            raise RuntimeError(f"{exe.name}: missing PC setup call {call}")
    writer = function(exe, "pc_geometry_execute")
    for call in ("pc_vsh_write_program", "pc_vsh_write_constants", "pgraph_pc_geometry_stats"):
        if f"<{call}>" not in writer:
            raise RuntimeError(f"{exe.name}: missing geometry writer call {call}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path, help="directory of the nine unstripped native images")
    args = parser.parse_args()
    profiles = json.loads((CONFIG/"frame-queues.json").read_bytes())
    producers = json.loads((CONFIG/"command-producers.json").read_bytes())
    for name, profile in profiles.items():
        exe = args.build / ("topspin_" + name)
        if not exe.is_file():
            exe = exe.with_suffix(".exe")
        check_graphics_backend(exe)
        handler = "sub_" + profile["handler"]
        listing = function(exe, handler)
        if (not re.search(r"\bcallq?\s+[\da-f]+\s+<topspin_complete_frames>", listing)
                or not re.search(r"\$0x0*"+profile["current"].lstrip("0")+r"\b", listing, re.I)):
            raise RuntimeError(f"{exe.name}: missing direct queue adapter or mismatched picture address")
        setup = function(exe, "topspin_display_init")
        if "<pc_display_connect>" not in setup or "<display_tick>" not in setup:
            raise RuntimeError(f"{exe.name}: timer did not receive the native callback")
        if "<pc_display_acknowledge>" not in function(exe, "display_tick"):
            raise RuntimeError(f"{exe.name}: missing display notification")
        if "<pc_display_connect_frame>" not in setup or "<display_submit>" not in setup:
            raise RuntimeError(f"{exe.name}: missing frame request adapter")
        check_producers(exe, name, producers[name])
        print("PASS", exe.name, "hardware Vulkan, display queue", handler, "timer, producers, raster, geometry, textures and materials")
        if name == "menu":
            inspect(exe, {"0008AD40": ["0006C988", "000715D7", "00071C0D", "00072385", "00076748"]})
            inspect(exe, {"0002CF60": ["000B33AE"]})


if __name__ == "__main__":
    main()
