"""Check the PE/ELF input calls offline on both platforms. djultra64.

Requires unstripped native images, objdump, nm and the private translation
matching the build. No mode executable is loaded or run by this program.
"""
import argparse
from collections import Counter
from pathlib import Path
import json
import re
from struct import pack, unpack_from
import subprocess

CONFIG = Path(__file__).resolve().parents[1] / "native-linux/config"


def command(*args):
    return subprocess.check_output(args, text=True, errors="replace").splitlines()


def port_sites(directory, name, port):
    """Use the actual translation, including the non-gamepad callers."""
    expected = {port[key] for key in ("initialize", "open", "close", "devices", "changes", "capabilities")}
    targets = {target: [] for target in expected}
    pattern = re.compile(rb"PUSH32\(esp, 0x([0-9A-F]{8})u\);\s+RECOMP_ABI_CALL\(0x("
                         + b"|".join(s.encode() for s in expected) + rb")u,")
    for source in sorted((directory/name).glob("recomp_[0-9]*.c")):
        for ret, symbol in pattern.findall(source.read_bytes()):
            targets[symbol.decode()].append(ret.decode())
    counts = {"devices": 1 + (name == "menu"), "changes": 1 + 4*(name == "online"),
              "initialize": 1, "open": 2, "close": 1, "capabilities": 2}
    for kind, n in counts.items():
        unique = set(targets[port[kind]])
        if len(unique) != n or len(targets[port[kind]]) != n:
            raise RuntimeError(f"{name}: expected {n} {kind} callers in {directory}")
    for kind, key in (("initialize", "initialize_return"),
                      ("open", "open_init"), ("open", "open_reconnect"),
                      ("devices", "devices_return"), ("changes", "changes_return")):
        if port[key] not in targets[port[kind]]:
            raise RuntimeError(f"{name}: missing {key} in private translation")
    return targets


def relative_pointers(lines, section, vma):
    """Count only loader-adjusted pointers in an x86-64 PIE data section."""
    packed = False
    for line in lines:
        if line.startswith('Relocation section'):
            packed = "'.relr.dyn'" in line
        fields = line.split()
        if len(fields) >= 4 and fields[2] == "R_X86_64_RELATIVE":
            offset = int(fields[0], 16) - vma
            if 0 <= offset <= len(section) - 8:
                yield int(fields[3], 16)
        elif packed and len(fields) == 1 and re.fullmatch('[0-9a-fA-F]+', fields[0]):
            offset = int(fields[0], 16) - vma
            if 0 <= offset <= len(section) - 8:
                yield unpack_from('<Q', section, offset)[0]


def pointer_counts(section, vma, targets, relocations):
    if relocations is None:
        return {address: section.count(pack('<Q', address)) for address in targets}
    return Counter(relative_pointers(relocations, section, vma))


def inspect(exe, endpoints):
    addresses = {}
    for line in command("nm", "--defined-only", exe):
        words = line.split()
        if len(words) == 3 and words[1] in ("t", "T"):
            addresses[words[2]] = int(words[0], 16)
    targets = {}
    for sym in endpoints:
        for prefix in ("", "__wrap_"):
            name = prefix + "sub_" + sym
            targets[addresses[name]] = name
    content = exe.read_bytes()
    # A guest address embedded as integer data can equal the on-disk address
    # of an unrelated native function in an ELF image linked at base zero.
    relocations = None
    if content[:4] == b"\x7fELF" and unpack_from("<H", content, 16)[0] == 3:
        relocations = command("readelf", "-rW", exe)
    calls = {name: [] for name in targets.values()}
    pointers = {name: 0 for name in targets.values()}
    for line in command("objdump", "-h", exe):
        parts = line.split()
        if len(parts) < 7 or not parts[0].isdigit():
            continue
        size, vma, _, pos = map(lambda x: int(x, 16), parts[2:6])
        section = content[pos:pos+size]
        if parts[1] in (".text", "guest_code"):
            for match in re.finditer(rb"[\xe8\xe9]", section):
                at = match.start()
                if at + 5 > size:
                    continue
                dest = vma + at + 5 + unpack_from("<i", section, at+1)[0]
                if dest in targets:
                    calls[targets[dest]].append((vma+at, section[max(0,at-160):at], section[at]))
        elif parts[1] in (".rdata", ".data.rel.ro", ".data", ".rodata"):
            counts = pointer_counts(section, vma, targets, relocations)
            for address, name in targets.items():
                pointers[name] += counts[address]
    for sym, sites in endpoints.items():
        direct = "sub_" + sym
        name = "__wrap_" + direct
        wrapper = addresses[name]
        next_function = min(x for x in addresses.values() if x > wrapper)
        # A translated caller can be inlined into another translated function.
        # Check every machine call as well as every unique title return address.
        # Clang on Win64 emits two copies of Menu's 000F825A in release builds.
        returns = {s: pack("<I", int(s, 16)) for s in sites}
        observed = set()
        unexpected = []
        previous_end = 0
        for pc, before, _ in sorted(calls[name]):
            # Online queries two different device types back-to-back. A
            # preceding call's return literal cannot belong to this one.
            before = before[max(0, previous_end - (pc - len(before))):]
            previous_end = pc + 5
            matches = [s for s, value in returns.items() if value in before]
            if len(matches) != 1:
                unexpected.append(hex(pc))
            else:
                observed.add(matches[0])
        missing = sorted(set(sites) - observed)
        if (unexpected or missing
                or any(op != 0xe8 for _, _, op in calls[name])
                or not all(wrapper <= x < next_function for x, _, _ in calls[direct])
                or pointers[name] != 1 or pointers[direct]):
            raise RuntimeError(f"{exe.name} {name} expected {sites!r}, missing {missing!r}, "
                               f"unrecognized or ambiguous calls {unexpected!r}, "
                               f"direct={len(calls[direct])}, native={len(calls[name])}, "
                               f"dispatch={pointers[direct]}+{pointers[name]}")
    print("PASS", exe.name, "sites", sum(len(s) for s in endpoints.values()),
          "linked calls", sum(len(calls["__wrap_sub_" + s]) for s in endpoints),
          "wrapped dispatch entries", len(endpoints))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path, help="directory containing the nine unstripped files")
    parser.add_argument("--generated", type=Path, default=CONFIG.parent/"src/recomp")
    args = parser.parse_args()
    ports = json.loads((CONFIG/"port-adapters.json").read_bytes())
    readers = json.loads((CONFIG/"input-readers.json").read_bytes())
    writers = json.loads((CONFIG/"rumble-writers.json").read_bytes())
    for name, reader in readers.items():
        exe = args.build / ("topspin_" + name)
        if not exe.is_file():
            exe = exe.with_suffix(".exe")
        writer = writers[name]
        inspect(exe, {**port_sites(args.generated, name, ports[name]),
                      reader["reader"]: [reader[k] for k in ("init", "reconnect", "update")],
                      writer["writer"]: [writer[k] for k in ("stop", "update")]})


if __name__ == "__main__":
    main()
