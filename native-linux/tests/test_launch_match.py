"""Linux local preflight. No window, game data, or rendering required. djultra64."""
import hashlib
import json
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import launch_match as launcher


def recipes(count, seed=13):
    payload = bytes(range(80))*count
    checksum = seed
    for byte in payload:
        checksum = ((checksum ^ byte) * 0x100000001b3) & 0xffffffffffffffff
    return struct.pack('<8sQQII', b'MSVKPS01', seed, checksum, count, 80)+payload


class StartupTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.cache = self.root/'Cache/Shaders'
        self.startup = self.root/'native-linux/cache/match-startup'
        (self.startup/'spirv').mkdir(parents=True)
        self.frag = 'spirv/1234567890abcdef.ps.spv'
        self.book = 'match-pipelines.bin'
        (self.startup/self.frag).write_bytes(bytes(range(96)))
        (self.startup/self.book).write_bytes(recipes(1))
        self.files = {str(p.relative_to(self.root)): hashlib.sha256(p.read_bytes()).hexdigest()
                      for p in self.startup.rglob('*') if p.is_file()}
        (self.root/'RELEASE_MANIFEST.json').write_text(json.dumps({'platform':'linux', 'files':self.files}))
        environment = patch.dict(os.environ, MAXSPIN_VK_MATCH='1')
        environment.start()
        self.addCleanup(environment.stop)
        compiler = patch.object(launcher.shader_cache, 'prepare', return_value=(0, 517, 0))
        self.compile = compiler.start()
        self.addCleanup(compiler.stop)

    def test_public_package_uses_local_materials(self):
        (self.root/'RELEASE_MANIFEST.json').write_text(json.dumps({'platform': 'linux', 'files': {}}))
        self.assertIn('restaurados=0', launcher.preflight(self.root))
        self.compile.assert_called_once_with(self.root, 'linux', {}, self.root/'assets', self.cache)
        self.assertFalse((self.cache/self.book).exists())

    def test_repair_and_reuse(self):
        self.assertIn('restaurados=2', launcher.preflight(self.root))
        self.assertIn('restaurados=0', launcher.preflight(self.root))
        (self.cache/self.frag).write_bytes(bytes(96))
        (self.cache/self.book).write_bytes(recipes(1)[:-1]+b'x')
        self.assertIn('restaurados=2', launcher.preflight(self.root))
        for path in self.frag, self.book:
            self.assertEqual((self.cache/path).read_bytes(), (self.startup/path).read_bytes())

    def test_keep_valid_device_recipes_only(self):
        launcher.preflight(self.root)
        index = self.cache/self.book
        index.write_bytes(recipes(4))
        launcher.preflight(self.root)
        self.assertEqual(index.read_bytes(), recipes(4))
        index.write_bytes(recipes(4, 17))
        launcher.preflight(self.root)
        self.assertEqual(index.read_bytes(), recipes(1))

    def test_reject_changed_source(self):
        (self.startup/self.book).write_bytes(recipes(3))
        with self.assertRaises(ValueError):
            launcher.preflight(self.root)
        self.compile.assert_not_called()

    def test_no_redirect(self):
        self.cache.mkdir(parents=True)
        (self.cache/'spirv').symlink_to(self.startup/'spirv')
        with self.assertRaises(ValueError):
            launcher.preflight(self.root)
        self.compile.assert_not_called()

    def test_read_ahead_budget_and_missing_archives(self):
        assets = self.root/'assets'
        wads = assets/'Media/Wads'
        wads.mkdir(parents=True)
        (wads/'GameIni.wad').symlink_to(self.startup/self.frag)
        with patch.object(os, 'posix_fadvise') as advise:
            self.assertEqual(launcher.request_match_data(assets), 0)
            (wads/'GamePart.wad').write_bytes(b'abc')
            with (wads/'Db.wad').open('wb') as oversized:
                oversized.truncate(64*1024*1024)
            self.assertEqual(launcher.request_match_data(assets), 3)
            self.assertEqual(advise.call_count, 1)
            self.assertEqual(advise.call_args.args[1:], (0, 3, os.POSIX_FADV_WILLNEED))
            advise.side_effect = OSError('unsupported')
            self.assertEqual(launcher.request_match_data(assets), 0)

    def test_incomplete_programs(self):
        for result in (None, (0, 0, 0), (2, 0, 1)):
            self.compile.return_value = result
            with self.assertRaises(ValueError):
                launcher.preflight(self.root)


if __name__ == '__main__':
    unittest.main()
