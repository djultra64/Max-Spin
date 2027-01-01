"""Check the athlete ZIP layout without any game resources. djultra64."""
from pathlib import Path
import json
import sys
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
import pack_athletes as packer


class AthleteArchive(unittest.TestCase):
    def setUp(self):
        storage = tempfile.TemporaryDirectory()
        self.addCleanup(storage.cleanup)
        self.root = Path(storage.name)
        self.mods = self.root/'characters'
        for i in (9,10):
            folder = self.mods/str(i)
            folder.mkdir(parents=True)
            (folder/'unexpected.txt').write_text('private notes')

    @staticmethod
    def snapshot(folder, assets):
        slot = int(folder.name)
        return ({'slot':slot,'name':'One Athlete'}, {}, {f'{slot}.wad':b'outfit'},
                {'native/outfit.wad': b'outfit'}, {})

    def test_extract_at_mods_root_is_reproducible(self):
        profile = json.loads((ROOT/'recomplauncher.json').read_bytes())
        action = next(a for a in profile['actions'] if a['id']=='mods')
        self.assertEqual(profile['folders'][action['open']], [{'path':'{data}/characters'}])
        with patch.object(packer, '_load', side_effect=self.snapshot):
            a = packer.pack(self.root,self.mods,[10,9],self.root/'a')
            b = packer.pack(self.root,self.mods,[9,10],self.root/'b')
            self.assertEqual(a,b)
            self.assertEqual(len(a),3)
            with ZipFile(self.root/'a/MaxSpin-Athletes.zip') as z:
                self.assertEqual(set(z.namelist()), {f'{slot}/{path}' for slot in (9,10)
                                 for path in ('manifest.json','native/outfit.wad')})
                for i in (9,10):
                    with ZipFile(self.root/f'a/MaxSpin-{i:02}-one-athlete.zip') as individual:
                        entries = {key:z.read(key) for key in z.namelist() if key.startswith(f'{i}/')}
                        self.assertEqual({k:individual.read(k) for k in individual.namelist()}, entries)

    def test_missing_slot_is_fatal_and_preserves_previous_output(self):
        with self.assertRaises((ValueError, OSError)):
            packer.pack(self.root,self.mods,[9],self.root/'a')
        self.assertFalse((self.root/'a').exists())
        with self.assertRaises(FileExistsError):
            packer.pack(self.root,self.mods,[9],self.mods)
        self.assertTrue((self.mods/'9/unexpected.txt').exists())

    def test_unexpected_inputs_are_rejected(self):
        for slots in ([],[9,9],[33]):
            with self.assertRaises(ValueError):
                packer.pack(self.root,self.mods,slots,self.root/'out')
        for key in ('launch.cmd','manifest.json','notes.txt'):
            with self.assertRaises(ValueError):
                packer.package_files(self.mods/'9',{'name':'Sample','slot':9},{key:b'unexpected'})
