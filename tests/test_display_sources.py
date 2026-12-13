"""Confirm the two swap sequences used by the synthetic Vulkan display fixture.
All observations stay on the private USA copy. Own work: djultra64.
"""
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import struct
import unittest

CONFIG = Path(__file__).resolve().parents[1] / "native-linux/config"


def method_header(method):
    return struct.pack("<I", (1 << 18) | method)


@unittest.skipUnless(os.getenv("TOPSPIN_INPUT_ASSETS"), "optional private USA disc")
class DisplaySources(unittest.TestCase):
    def test_wait_may_be_deferred_past_the_color_rebind(self):
        hashes = json.loads((CONFIG / "original-images.json").read_bytes())
        images = json.loads((CONFIG / "images.json").read_bytes())
        for name, filename in images.items():
            with self.subTest(image=name):
                data = (Path(os.environ["TOPSPIN_INPUT_ASSETS"]) / filename).read_bytes()
                self.assertEqual(sha256(data).hexdigest(), hashes[filename])
                sites = [m.start() for m in re.finditer(re.escape(method_header(0x12C)), data)]
                self.assertEqual(len(sites), 3)
                for early in sites[:2]:
                    self.assertEqual(data[early + 0x10:early + 0x14], method_header(0x130))
                # The last site has a conditional route to the wait and an
                # unconditional short jump over it. Both meet at the next bind.
                delayed = sites[-1]
                branch = delayed + 0x2A
                jump = delayed + 0x33
                condition, taken = struct.unpack_from("<Bb", data, branch)
                opcode, skip = struct.unpack_from("<Bb", data, jump)
                self.assertEqual((condition, opcode), (0x74, 0xEB))
                wait = branch + 2 + taken
                resume = jump + 2 + skip
                self.assertEqual(wait, jump + 2)
                self.assertEqual(data[wait + 2:wait + 6], method_header(0x130))
                self.assertGreater(resume, wait + 6)
                self.assertEqual(data[resume + 11:resume + 15], method_header(0x210))
