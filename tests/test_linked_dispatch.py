"""An integer guest VA in a position-independent table is not a relocated pointer."""
import importlib.util
from pathlib import Path
import struct
import unittest

spec = importlib.util.spec_from_file_location(
    "linkcheck", Path(__file__).with_name("check_native_input_links.py"))
links = importlib.util.module_from_spec(spec)
spec.loader.exec_module(links)


class LinkedDispatch(unittest.TestCase):
    def test_pie_skips_guest_constants_and_resolves_rela_and_relr(self):
        content = struct.pack('<QQQQ', 0x1210, 0x1210, 0x1300, 0)
        lines = [
            "0000000000008018  0000000000000008 R_X86_64_RELATIVE    1340",
            "0000000000009900  0000000000000008 R_X86_64_RELATIVE    1210",
            "0000000000008000  0000000000000006 R_X86_64_GLOB_DAT    main + 0",
            "Relocation section '.relr.dyn' at offset 0x500 contains 2 entries:",
            "  2 offsets",
            "0000000000008008",
            "0000000000008010",
        ]
        self.assertEqual(list(links.relative_pointers(lines, content, 0x8000)),
                         [0x1340, 0x1210, 0x1300])

    def test_regular_pointer_scan_keeps_native_64_bit_values(self):
        counts = links.pointer_counts(struct.pack('<QQ', 0x1234, 0x1234),
                                       0x8000, [0x1234], None)
        self.assertEqual(counts[0x1234], 2)
