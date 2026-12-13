"""CPU-only fixtures for the Creator save status resource. djultra64."""
import hashlib
import json
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'native-linux/tools'))
import player_save_prompt as prompt
import ui_layout


FONT_TABLE = b'\x01' + b'test-font'.ljust(44, b'\0')
LANGUAGES = {
    'eng': 'Writing the profile.',
    'fre': '\u00c9criture du profil.',
    'ger': 'Profil wird geschrieben.',
}


def record(key, text):
    key = key.encode('ascii')
    text = text.encode('utf-16-le')
    return (bytes([len(key)]) + key + b'\0' + struct.pack('<H', len(text) // 2)
            + text + struct.pack('<Bf', 0, 0.8))


def table(*records):
    offsets = [0]
    for item in records:
        offsets.append(offsets[-1] + len(item))
    return (FONT_TABLE + struct.pack('<I', len(records))
            + struct.pack(f'<{len(offsets)}I', *offsets) + b''.join(records))


def fixture(status):
    original = status + ' Keep the fictional machine powered on.'
    before = record('test_first', 'Pick \u2123 or \u2124')
    after = record('not_enough_blocks', 'Test message with %d and \u2129')
    value = record(prompt.TEXT_ID, original)
    digest = hashlib.sha256(original.encode('utf-16-le')).hexdigest()
    return table(before, value, after), digest, table(before, record(prompt.TEXT_ID, status), after)


class StringTable(unittest.TestCase):
    def test_preserves_localization_glyphs_fonts_and_later_offsets(self):
        for lang, status in LANGUAGES.items():
            with self.subTest(lang=lang):
                original, digest, expected = fixture(status)
                self.assertEqual(prompt.patch_table(original, digest), expected)
                self.assertLess(len(expected), len(original))

    def test_requires_exact_id_exact_text_and_valid_index(self):
        original, digest, expected = fixture(LANGUAGES['eng'])
        with self.assertRaisesRegex(ValueError, 'Unexpected original'):
            prompt.patch_table(expected, digest)
        with self.assertRaisesRegex(ValueError, 'Missing PlayerCreator'):
            prompt.patch_table(table(record('pc_Other', LANGUAGES['eng'])), digest)
        value = record(prompt.TEXT_ID, LANGUAGES['eng'] + ' Keep the fictional machine powered on.')
        for alias in (value, record('pc_saving', 'Test')):
            with self.assertRaisesRegex(ValueError, 'Ambiguous'):
                prompt.patch_table(table(value, alias), digest)
        with self.assertRaisesRegex(ValueError, 'index bounds'):
            prompt.patch_table(original[:-1], digest)


class LocalPreparation(unittest.TestCase):
    def test_archive_scope_and_required_languages(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            disc = root / 'disc'
            cache = root / 'layout'
            unrelated = 'Media/MenuPart/Rui/Base.rui'
            intro = 'Media/Rui/MatchIntro.rui'
            intro_member = 'Scenes/InGameIntro.sceneData'
            lua_member = 'StringTables/eng/StringTable.lua'
            source = {}
            expectations = {}
            for lang, status in LANGUAGES.items():
                name = f'StringTables/{lang}/StringTable.dat'
                source[name], digest, prepared = fixture(status)
                expectations[name] = (digest, prepared)
            source[lua_member] = b'This stands in for unused source data.'
            known = {}

            def archive(relative, members):
                path = disc / relative
                path.parent.mkdir(parents=True, exist_ok=True)
                with ZipFile(path, 'w') as output:
                    for member, data in members.items():
                        output.writestr(member, data)
                known[relative] = hashlib.sha256(path.read_bytes()).hexdigest()

            config = root / 'config'
            config.mkdir()
            archive(prompt.ARCHIVE, source)
            archive(unrelated, source)
            archive(intro, {intro_member: b'intro test placeholder'})
            (config/'ui_layout_sources.json').write_text(json.dumps(known), encoding='utf-8')
            select = os.name == 'posix'
            with (patch.object(ui_layout, 'NATIVE', root),
                  patch.object(ui_layout, 'SAVE_PROMPT_TABLES', {k: v[0] for k, v in expectations.items()}),
                  patch.object(ui_layout, 'patch_chunk', return_value=(b'patched layout', [{'node': 'test'}]*12))):
                report = ui_layout.prepare(disc, cache, asset_view=select)
                self.assertEqual(report['version'], 2)
                self.assertEqual(set(report['archives']), {prompt.ARCHIVE, intro})
                self.assertEqual({entry['member'] for entry in report['archives'][prompt.ARCHIVE]['members']},
                                 set(expectations))
                selected = ui_layout.select_assets(disc, cache) if select else cache / 'patches'
                with ZipFile(selected / prompt.ARCHIVE) as prepared:
                    self.assertEqual(prepared.read(lua_member), source[lua_member])
                    for name, (_, data) in expectations.items():
                        self.assertEqual(prepared.read(name), data)
                self.assertEqual({k: hashlib.sha256((disc/k).read_bytes()).hexdigest() for k in known}, known)
                archive(prompt.ARCHIVE, {k: v for k, v in source.items() if '/ger/' not in k})
                (config/'ui_layout_sources.json').write_text(json.dumps(known), encoding='utf-8')
                with self.assertRaisesRegex(ValueError, 'Missing or duplicate'):
                    ui_layout.prepare(disc, root / 'incomplete', asset_view=select)
                self.assertFalse((root / 'incomplete').exists())


if __name__ == '__main__':
    unittest.main()
