"""Public entry points and data ownership with synthetic XDVDFS input. djultra64."""
from contextlib import redirect_stdout, redirect_stderr
from io import StringIO
import hashlib
from importlib import import_module
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from test_portable_install import portable_fixture
from test_xdvdfs import image, record, SECTOR

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from portable import app


class Profile(unittest.TestCase):
    @unittest.skipUnless(os.name == 'posix', 'POSIX save permissions')
    def test_restored_progress_under_group_writable_umask(self):
        from portable.recomplauncher import protect_restored_saves
        with tempfile.TemporaryDirectory() as temporary:
            saves = Path(temporary).resolve()/'Saves'
            data = saves/'UserData'
            slot = data/('.4d530035.g-'+'b'*32)/'Slot'
            slot.mkdir(parents=True)
            progress = slot/'CAREER.DAT'
            progress.write_bytes(b'unchanged')
            (saves/'Imported').mkdir()
            for directory in (saves, data, slot.parent, slot, saves/'Imported'):
                directory.chmod(0o775)
            progress.chmod(0o664)
            protect_restored_saves(saves)
            self.assertEqual(progress.read_bytes(), b'unchanged')
            for path in (saves, data, slot.parent, slot, progress, saves/'Imported'):
                self.assertEqual(path.stat().st_mode & 0o022, 0)
            outside = saves.parent/'outside'
            outside.write_bytes(b'outside')
            outside.chmod(0o664)
            ref = slot/'reference'
            for link in (ref.symlink_to, ref.hardlink_to):
                link(outside)
                with self.assertRaisesRegex(ValueError, 'restore'):
                    protect_restored_saves(saves)
                self.assertEqual(outside.stat().st_mode & 0o777, 0o664)
                ref.unlink()

    def test_backup_includes_all_save_generations_but_no_volumes_or_cache(self):
        profile = json.loads((ROOT/'recomplauncher.json').read_bytes())
        # Restore matches entries by index, including on the other OS.
        self.assertEqual(profile['saves'], [
            '{data}/Saves/UserData', '{data}/Saves/TitleData', '{data}/Settings/graphics.ini',
            '{data}/Settings/controls.ini'])

    def test_only_verified_usa_disc_layouts_and_unpacked_game_input(self):
        profile = json.loads((ROOT/'recomplauncher.json').read_bytes())
        game, = profile['inputs']
        self.assertEqual(game['id'], 'game')
        self.assertEqual(game['formats'], [
            {'type': 'file', 'extensions': ['iso', 'xiso']}, {'type': 'folder'}])
        self.assertEqual([(d['size'], d['crc32']) for d in game['dumps']], [
            (7825162240, '0cba787b'), (2721906688, '613c9399')])
        for dump in game['dumps']:
            self.assertIn('USA', dump['name'])


class Launcher(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.base = Path(temporary.name).resolve()
        self.root, self.iso = portable_fixture(self.base)
        self.data = self.root/'recompdata'
        self.data.mkdir()
        self.setup = self.root/'native-linux/tools/setup_game.py'
        self.setup.write_text(
            'def prepare(assets,build,cache,art,*,manifest_path,progress,**kw):\n'
            ' assert (assets/"default.xbe").read_bytes() == b"hello"\n'
            ' progress("prepare", 6, 11, "Menús")\n'
            ' for path in ("ui-layout-v1/manifest.json","menu-pc-v5/manifest.json",\n'
            '              "sprite-ui-v1-menu/manifest.json",\n'
            '              "controller-prompts-v4-extended9-hud-v1/menu/manifest.txt"):\n'
            '  (cache/path).parent.mkdir(parents=True,exist_ok=True)\n'
            '  (cache/path).write_text("{}")\n'
            ' manifest_path.write_text("{}")\n', encoding='utf-8')
        self.platform = 'windows' if os.name == 'nt' else 'linux'
        if os.name == 'nt':
            (self.root/'portable-runtime/MaxSpin-Setup').rename(self.root/'portable-runtime/MaxSpin-Setup.exe')
        (self.root/'bin').mkdir()
        self.refresh()
        env = patch.dict(os.environ, RECOMPLAUNCHER='1', RECOMPLAUNCHER_DATA=str(self.data),
                         APPDIR=str(self.root))
        env.start()
        self.addCleanup(env.stop)
        os.environ.pop('RECOMPLAUNCHER_MODE', None)
        os.environ.pop('APPIMAGE', None)

    def refresh(self):
        files = {p.relative_to(self.root).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
                 for p in self.root.rglob('*') if p.is_file() and self.data not in p.parents
                 and p.name != 'RELEASE_MANIFEST.json'}
        (self.root/'RELEASE_MANIFEST.json').write_text(json.dumps(
            {'platform': self.platform, 'files': files}))

    def entry(self, *args):
        self.out, self.err = StringIO(), StringIO()
        # No display or game. Accidentally falling through to Qt must fail.
        with (patch.object(app, 'distribution_root', return_value=self.root),
              patch.dict(os.environ, {'RECOMPLAUNCHER_MODE': 'bigpicture'} if '--play' in args else {}),
              patch.dict(sys.modules, {'portable.ui': None}),
              redirect_stdout(self.out), redirect_stderr(self.err)):
            try:
                return app.main(list(args))
            except ModuleNotFoundError as exc:
                self.fail(f'Headless command tried to open the wizard: {exc}')

    def prepare(self, game=None):
        code = self.entry('--prepare', *(['--game='+str(game)] if game else []))
        self.assertEqual(code, 0, self.err.getvalue())
        lines = self.out.getvalue().splitlines()
        fractions = [float(line.split()[1]) for line in lines if line.startswith('progress ')]
        self.assertTrue(fractions)
        self.assertEqual(fractions, sorted(fractions))
        self.assertGreaterEqual(fractions[0], 0)
        self.assertEqual(fractions[-1], 1)
        verification = [row for row in lines if row.startswith('progress ') and 'Checking Max Spin (' in row]
        self.assertTrue(verification)
        self.assertTrue(any(0 < float(row.split()[1]) < 0.05 for row in verification))
        self.assertNotIn('portable-runtime', '\n'.join(verification))
        self.assertLessEqual(len(verification), 50)

    def test_prepare_from_disc_reuse_after_update_and_repair_without_disc(self):
        self.prepare(self.iso)
        self.assertIn('Menús', self.out.getvalue())
        self.assertFalse((self.root/'portable-install.json').exists())
        self.assertFalse((self.root/'bin/manifest.json').exists())
        self.assertFalse((self.root/'native-linux/cache').exists())
        self.assertTrue((self.data/'characters/32').is_dir())
        game = list((self.data/'game').rglob('default.xbe'))
        self.assertEqual(len(game), 1)
        self.assertEqual(game[0].read_bytes(), b'hello')
        save = self.data/'Saves/slot1'
        save.write_bytes(b'old save')
        settings = self.data/'Settings/graphics.ini'
        self.assertIn('window_mode=windowed', settings.read_text())
        self.assertIn('language=english', settings.read_text())
        self.assertIn('cinematic_fps=60', settings.read_text())
        self.assertIn('interpolation=on', settings.read_text())
        with patch.object(subprocess, 'run', return_value=subprocess.CompletedProcess([], 0)):
            self.assertEqual(self.entry('--play'), 0, self.err.getvalue())
        self.assertIn('window_mode=fullscreen', settings.read_text())
        self.assertIn('interpolation=on', settings.read_text())
        settings.write_bytes(b'window_mode=windowed\n')
        with patch.object(subprocess, 'run', return_value=subprocess.CompletedProcess([], 0)):
            self.assertEqual(self.entry('--play'), 0, self.err.getvalue())
        self.assertEqual(settings.read_bytes(), b'window_mode=windowed\n')
        settings.write_text('my preferences')
        self.iso.unlink()
        self.prepare()
        self.assertIn('progress 1 Already built', self.out.getvalue().splitlines())
        cache = self.data/'cache/resources'
        (cache/'menu-pc-v5/manifest.json').unlink()
        self.prepare()
        self.assertIn('Menús', self.out.getvalue())
        self.assertTrue((cache/'menu-pc-v5/manifest.json').is_file())
        self.assertEqual(save.read_bytes(), b'old save')
        self.assertEqual(settings.read_text(), 'my preferences')
        self.assertFalse((self.data/'cache/.maxspin-first-play').exists())
        self.assertEqual(game[0].read_bytes(), b'hello')

    def test_r26_resources_are_refreshed_without_reimporting_the_disc(self):
        self.prepare(self.iso)
        self.iso.unlink()
        cache = self.data/'cache/resources'
        record = cache/'ready.json'
        marker = json.loads(record.read_bytes())
        self.assertEqual(marker['version'], 4)
        marker['version'] = 3
        record.write_text(json.dumps(marker), encoding='utf-8')
        layout = cache/'ui-layout-v1/manifest.json'
        current_layout = layout.read_bytes()
        layout.write_bytes(b'{"version":1}')
        saved = self.data/'Saves/slot1'
        saved.write_bytes(b'keep this player')
        source = (self.data/'game/source.json').read_bytes()
        self.prepare()
        self.assertEqual(json.loads(record.read_bytes())['version'], 4)
        self.assertEqual(layout.read_bytes(), current_layout)
        self.assertEqual(saved.read_bytes(), b'keep this player')
        self.assertEqual((self.data/'game/source.json').read_bytes(), source)
        self.prepare()
        self.assertIn('Already built', self.out.getvalue())

    def test_folder_import_and_wrong_copy_leave_good_install_intact(self):
        folder = self.base/'Juego extraído'
        folder.mkdir()
        (folder/'default.xbe').write_bytes(b'hello')
        self.prepare(folder)
        (folder/'default.xbe').write_bytes(b'other')
        self.assertNotEqual(self.entry('--prepare', '--game', str(folder)), 0)
        self.assertIn('wrong-input game ', self.out.getvalue())
        self.assertIn('default.xbe', self.err.getvalue())
        self.assertIn('USA', self.err.getvalue())
        self.assertEqual((folder/'default.xbe').read_bytes(), b'other')
        self.prepare()
        self.assertIn('Already built', self.out.getvalue())

    def test_full_disc_and_folder_have_one_identity_even_with_directory_tables(self):
        table = record('default.xbe', right=7) + record('Media', 36, SECTOR, directory=True)
        blocks = {36: record('intro.xmv', 41, 3).ljust(SECTOR, b'\xff'), 40: b'hello', 41: b'xmv'}
        image(self.iso, table, base=0x18300000, blocks=blocks)
        self.prepare(self.iso)
        folder = self.base/'Top Spin'
        (folder/'Media').mkdir(parents=True)
        (folder/'default.xbe').write_bytes(b'hello')
        (folder/'Media/intro.xmv').write_bytes(b'xmv')
        self.prepare(folder)
        self.assertIn('Already built', self.out.getvalue())
        self.assertEqual(len(list((self.data/'game').rglob('intro.xmv'))), 1)

    def media_check_fixture(self):
        """The supported image, and the same one as pressed on a retail disc."""
        before, after = b'A' * 100, b'B' * 100
        supported = before + bytes.fromhex('e8cafdffff85c0eb') + after
        retail = before + bytes.fromhex('e8cafdffff85c07d') + after
        (self.root/'native-linux/config/original-images.json').write_text(json.dumps(
            {'default.xbe': hashlib.sha256(supported).hexdigest()}))
        self.setup.write_text(self.setup.read_text(encoding='utf-8').replace(
            'b"hello"', repr(supported)), encoding='utf-8')
        self.refresh()
        return supported, retail

    def test_untouched_full_disc_is_accepted_and_shares_the_trimmed_copy(self):
        supported, retail = self.media_check_fixture()
        table = record('default.xbe', size=len(retail))
        image(self.iso, table, base=0x18300000, blocks={40: retail})
        original = hashlib.sha256(self.iso.read_bytes()[0x18300000:]).hexdigest()
        self.prepare(self.iso)
        game, = (self.data/'game').rglob('default.xbe')
        self.assertEqual(game.read_bytes(), supported)
        self.assertEqual(hashlib.sha256(self.iso.read_bytes()[0x18300000:]).hexdigest(), original)
        trimmed = image(self.base/'trimmed.iso', table, blocks={40: supported})
        self.prepare(trimmed)
        self.assertIn('Already built', self.out.getvalue())
        folder = self.base/'extracted'
        folder.mkdir()
        (folder/'default.xbe').write_bytes(retail)
        self.prepare(folder)
        self.assertIn('Already built', self.out.getvalue())
        self.assertEqual((folder/'default.xbe').read_bytes(), retail)
        self.prepare()
        self.assertEqual(len(list((self.data/'game').rglob('default.xbe'))), 1)

    def test_media_check_never_excuses_another_difference(self):
        _, retail = self.media_check_fixture()
        for other in (retail[:-1] + b'C', retail[:107] + b'\x7c' + retail[108:]):
            image(self.iso, record('default.xbe', size=len(other)), blocks={40: other})
            self.assertNotEqual(self.entry('--prepare', '--game='+str(self.iso)), 0)
            self.assertIn('wrong-input game ', self.out.getvalue())
            self.assertFalse(list((self.data/'game').rglob('default.xbe')))

    def test_new_input_does_not_leave_old_completion_marker_on_build_failure(self):
        self.prepare(self.iso)
        folder = self.base/'another'
        folder.mkdir()
        (folder/'default.xbe').write_bytes(b'hello')
        (folder/'extra').write_bytes(b'more')
        # entry() restores sys.modules after each call. On Python 3.10 the
        # package attribute can still refer to the module from a previous call.
        managed = import_module('portable.recomplauncher')
        with patch.object(managed, 'prepare_resources', side_effect=ValueError('interrupted')):
            self.assertNotEqual(self.entry('--prepare', '--game='+str(folder)), 0)
        self.assertFalse((self.data/'cache/resources/ready.json').exists())
        self.prepare()
        self.assertEqual(len(list((self.data/'game').rglob('default.xbe'))), 2)

    def test_reimport_repairs_changed_files_and_preserves_the_edited_copy(self):
        self.prepare(self.iso)
        retained = next((self.data/'game').rglob('default.xbe'))
        retained.write_bytes(b'edits')
        self.assertNotEqual(self.entry('--prepare'), 0)
        self.prepare(self.iso)
        self.assertEqual(retained.read_bytes(), b'hello')
        self.assertEqual(sorted(p.read_bytes() for p in (self.data/'game').rglob('default.xbe')),
                         [b'edits', b'hello'])

    def test_recover_only_owned_scratch_and_serialize_sessions(self):
        from portable.recomplauncher import exclusive, OWNER
        scratch = self.data/'cache/.maxspin-import'
        scratch.mkdir(parents=True)
        item = scratch/'work'
        item.write_bytes(b'unrelated')
        self.assertNotEqual(self.entry('--prepare', '--game='+str(self.iso)), 0)
        self.assertEqual(item.read_bytes(), b'unrelated')
        (scratch/'.maxspin-cache').write_bytes(OWNER)
        warning = StringIO()
        with redirect_stderr(warning), exclusive(self.data) as lock_fd:
            if lock_fd is None:
                self.assertEqual(os.name, 'posix')
                self.assertEqual(warning.getvalue().count('file locking unavailable'), 1)
            else:
                self.assertNotEqual(self.entry('--prepare', '--game='+str(self.iso)), 0)
                self.assertIn('already running', self.err.getvalue())
                self.assertTrue(item.exists())
        self.prepare(self.iso)
        self.assertFalse(scratch.exists())

    def test_desktop_also_accepts_an_extracted_copy_without_modifying_it(self):
        from portable.install import install
        folder = self.base/'Top Spin'
        folder.mkdir()
        (folder/'default.xbe').write_bytes(b'hello')
        (folder/'Media').mkdir()
        (folder/'Media/file').write_bytes(b'original')
        self.setup.write_text('def prepare(*args, **kwargs): pass\n')
        self.refresh()
        destination = self.base/'standalone'
        install(folder, destination, self.root)
        self.assertEqual((destination/'assets/Media/file').read_bytes(), b'original')
        (destination/'assets/Media/file').write_bytes(b'copy')
        self.assertEqual((folder/'Media/file').read_bytes(), b'original')

    @unittest.skipIf(os.name == 'nt', 'Windows junction covered by the path fixtures')
    def test_extracted_folder_rejects_links_and_aliases(self):
        folder = self.base/'folder'
        folder.mkdir()
        (folder/'default.xbe').write_bytes(b'hello')
        link = folder/'outside'
        link.symlink_to(self.iso)
        self.assertNotEqual(self.entry('--prepare', '--game', str(folder)), 0)
        self.assertIn('wrong-input game ', self.out.getvalue())
        link.unlink()
        (folder/'DEFAULT.XBE').write_bytes(b'alias')
        self.assertNotEqual(self.entry('--prepare', '--game', str(folder)), 0)
        self.assertIn('wrong-input game ', self.out.getvalue())

    def test_bad_disc_reports_wrong_input_without_writing_completion(self):
        self.iso.write_bytes(b'unrelated')
        self.assertNotEqual(self.entry('--prepare', '--game='+str(self.iso)), 0)
        self.assertIn('wrong-input game ', self.out.getvalue())
        self.assertFalse((self.data/'cache/resources/ready.json').exists())

    def test_european_edition_identified_by_certificate_even_if_named_usa(self):
        import struct
        header = bytearray(0x300)
        header[:4] = b'XBEH'
        struct.pack_into('<I', header, 0x104, 0x10000)
        struct.pack_into('<I', header, 0x118, 0x10184)
        struct.pack_into('<I', header, 0x184+8, 0x4d530035)
        struct.pack_into('<I', header, 0x184+0xa0, 4)
        path = image(self.base/'USA.iso', record('default.xbe', size=len(header)), blocks={40: header})
        self.assertEqual(self.entry('--prepare', '--game='+str(path)), 3)
        self.assertIn('European', self.err.getvalue())
        self.assertIn('wrong-input game This is the European edition.', self.out.getvalue())
        self.assertIn('USA', self.err.getvalue())
        self.assertIn('wrong-input game ', self.out.getvalue())
        self.assertFalse((self.data/'game/source.json').exists())

    def test_interrupted_preparation_and_retry_use_only_application_scratch(self):
        self.setup.write_text('def prepare(*args,**kw): raise ValueError("interrupted")\n')
        self.refresh()
        self.assertNotEqual(self.entry('--prepare', '--game='+str(self.iso)), 0)
        self.assertNotIn('wrong-input game ', self.out.getvalue())
        self.assertIn('interrupted', self.err.getvalue())
        self.assertFalse((self.data/'cache/resources/ready.json').exists())
        self.assertEqual(len(list((self.data/'game').rglob('default.xbe'))), 1)
        self.assertTrue(self.iso.exists())

    def test_headless_default_works_with_a_read_only_package_and_follows_updates(self):
        # No real home, game, display or AppImage mount. An extracted bundle
        # must work just like an AppImage even with APPIMAGE unset.
        os.environ.pop('RECOMPLAUNCHER_DATA')
        os.environ.pop('RECOMPLAUNCHER')
        user = self.base/'per user data'
        os.environ.update(XDG_DATA_HOME=str(user), LOCALAPPDATA=str(user))
        location = user/'MaxSpin'
        original = {p.relative_to(self.root) for p in self.root.rglob('*')}
        self.prepare(self.iso)
        self.assertTrue((location/'game/source.json').is_file())
        self.assertEqual({p.relative_to(self.root) for p in self.root.rglob('*')}, original)
        self.assertFalse((self.data/'game').exists())
        self.iso.unlink()
        self.root = self.root.rename(self.base/'updated bundle')
        os.environ['APPIMAGE'] = str(self.base/'MaxSpin.AppImage')
        self.prepare()
        with patch.object(subprocess, 'run', return_value=subprocess.CompletedProcess([], 37)) as start:
            self.assertEqual(self.entry('--play'), 37, self.err.getvalue())
            self.assertEqual(Path(start.call_args.kwargs['env']['RECOMPLAUNCHER_DATA']), location)
        self.assertFalse((self.root/'recompdata/game').exists())

    def test_existing_portable_data_remains_in_place_without_an_override(self):
        self.prepare(self.iso)
        os.environ.pop('RECOMPLAUNCHER_DATA')
        os.environ.pop('RECOMPLAUNCHER')
        user = self.base/'per user data'
        os.environ.update(XDG_DATA_HOME=str(user), LOCALAPPDATA=str(user))
        self.iso.unlink()
        self.prepare()
        self.assertFalse(user.exists())
        self.assertTrue((self.data/'game/source.json').is_file())

    def test_explicit_data_wins_even_if_an_old_portable_copy_exists(self):
        self.prepare(self.iso)
        elsewhere = self.base/'launcher data'
        os.environ['RECOMPLAUNCHER_DATA'] = str(elsewhere)
        self.prepare(self.iso)
        self.assertTrue((elsewhere/'game/source.json').is_file())
        self.assertTrue((self.data/'game/source.json').is_file())

    def test_profile_plays_directly_with_managed_data_and_forwards_exit_status(self):
        start = json.loads((ROOT/'recomplauncher.json').read_bytes())['start']
        self.assertEqual(start.get('opens'), 'game')
        # Changing a launcher setting can create the INI before the first import.
        settings = self.data/'Settings/graphics.ini'
        settings.parent.mkdir()
        settings.write_bytes(b'language=french\nwindow_mode=windowed\n')
        self.prepare(self.iso)
        # A short stand-in replaces only the final OS process. Inspect its
        # cwd, arguments and environment as observed by a real child.
        observed = self.base/'observation.json'
        original = subprocess.run
        def run(cmd, **kw):
            if os.name == 'posix' and 'file locking unavailable' not in self.err.getvalue():
                fd = int(kw['env']['MAX_SPIN_LOCK_FD'])
                self.assertEqual(kw['pass_fds'], (fd,))
                self.assertTrue(os.path.samestat(os.fstat(fd), (self.data/'cache/MaxSpin.lock').stat()))
            else:
                self.assertNotIn('MAX_SPIN_LOCK_FD', kw['env'])
                self.assertNotIn('pass_fds', kw)
            if self.platform == 'linux':
                self.assertEqual(kw['env']['LD_LIBRARY_PATH'], str(self.root/'bin'))
                # The stand-in runs the test interpreter. A shared libpython
                # can live outside the system loader's default search path.
                if os.environ.get('LD_LIBRARY_PATH'):
                    kw['env'] = dict(kw['env'], LD_LIBRARY_PATH=os.environ['LD_LIBRARY_PATH'])
            return original([sys.executable, '-c',
                'import json,os,sys; open(sys.argv[1],"w").write(json.dumps('
                '[os.getcwd(),sys.argv[2:],dict(os.environ)])); sys.exit(37)',
                str(observed), *cmd], **kw)
        with patch.object(subprocess, 'run', run):
            self.assertEqual(self.entry(*start['args'], '--controller-family=nintendo'), 37, self.err.getvalue())
        wd, command, env = json.loads(observed.read_text())
        self.assertEqual(Path(wd), self.data/'Logs')
        self.assertEqual(Path(command[command.index('--saves')+1]), self.data/'Saves')
        self.assertEqual(Path(command[command.index('--characters')+1]), self.data/'characters')
        self.assertTrue((Path(command[command.index('--assets')+1])/'default.xbe').is_file())
        self.assertEqual(Path(env['TOPSPIN_GRAPHICS_INI']), self.data/'Settings/graphics.ini')
        self.assertEqual(settings.read_bytes(), b'language=french\nwindow_mode=fullscreen\n')
        self.assertEqual(env['TOPSPIN_CONTROLLER_FAMILY'], 'nintendo')
        for key in ('TEMP', 'TMPDIR', 'XDG_CACHE_HOME', 'RECOMP_SHADER_CACHE'):
            self.assertTrue(Path(env[key]).is_relative_to(self.data/'cache'))
        self.assertTrue((self.data/'Logs/MaxSpin.log').is_file())


if __name__ == '__main__':
    unittest.main()
