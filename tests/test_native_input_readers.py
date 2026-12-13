"""Check the nine native controller adapters without running any title. djultra64."""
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
WRITERS = json.loads((CONFIG / "rumble-writers.json").read_bytes())


class NativeControllerReaders(unittest.TestCase):
    def test_output_uses_the_same_player_order_as_input(self):
        self.assertEqual(set(WRITERS), set(IMAGES))
        for name, values in WRITERS.items():
            with self.subTest(image=name):
                self.assertEqual(set(values), {"writer", "stop", "update", "feedback"})
                self.assertTrue(all(re.fullmatch("[0-9A-F]{8}", a) for a in values.values()))
                writer = {k: int(v, 16) for k, v in values.items()}
                self.assertEqual(writer["feedback"], int(READERS[name]["state"], 16) + 4 * 22 + 0x70)
                self.assertEqual(writer["update"] - writer["stop"], 0x82)
                self.assertTrue(0x10000 <= writer["stop"] < writer["writer"] < writer["feedback"])
                self.assertLessEqual(writer["feedback"] + 4 * 0xDC, 0x04000000)

    def test_every_worker_has_the_three_read_sites_and_its_own_buffer(self):
        self.assertEqual(set(READERS), set(IMAGES))
        for name, sites in READERS.items():
            with self.subTest(image=name):
                self.assertEqual(set(sites), {"reader", "init", "reconnect", "update", "state"})
                self.assertTrue(all(re.fullmatch("[0-9A-F]{8}", a) for a in sites.values()))
                reader, initial, reconnect, update, state = (
                    int(sites[key], 16) for key in ("reader", "init", "reconnect", "update", "state"))
                self.assertEqual(reconnect - initial, 0x1A8)
                self.assertEqual(update - initial, 0x2CC)
                self.assertTrue(0x10000 <= initial < update < reader < state <= 0x4000000 - 88)
                self.assertIn(IMAGES[name], HASHES)

    @unittest.skipUnless(os.getenv("TOPSPIN_INPUT_ASSETS"), "optional private USA disc")
    def test_certified_reader_and_destination(self):
        for name, file in IMAGES.items():
            with self.subTest(image=name):
                data = (Path(os.environ["TOPSPIN_INPUT_ASSETS"]) / file).read_bytes()
                self.assertEqual(sha256(data).hexdigest(), HASHES[file])
                base, count, table = [struct.unpack_from("<I", data, at)[0]
                                      for at in (0x104, 0x11c, 0x120)]
                sections = [struct.unpack_from("<IIII", data, table - base + 56 * i + 4)
                            for i in range(count)]

                def read(address, size):
                    for start, _, raw, length in sections:
                        if start <= address and address + size <= start + length:
                            offset = raw + address - start
                            return data[offset:offset+size]
                    raise AssertionError(f"unmapped read at {address:08x}")

                sites = {k: int(v, 16) for k, v in READERS[name].items()}
                for key in ("init", "reconnect", "update"):
                    pc = sites[key]
                    opcode, disp = struct.unpack("<Bi", read(pc - 5, 5))
                    self.assertEqual((opcode, pc + disp), (0xe8, sites["reader"]))
                self.assertEqual(struct.unpack("<BI", read(sites["init"] - 0x68, 5)),
                                 (0xbe, sites["state"]))
                self.assertEqual(struct.unpack("<BI", read(sites["update"] - 0x27, 5)),
                                 (0xbd, sites["state"] + 4))
                self.assertEqual(read(sites["update"] + 0x209, 3), bytes((0x83, 0xc5, 22)))
                self.assertEqual(read(sites["reader"] + 112, 3), bytes((0xc2, 8, 0)))
                writer = {k: int(v, 16) for k, v in WRITERS[name].items()}
                for key in ("stop", "update"):
                    pc = writer[key]
                    opcode, disp = struct.unpack("<Bi", read(pc - 5, 5))
                    self.assertEqual((opcode, pc + disp), (0xe8, writer["writer"]))
                self.assertEqual(struct.unpack("<BI", read(sites["init"] + 0xe7, 5)),
                                 (0xbf, writer["feedback"] - 0x70))
                self.assertEqual(read(sites["init"] + 0x9e, 6), bytes.fromhex("81 c3 dc 00 00 00"))
                self.assertEqual(read(writer["stop"] + 71, 7), bytes.fromhex("66 89 87 b2 00 00 00"))
                self.assertEqual(read(writer["stop"] + 89, 7), bytes.fromhex("66 89 82 b4 00 00 00"))
                self.assertEqual(read(writer["writer"] + 0x30, 3), bytes((0xc2, 8, 0)))

    @unittest.skipUnless(os.getenv("TOPSPIN_INPUT_GENERATED"), "optional private translation")
    def test_generated_dispatch_and_calls_can_be_wrapped(self):
        for name, sites in READERS.items():
            with self.subTest(image=name):
                root = Path(os.environ["TOPSPIN_INPUT_GENERATED"]) / name
                symbol = b"sub_" + sites["reader"].encode()
                definitions, callers = [], []
                writer = WRITERS[name]
                output = b"sub_" + writer["writer"].encode()
                outputs, output_calls = [], []
                self.assertIn(symbol, (root / "recomp_dispatch.c").read_bytes())
                self.assertIn(output, (root / "recomp_dispatch.c").read_bytes())
                for part in root.glob("recomp_[0-9]*.c"):
                    code = part.read_bytes()
                    if output in code:
                        if b"void " + output + b"(void)" in code:
                            outputs.append(part)
                        for key in ("stop", "update"):
                            call = (b"PUSH32(esp, 0x" + writer[key].encode() +
                                    b"u); RECOMP_ABI_CALL(0x" + writer["writer"].encode() +
                                    b"u, " + output + b")")
                            output_calls.extend((part, key) for _ in range(code.count(call)))
                    if symbol not in code:
                        continue
                    suffix = b"_gen" if name == "playercreator" else b""
                    if b"void " + symbol + suffix + b"(void)" in code:
                        definitions.append(part)
                    for key in ("init", "reconnect", "update"):
                        prefix = b"PUSH32(esp, 0x" + sites[key].encode() + b"u); "
                        if prefix + b"RECOMP_ABI_CALL(0x" + sites["reader"].encode() + b"u, " + symbol + b")" in code:
                            callers.append((part, key))
                self.assertEqual(len(definitions), 1)
                if name == "playercreator":
                    observer = (ROOT / "src/creator_input_observer.c").read_bytes()
                    self.assertIn(b"void " + symbol + b"(void)", observer)
                    self.assertIn(symbol + b"_gen();", observer)
                self.assertCountEqual([key for _, key in callers], ["init", "reconnect", "update"])
                self.assertTrue(all(part not in definitions for part, _ in callers))
                self.assertEqual(len(outputs), 1)
                self.assertCountEqual([key for _, key in output_calls], ["stop", "update"])
                self.assertTrue(all(part not in outputs for part, _ in output_calls))


if __name__ == "__main__":
    unittest.main()
