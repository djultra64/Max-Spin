"""Check the nine native port adapters without running any title. djultra64.

TOPSPIN_INPUT_ASSETS (USA disc) and TOPSPIN_INPUT_GENERATED (its translation)
enable the private checks; nothing from either is written out.
"""
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import struct
import unittest

ROOT = Path(__file__).resolve().parents[1] / "native-linux"
CONFIG = ROOT / "config"
IMAGES = json.loads((CONFIG / "images.json").read_bytes())
HASHES = json.loads((CONFIG / "original-images.json").read_bytes())
READERS = json.loads((CONFIG / "input-readers.json").read_bytes())
PORTS = json.loads((CONFIG / "port-adapters.json").read_bytes())
ENTRIES = ("initialize", "devices", "changes", "open", "close", "capabilities")


def addresses(name):
    return {key: int(value, 16) for key, value in PORTS[name].items()}


class NativePortAdapters(unittest.TestCase):
    def test_every_worker_has_the_same_shape(self):
        self.assertEqual(set(PORTS), set(IMAGES))
        for name, values in PORTS.items():
            with self.subTest(image=name):
                self.assertEqual(set(values), {
                    "type", "initialize", "initialize_return", "devices", "devices_return", "changes", "changes_return",
                    "open", "open_init", "open_reconnect", "close", "capabilities",
                    "set_error"})
                self.assertTrue(all(re.fullmatch("[0-9A-F]{8}", a) for a in values.values()))
                port = addresses(name)
                reader = {k: int(v, 16) for k, v in READERS[name].items()}
                # One XInput object and one controller source in every image.
                self.assertEqual(port["changes"] - port["devices"], 0x22)
                self.assertEqual(port["devices"] - port["initialize"], 5)
                self.assertEqual(port["close"] - port["open"], 0x56)
                self.assertEqual(port["capabilities"] - port["close"], 0x0C)
                self.assertEqual(reader["reader"] - port["capabilities"], 0x1D8)
                self.assertEqual(reader["init"] - port["devices_return"], 0x77)
                self.assertEqual(reader["init"] - port["open_init"], 0x17)
                self.assertEqual(reader["reconnect"] - port["changes_return"], 0xA8)
                self.assertEqual(reader["reconnect"] - port["open_reconnect"], 0x25)

    @unittest.skipUnless(os.getenv("TOPSPIN_INPUT_ASSETS"), "optional private USA disc")
    def test_every_call_site_on_the_disc_is_accounted_for(self):
        for name, file in IMAGES.items():
            with self.subTest(image=name):
                data = (Path(os.environ["TOPSPIN_INPUT_ASSETS"]) / file).read_bytes()
                self.assertEqual(sha256(data).hexdigest(), HASHES[file])
                base, count, table = [struct.unpack_from("<I", data, at)[0]
                                      for at in (0x104, 0x11c, 0x120)]
                sections = [struct.unpack_from("<IIIII", data, table - base + 56 * i)
                            for i in range(count)]

                def read(address, size):
                    for _, start, _, raw, length in sections:
                        if start <= address and address + size <= start + length:
                            return data[raw + address - start:raw + address - start + size]
                    raise AssertionError(f"unmapped read at {address:08x}")

                def returns(target):
                    """Return addresses of every rel32 call or jump to target."""
                    found = set()
                    for flags, start, _, raw, length in sections:
                        if not flags & 4:
                            continue
                        blob = data[raw:raw + length]
                        for opcode in (b"\xe8", b"\xe9"):
                            at = blob.find(opcode)
                            while 0 <= at <= len(blob) - 5:
                                disp = struct.unpack_from("<i", blob, at + 1)[0]
                                if (start + at + 5 + disp) & 0xFFFFFFFF == target:
                                    found.add(start + at + 5)
                                at = blob.find(opcode, at + 1)
                    return found

                port = addresses(name)
                reader = {k: int(v, 16) for k, v in READERS[name].items()}
                pad = struct.pack("<BI", 0x68, port["type"])
                # One void stdcall with a device count and a preallocation
                # table. Its thunk is immediately before XGetDevices. Verify
                # its only caller, stack cleanup and the final call into the
                # controller driver, without executing a single title byte.
                entry, after = port["initialize"], port["initialize_return"]
                self.assertEqual(returns(entry), {after})
                self.assertEqual(read(after - 7, 3), b"\x52\x50\xe8")
                self.assertEqual(read(entry, 1), b"\xe9")
                driver_init = entry + 5 + struct.unpack("<i", read(entry+1, 4))[0]
                self.assertEqual(returns(driver_init), {entry + 5})
                self.assertEqual(read(driver_init+118, 3), b"\xc2\x08\x00")
                self.assertEqual(read(driver_init+107, 1), b"\xe8")
                controller_start = driver_init + 112 + struct.unpack("<i", read(driver_init+108, 4))[0]
                self.assertEqual(returns(controller_start), {driver_init + 112})
                self.assertEqual(read(controller_start+37, 4), struct.pack("<I", 0xFED00000))
                # DeviceType is the last argument pushed: only the verified
                # sites pass the gamepad type, others go to the original.
                for entry, expected in (("devices", {port["devices_return"]}),
                                        ("changes", {port["changes_return"]}),
                                        ("open", {port["open_init"], port["open_reconnect"]})):
                    sites = returns(port[entry])
                    self.assertLessEqual(expected, sites)
                    self.assertEqual({pc for pc in sites if read(pc - 10, 5) == pad}, expected)
                    self.assertTrue(all(read(pc - 10, 1) == b"\x68" for pc in sites - expected))
                self.assertEqual(returns(port["open"]),
                                 {port["open_init"], port["open_reconnect"]})
                # The handle consumers: two queries, one close, the three reads
                # and two motor writes the other adapters take.
                self.assertEqual(len(returns(port["capabilities"])), 2)
                self.assertEqual(len(returns(port["close"])), 1)
                self.assertEqual(returns(reader["reader"]),
                                 {reader["init"], reader["reconnect"], reader["update"]})
                writer = json.loads((CONFIG / "rumble-writers.json").read_bytes())[name]
                self.assertEqual(returns(int(writer["writer"], 16)),
                                 {int(writer["stop"], 16), int(writer["update"], 16)})
                # XInputOpen reports failures through this image's SetLastError.
                self.assertTrue(any(port["open"] < pc <= port["close"]
                                    for pc in returns(port["set_error"])))
                # Only the XDK identification table holds the entry addresses.
                names = {}
                for index, (_, start, _, raw, length) in enumerate(sections):
                    label = struct.unpack_from("<I", data, table - base + 56 * index + 20)[0] - base
                    names[index] = data[label:data.index(b"\0", label)]
                for entry in ENTRIES:
                    needle = struct.pack("<I", port[entry])
                    holders = {names[i] for i, (_, _, _, raw, length) in enumerate(sections)
                               if needle in data[raw:raw + length]}
                    self.assertLessEqual(holders, {b".XTLID"}, entry)

    @unittest.skipUnless(os.getenv("TOPSPIN_INPUT_GENERATED"), "optional private translation")
    def test_generated_entries_can_be_wrapped(self):
        definition = re.compile(rb"^(?:__attribute__\(\(section\(\"guest_code\"\)\)\) )?"
                                rb"void (sub_[0-9A-F]{8})(?:_gen)?\(void\)\s*$", re.M)
        call = re.compile(rb"PUSH32\(esp, 0x[0-9A-F]{8}u\);\s+RECOMP_ABI_CALL\(0x([0-9A-F]{8})u,")
        for name in IMAGES:
            with self.subTest(image=name):
                root = Path(os.environ["TOPSPIN_INPUT_GENERATED"]) / name
                port = PORTS[name]
                wanted = {b"sub_" + port[entry].encode() for entry in ENTRIES}
                defined, called = {}, {}
                for part in root.glob("recomp_[0-9]*.c"):
                    code = part.read_bytes()
                    for symbol in definition.findall(code):
                        defined.setdefault(symbol, []).append(part)
                    for target in call.findall(code):
                        called.setdefault(b"sub_" + target, set()).add(part)
                for symbol in wanted | {b"sub_" + port["set_error"].encode()}:
                    self.assertEqual(len(defined.get(symbol, [])), 1, symbol)
                for symbol in wanted:
                    # GNU ld --wrap only redirects references across objects.
                    self.assertNotIn(defined[symbol][0], called.get(symbol, set()), symbol)


if __name__ == "__main__":
    unittest.main()
