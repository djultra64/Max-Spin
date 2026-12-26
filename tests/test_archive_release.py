"""Synthetic contracts for the final release archiving step. Own work: djultra64.

Nothing here opens a game, a real package or a save. On Windows the POSIX
permission bits are simulated; the external mksquashfs tool is always faked.
"""
import contextlib
import hashlib
import importlib.util
import io
import json
import os
from pathlib import Path
import shutil
import stat
import struct
import subprocess
import tarfile
import tempfile
import unittest
from unittest import mock
import zipfile

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('archive_release', ROOT/'tools/archive_release.py')
archive = importlib.util.module_from_spec(spec)
spec.loader.exec_module(archive)

LINUX_FILES = {
    'MaxSpin.sh': (b'#!/usr/bin/env bash\nexec "$root/portable-runtime/MaxSpin-Setup" "$@"\n', 0o755),
    'portable-runtime/MaxSpin-Setup': (b'\x7fELF setup', 0o755),
    'portable-runtime/_internal/libpython.so': (b'library', 0o644),
    'bin/topspin_game': (b'\x7fELF game', 0o755),
    'bin/libexample.so.1': (b'library', 0o644),
    'LICENSE': (b'djultra64 and third parties', 0o644),
    'vendor/xboxrecomp/NOTICE': (b'third-party notice', 0o644),
}
WINDOWS_FILES = {
    'MaxSpin.exe': (b'MZ launcher' + '--prepare\0--play\0--game=\0'.encode('utf-16-le'), 0o644),
    'portable-runtime/MaxSpin-Setup.exe': (b'MZ setup', 0o644),
    'topspin_game.exe': (b'MZ game', 0o644),
    'LICENSE': (b'djultra64 and third parties', 0o644),
}


def fake_runtime():
    """A minimal type-2 runtime: x86-64 ELF header ending at its section table."""
    header = bytearray(64)
    header[:11] = b'\x7fELF\x02\x01\x01\x00AI\x02'
    struct.pack_into('<HH', header, 16, 2, 62)
    struct.pack_into('<Q', header, 40, 64)          # e_shoff
    struct.pack_into('<HH', header, 58, 64, 1)      # e_shentsize, e_shnum
    return bytes(header) + bytes(64)


class Fixture(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        self.modes = {}
        if os.name == 'nt':
            move = os.replace

            def moving(source, target):
                move(source, target)
                if Path(source) in self.modes:
                    self.modes[Path(target)] = self.modes.pop(Path(source))

            for owner, name, fake in ((archive, 'file_mode', self.fake_file_mode),
                                      (archive, 'set_mode', self.fake_set_mode),
                                      (archive.os, 'replace', moving)):
                patcher = mock.patch.object(owner, name, fake)
                patcher.start()
                self.addCleanup(patcher.stop)
        self.runtime = self.root/'runtime-x86_64'
        self.runtime.write_bytes(fake_runtime())
        self.license = self.root/'LICENSE-type2-runtime'
        self.license.write_bytes(b'runtime authors')
        self.tool = self.root/'mksquashfs'
        self.tool.write_bytes(b'never executed')
        self.calls = []
        self.squash_status = 0

    def fake_file_mode(self, path):
        path = Path(path)
        return self.modes.get(path, 0o755 if path.is_dir() else 0o644)

    def fake_set_mode(self, path, mode):
        self.modes[Path(path)] = mode

    def chmod(self, path, mode):
        if os.name == 'nt':
            self.modes[path] = mode
        else:
            path.chmod(mode)

    def staged(self, platform='linux', name='package'):
        """Mimic the directory and manifest written by tools/pack_release.py."""
        package = self.root/name
        files = dict(LINUX_FILES if platform == 'linux' else WINDOWS_FILES)
        files['recomplauncher.json'] = ((ROOT/'recomplauncher.json').read_bytes(), 0o644)
        for relative, (data, mode) in files.items():
            path = package/relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
            self.chmod(path, mode)
        (package/'relink/outputs').mkdir(parents=True)
        for path in [package, *package.rglob('*')]:
            if path.is_dir():
                self.chmod(path, 0o755)
        (package/'RELEASE_MANIFEST.json').write_text(json.dumps(dict(
            version=1, project='Max Spin', author='djultra64', platform=platform,
            files={relative: hashlib.sha256(data).hexdigest() for relative, (data, _) in files.items()})))
        self.chmod(package/'RELEASE_MANIFEST.json', 0o644)
        return package

    def fake_mksquashfs(self, command, **options):
        appdir, output = Path(command[1]), Path(command[2])
        entries = {path.relative_to(appdir).as_posix():
                   (path.read_bytes() if path.is_file() else None, archive.file_mode(path))
                   for path in appdir.rglob('*')}
        self.calls.append(dict(command=command, options=options, entries=entries,
                               root_mode=archive.file_mode(appdir)))
        listing = ''.join('%s %o %s\n' % (name, mode, hashlib.sha256(data or b'').hexdigest())
                          for name, (data, mode) in sorted(entries.items()))
        output.write_bytes(b'hsqs' + listing.encode())
        return subprocess.CompletedProcess(command, self.squash_status, '', 'synthetic failure')

    def build(self, package, output, platform='linux', version='1.2.0', **extra):
        options = dict(extra)
        if platform == 'linux':
            options.setdefault('mksquashfs', self.tool)
            options.setdefault('appimage_runtime', self.runtime)
            options.setdefault('runtime_license', self.license)
        with mock.patch.object(archive.subprocess, 'run', self.fake_mksquashfs):
            return archive.archive(package, platform, version, self.root/output, **options)


class Linux(Fixture):
    def test_tarball_has_the_staged_folder_at_its_root_with_its_permissions(self):
        package = self.staged()
        self.build(package, 'out')
        with tarfile.open(self.root/'out/MaxSpin-v1.2.0-Linux-x64.tar.gz') as tar:
            members = {member.name: member for member in tar.getmembers()}
            expected = {path.relative_to(package).as_posix() for path in package.rglob('*')}
            self.assertEqual(set(members), expected)
            self.assertEqual(tar.extractfile('recomplauncher.json').read(),
                             (ROOT/'recomplauncher.json').read_bytes())
            self.assertTrue(members['relink/outputs'].isdir())
            self.assertEqual(members['MaxSpin.sh'].mode, 0o755)
            self.assertEqual(members['portable-runtime/MaxSpin-Setup'].mode, 0o755)
            self.assertEqual(members['bin/libexample.so.1'].mode, 0o644)
            for member in members.values():
                self.assertEqual((member.uid, member.gid, member.uname, member.gname),
                                 (0, 0, 'root', 'root'))
                self.assertTrue(member.isfile() or member.isdir())
            self.assertEqual(tar.extractfile('LICENSE').read(), LINUX_FILES['LICENSE'][0])

    def test_appimage_is_the_runtime_followed_by_the_same_folder(self):
        package = self.staged()
        self.build(package, 'out')
        image = self.root/'out/MaxSpin-v1.2.0-Linux-x64.AppImage'
        data = image.read_bytes()
        self.assertTrue(data.startswith(fake_runtime() + b'hsqs'))
        self.assertEqual(archive.file_mode(image), 0o755)
        entries = self.calls[0]['entries']
        for path in package.rglob('*'):
            name = path.relative_to(package).as_posix()
            self.assertIn(name, entries)
            if path.is_file():
                self.assertEqual(entries[name], (path.read_bytes(), archive.file_mode(path)))
        extra = set(entries) - {path.relative_to(package).as_posix() for path in package.rglob('*')}
        self.assertEqual(extra, {'AppRun', 'maxspin.desktop', 'maxspin.svg', '.DirIcon',
                                 'licenses', 'licenses/appimage-runtime',
                                 'licenses/appimage-runtime/LICENSE-type2-runtime'})
        self.assertEqual(entries['AppRun'][1], 0o755)
        self.assertNotIn(b'\r', entries['AppRun'][0])
        self.assertEqual(entries['.DirIcon'][0], entries['maxspin.svg'][0])
        self.assertIn(b'Icon=maxspin\n', entries['maxspin.desktop'][0])
        self.assertEqual(self.calls[0]['root_mode'], 0o755)

    def test_mksquashfs_gets_reproducible_arguments_and_no_conflicting_environment(self):
        with mock.patch.dict(os.environ, {'SOURCE_DATE_EPOCH': '1700000000'}):
            self.build(self.staged(), 'out', epoch=1700000000)
        command = self.calls[0]['command']
        self.assertEqual(command[0], str(self.tool.resolve()))
        for flag in ('-noappend', '-all-root', '-no-xattrs'):
            self.assertIn(flag, command)
        self.assertEqual(command[command.index('-comp') + 1], 'gzip')
        self.assertEqual(command[command.index('-mkfs-time') + 1], '1700000000')
        self.assertEqual(command[command.index('-all-time') + 1], '1700000000')
        self.assertNotIn('SOURCE_DATE_EPOCH', self.calls[0]['options']['env'])

    def test_checksums_and_repeat_builds_are_identical(self):
        first = self.staged()
        second = self.staged(name='again')
        os.utime(second/'LICENSE', (1000000000, 1000000000))
        windows = self.staged('windows', 'windows')
        source = self.root/'prepared.tar.gz'
        with tarfile.open(source, 'w:gz') as tar:
            tar.add(first/'LICENSE', arcname='LICENSE')
        sums = self.build(first, 'one', windows_package=windows, source_archive=source)
        self.assertEqual(sums, self.build(second, 'two', windows_package=windows, source_archive=source))
        originals = ['MaxSpin-v1.2.0-Linux-x64.AppImage', 'MaxSpin-v1.2.0-Linux-x64.tar.gz',
                     'MaxSpin-v1.2.0-Windows-x64.zip', 'MaxSpin-v1.2.0-source.tar.gz']
        self.assertEqual((self.root/'one'/originals[3]).read_bytes(), source.read_bytes())
        aliases = ['Max-Spin-v1.2.0-windows-x86_64.zip', 'Max-Spin-v1.2.0-linux-x86_64.tar.gz']
        self.assertEqual(list(sums), originals + aliases)
        self.assertEqual(sums[aliases[0]], sums[originals[2]])
        self.assertEqual(sums[aliases[1]], sums[originals[1]])
        self.assertEqual(sorted(p.name for p in (self.root/'one').iterdir()),
                         sorted([*sums, 'SHA256SUMS', 'SHA256SUMS-RecompLauncher.txt']))
        for filename, group in [('SHA256SUMS', originals), ('SHA256SUMS-RecompLauncher.txt', aliases)]:
            expected = ''.join(f'{sums[name]}  {name}\n' for name in group).encode()
            self.assertEqual((self.root/'one'/filename).read_bytes(), expected)
        for name, checksum in sums.items():
            data = (self.root/'one'/name).read_bytes()
            self.assertEqual(hashlib.sha256(data).hexdigest(), checksum)
            self.assertEqual(data, (self.root/'two'/name).read_bytes())

    def test_lost_execute_permissions_are_refused(self):
        for index, relative in enumerate(('MaxSpin.sh', 'portable-runtime/MaxSpin-Setup', 'bin/topspin_game')):
            with self.subTest(relative):
                package = self.staged(name='package%d' % index)
                self.chmod(package/relative, 0o644)
                with self.assertRaisesRegex(ValueError, 'execut'):
                    self.build(package, 'out')
                self.assertFalse((self.root/'out').exists())

    def test_crlf_entry_script_is_refused(self):
        package = self.staged()
        data = LINUX_FILES['MaxSpin.sh'][0].replace(b'\n', b'\r\n')
        (package/'MaxSpin.sh').write_bytes(data)
        manifest = json.loads((package/'RELEASE_MANIFEST.json').read_text())
        manifest['files']['MaxSpin.sh'] = hashlib.sha256(data).hexdigest()
        (package/'RELEASE_MANIFEST.json').write_text(json.dumps(manifest))
        with self.assertRaisesRegex(ValueError, 'CRLF'):
            self.build(package, 'out')

    def test_missing_or_unsuitable_appimage_inputs_are_refused(self):
        package = self.staged()
        for name in ('mksquashfs', 'appimage_runtime', 'runtime_license'):
            with self.subTest(missing=name), self.assertRaisesRegex(ValueError, 'AppImage'):
                self.build(package, 'out', **{name: None})
        for label, data in (('not ELF', b'MZ' + bytes(126)),
                            ('not type 2', fake_runtime().replace(b'AI\x02', b'AI\x01')),
                            ('trailing payload', fake_runtime() + b'hsqs'),
                            ('not x86-64', fake_runtime()[:18] + b'\xb7\x00' + fake_runtime()[20:])):
            with self.subTest(label):
                self.runtime.write_bytes(data)
                with self.assertRaisesRegex(ValueError, 'runtime'):
                    self.build(package, 'out')
                self.assertFalse((self.root/'out').exists())

    def test_failed_mksquashfs_leaves_nothing_behind(self):
        package = self.staged()
        self.squash_status = 1
        before = sorted(p.name for p in self.root.iterdir())
        with self.assertRaisesRegex(ValueError, 'synthetic failure'):
            self.build(package, 'out')
        self.assertEqual(sorted(p.name for p in self.root.iterdir()), before)

    def test_package_may_not_already_hold_an_appimage_launcher_file(self):
        package = self.staged()
        (package/'AppRun').write_bytes(b'other')
        manifest = json.loads((package/'RELEASE_MANIFEST.json').read_text())
        manifest['files']['AppRun'] = hashlib.sha256(b'other').hexdigest()
        (package/'RELEASE_MANIFEST.json').write_text(json.dumps(manifest))
        with self.assertRaisesRegex(ValueError, 'AppRun'):
            self.build(package, 'out')


class Windows(Fixture):
    def test_zip_has_the_staged_folder_at_its_root(self):
        package = self.staged('windows')
        sums = self.build(package, 'out', 'windows')
        name = 'MaxSpin-v1.2.0-Windows-x64.zip'
        alias = 'Max-Spin-v1.2.0-windows-x86_64.zip'
        self.assertEqual(list(sums), [name, alias])
        self.assertEqual({p.name for p in (self.root/'out').iterdir()},
                         {name, alias, 'SHA256SUMS', 'SHA256SUMS-RecompLauncher.txt'})
        self.assertEqual((self.root/'out'/name).read_bytes(), (self.root/'out'/alias).read_bytes())
        self.assertEqual(sums[name], sums[alias])
        self.assertEqual(hashlib.sha256((self.root/'out'/name).read_bytes()).hexdigest(), sums[name])
        with zipfile.ZipFile(self.root/'out'/name) as bundle:
            self.assertIsNone(bundle.testzip())
            expected = {path.relative_to(package).as_posix() + ('/' if path.is_dir() else '')
                        for path in package.rglob('*')}
            self.assertEqual(set(bundle.namelist()), expected)
            self.assertEqual(bundle.read('recomplauncher.json'), (ROOT/'recomplauncher.json').read_bytes())
            self.assertEqual(bundle.read('MaxSpin.exe'), WINDOWS_FILES['MaxSpin.exe'][0])
        self.assertEqual(self.calls, [])

    def test_repeat_builds_are_identical(self):
        first = self.staged('windows')
        second = self.staged('windows', 'again')
        os.utime(second/'LICENSE', (1000000000, 1000000000))
        self.assertEqual(self.build(first, 'one', 'windows'), self.build(second, 'two', 'windows'))


class Refusals(Fixture):
    def test_previous_release_output_is_never_touched(self):
        package = self.staged('windows')
        previous = self.root/'out'
        previous.mkdir()
        (previous/'older.zip').write_bytes(b'previous release')
        with self.assertRaisesRegex(ValueError, 'new'):
            self.build(package, 'out', 'windows')
        self.assertEqual([p.name for p in previous.iterdir()], ['older.zip'])
        self.assertEqual((previous/'older.zip').read_bytes(), b'previous release')

    def test_output_inside_the_package_is_refused(self):
        package = self.staged('windows')
        with self.assertRaisesRegex(ValueError, 'outside'):
            self.build(package, 'package/release', 'windows')
        self.assertFalse((package/'release').exists())

    def test_anything_differing_from_the_manifest_is_refused(self):
        def add(package, relative):
            (package/relative).parent.mkdir(parents=True, exist_ok=True)
            (package/relative).write_bytes(b'private')
        cases = (('unlisted', lambda p: add(p, 'Saves/slot')),
                 ('unlisted', lambda p: add(p, 'disc.xiso')),
                 ('recompdata', lambda p: (p/'recompdata').mkdir()),
                 ('changed', lambda p: (p/'LICENSE').write_bytes(b'edited')),
                 ('missing', lambda p: (p/'LICENSE').unlink()))
        for index, (message, damage) in enumerate(cases):
            with self.subTest(index=index, message=message):
                package = self.staged('windows', 'package%d' % index)
                damage(package)
                with self.assertRaisesRegex(ValueError, message):
                    self.build(package, 'out', 'windows')
                self.assertFalse((self.root/'out').exists())

    def test_platform_must_match_the_manifest(self):
        with self.assertRaisesRegex(ValueError, 'platform'):
            self.build(self.staged('windows'), 'out', 'linux')

    def test_profile_that_does_not_name_the_entry_point_is_refused(self):
        package = self.staged('windows')
        profile = json.loads((package/'recomplauncher.json').read_text(encoding='utf-8'))
        profile['start']['program'] = ['Other.exe']
        data = json.dumps(profile).encode()
        (package/'recomplauncher.json').write_bytes(data)
        manifest = json.loads((package/'RELEASE_MANIFEST.json').read_text())
        manifest['files']['recomplauncher.json'] = hashlib.sha256(data).hexdigest()
        (package/'RELEASE_MANIFEST.json').write_text(json.dumps(manifest))
        with self.assertRaisesRegex(ValueError, 'RecompLauncher'):
            self.build(package, 'out', 'windows')

    def test_version_must_be_safe_for_a_release_file_name(self):
        package = self.staged('windows')
        for version in ('', '../1.0', 'v1.0.0', '1.0.0 final', '1.0.0-debug', '1.0.0-source'):
            with self.subTest(version=version), self.assertRaisesRegex(ValueError, 'version'):
                self.build(package, 'out', 'windows', version)
        manifest = package/'RELEASE_MANIFEST.json'
        manifest.write_text(json.dumps(json.loads(manifest.read_bytes()) | {'release': '1.2.0'}))
        with self.assertRaisesRegex(ValueError, 'manifest release.*1.2.0.*--version 1.2.1'):
            self.build(package, 'out', 'windows', '1.2.1')
        self.assertFalse((self.root/'out').exists())
        self.build(package, 'out', 'windows', '1.2.0')

    def test_links_are_refused(self):
        package = self.staged('windows')
        try:
            (package/'linked').symlink_to(package/'LICENSE')
        except OSError:
            self.skipTest('this host does not permit symbolic links')
        with self.assertRaisesRegex(ValueError, 'link'):
            self.build(package, 'out', 'windows')

    def test_command_line_reports_a_refusal_without_a_traceback(self):
        errors = io.StringIO()
        with contextlib.redirect_stderr(errors), self.assertRaises(SystemExit) as result:
            archive.main(['--package', str(self.root/'absent'), '--platform', 'windows',
                          '--version', '1.2.0', '--output', str(self.root/'out')])
        self.assertEqual(result.exception.code, 2)
        self.assertIn('Max Spin archiving failed', errors.getvalue())


class AppRun(unittest.TestCase):
    @unittest.skipUnless(shutil.which('sh'), 'needs a POSIX shell')
    def test_runs_its_neighbour_entry_point_without_appimage_variables(self):
        source = (ROOT/'tools/appimage/AppRun').read_bytes().replace(b'\r\n', b'\n')
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            folder = root/'unpacked game'
            folder.mkdir()
            (folder/'AppRun').write_bytes(source)
            (folder/'MaxSpin.sh').write_bytes(b'#!/bin/sh\nprintf "%s\\n" game "$@"\n')
            for name in ('AppRun', 'MaxSpin.sh'):
                (folder/name).chmod(0o755)
            environment = {key: value for key, value in os.environ.items()
                           if key not in ('APPIMAGE', 'APPDIR')}
            # A parent AppImage may leak its own values; neither may redirect us.
            environment.update(APPIMAGE='/nowhere/parent.AppImage', APPDIR='/nowhere/parent')
            result = subprocess.run([shutil.which('sh'), (folder/'AppRun').as_posix(),
                                     '--play', 'two words'], cwd=root, env=environment,
                                    capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stdout.splitlines(), ['game', '--play', 'two words'])


if __name__ == '__main__':
    unittest.main()
