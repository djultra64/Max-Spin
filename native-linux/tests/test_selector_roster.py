"""No graphics or disc data required. Own work by djultra64."""
from pathlib import Path
import json
import sys
import tempfile
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from test_character_formats import fixture_pam
from character_formats import payloads
from selector_roster import _archive_with, library_for, inventory


class ExtraRoster(unittest.TestCase):
    def test_add_directory_preserves_every_old_member(self):
        raw = fixture_pam({'GamePart/Players/Base00000/Player.ini':b'original',
                           'GamePart/Players/Base00000/Vignette1.dds':b'portrait'})
        before=payloads(raw)
        path='Media/GamePart/Players/MSPIN0100/Player.ini'
        out=_archive_with(raw,{path:b'custom'})
        self.assertEqual(payloads(out),{**before,path.lower():b'custom'})
        self.assertEqual(payloads(raw),before)
        with self.assertRaises(ValueError):
            _archive_with(out,{path:b'replaced'})

    def test_new_costume_uses_its_own_directory_and_texture(self):
        raw=fixture_pam({'GamePart/Players/Base00000/Textures/Tex.pak':b'preserved'})
        alias=_archive_with(raw,{},rename=('Base00000','MSPIN0900'))
        self.assertEqual(payloads(alias),{'media/gamepart/players/mspin0900/textures/tex.pak':b'preserved'})

    def test_changes_choose_a_different_frozen_library(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp)
            packages=root/'characters'
            slot=packages/'9'
            slot.mkdir(parents=True)
            (slot/'manifest.json').write_text('{}')
            (slot/'model').write_bytes(b'first')
            (root/'library.json').write_text(json.dumps({'packages':inventory(packages)}))
            self.assertEqual(library_for(root,packages),root)
            (slot/'model').write_bytes(b'second')
            self.assertEqual(library_for(root,packages).parent,root/'rosters')


if __name__=='__main__':
    unittest.main()
