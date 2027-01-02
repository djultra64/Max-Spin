"""Selector A metadata tests. No rendering. Own work by djultra64."""
import os
from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools/selector'))
import lists


class SelectorMetadata(unittest.TestCase):
    def test_latin_names_are_bounded_and_terminated(self):
        self.assertEqual(lists.text('  José   M.  ', 10), b'Jos\xe9 M.\0\0\0')
        self.assertEqual(lists.text('abcdef', 4), b'abc\0')
        self.assertEqual(lists.text('李', 2), b'?\0')

    def test_localized_table_and_invalid_offsets(self):
        empty = b'\0'+struct.pack('<II', 0, 0)
        self.assertEqual(lists.strings(empty), {})
        row = b'\x01x\0\x02\0'+'Ét'.encode('utf-16le')+bytes(5)
        table = b'\0'+struct.pack('<III', 1, 0, len(row))+row
        self.assertEqual(lists.strings(table), {'x':'Ét'})
        with self.assertRaises(ValueError):
            lists.strings(table[:-1])
        with self.assertRaises(ValueError):
            lists.strings(b'\0'+struct.pack('<I', 0xffffffff))


@unittest.skipUnless(os.getenv('MAXSPIN_TEST_ASSETS') and os.getenv('MAXSPIN_TEST_INDEX'),
                     'Requires the private eight-package fixture and original data')
class SelectorResources(unittest.TestCase):
    def test_original_profiles_and_extra_players(self):
        assets = Path(os.environ['MAXSPIN_TEST_ASSETS'])
        index = Path(os.environ['MAXSPIN_TEST_INDEX'])
        changes = {k:(index/'private'/k).read_bytes() for k in (lists.INI,lists.DATABASE)}
        original = list(lists.players(assets, {}, 0))
        combined = list(lists.players(assets, changes, 0xff00))
        self.assertEqual(len(original), 32)
        self.assertEqual(combined[:16]+combined[24:], original)
        self.assertEqual([p[0] for p in combined[16:]], list(range(24,48)))
        data = (index/'lists.bin').read_bytes()
        self.assertEqual(struct.unpack_from('<II', data), (0x3241534d, 0xff00))
        record = struct.Struct('<64s40s4s16sB')
        base = 8 + 256*10
        self.assertEqual(len(data), base+48*record.size+39*24+1024*1024*4)
        for i, full, short, nation, values in combined:
            row = record.unpack_from(data, base+record.size*i)
            self.assertEqual(row[:4], (lists.text(full,64), lists.text(short,40),
                                        lists.text(lists.CODES[nation],4), values))
            self.assertEqual(row[4], 2 if nation == 'Serbia' else 1)
            self.assertLessEqual(max(values), 10)
        self.assertEqual(combined[16][4][:4], bytes([9,10,9,9]))
        self.assertEqual(combined[17][4][:4], bytes([5,10,10,3]))
        self.assertEqual(combined[24][1:4], ('Martina Hingis', 'M. Hingis', 'Switzerland'))
        self.assertEqual(combined[25][3], 'Russia')
        labels = list(lists.labels(assets))
        self.assertEqual(len(labels), 39)
        self.assertEqual(data[base+48*record.size:][:39*24], b''.join(labels))


if __name__ == '__main__':
    unittest.main()
