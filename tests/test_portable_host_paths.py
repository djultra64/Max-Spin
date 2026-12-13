"""System home prefix and bundle font selection. Own work: djultra64."""
import os
from pathlib import Path, PurePosixPath
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock


class SystemHome(unittest.TestCase):
    def test_only_system_home_can_relocate_a_linux_prefix(self):
        from portable import host_paths as paths
        typed = PurePosixPath('/home/player/Max Spin')
        real = PurePosixPath('/var/home/player/Max Spin')
        with (mock.patch.object(paths, 'sys', SimpleNamespace(platform='linux')),
              mock.patch.object(paths, 'Path', PurePosixPath),
              mock.patch.object(paths.os, 'lstat', return_value=SimpleNamespace(st_uid=0)) as info,
              mock.patch.object(paths.os, 'readlink', return_value='var/home') as target):
            self.assertEqual(paths.system_home(typed), real)
            target.return_value='/var/home'
            self.assertEqual(paths.system_home(typed), real)
            for path in ('/home', '/home/../elsewhere', '/home2/player', '/mnt/home/player'):
                self.assertEqual(paths.system_home(PurePosixPath(path)), PurePosixPath(path))
            # User namespaces can remap both the local user and host root.
            for owner in (0, 1000, 65534):
                info.return_value.st_uid=owner
                target.return_value='var/home'
                self.assertEqual(paths.system_home(typed), real)
                for alias in ('/mnt/shared','/var/home2','../var/home','var/home/../tmp','/var/home/player'):
                    target.return_value=alias
                    self.assertEqual(paths.system_home(typed), typed)
            target.side_effect=OSError()
            self.assertEqual(paths.system_home(typed), typed)

    @unittest.skipUnless(os.name=='posix', 'real POSIX symlink test')
    def test_a_link_below_home_still_fails(self):
        from portable.install import validate_destination
        from portable.xdvdfs import XboxFolder, InvalidXboxISO
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            (root/'download').mkdir()
            (root/'player').mkdir()
            (root/'player'/'linked').symlink_to(root/'download', target_is_directory=True)
            with self.assertRaises(ValueError):
                validate_destination(root/'player'/'linked'/'install', root/'payload')
            with self.assertRaises(InvalidXboxISO):
                XboxFolder(root/'player'/'linked')


class WindowsRuntimeLibraries(unittest.TestCase):
    def test_python_dependencies_match_the_freezing_interpreter(self):
        from tools.build_portable import windows_python_libraries
        with tempfile.TemporaryDirectory() as temp:
            bundle = Path(temp)/'bundle'
            internal = bundle/'_internal'
            dlls = Path(temp)/'python/DLLs'
            internal.mkdir(parents=True)
            dlls.mkdir(parents=True)
            for name in ('libssl-3-x64.dll','libcrypto-3-x64.dll','libffi-8.dll'):
                (internal/name).write_bytes(b'compiler library')
                (dlls/name).write_bytes(b'python library')
            (dlls/'unrelated.dll').touch()
            (internal/'other.dll').write_bytes(b'keep')
            windows_python_libraries(bundle, dlls.parent)
            for name in ('libssl-3-x64.dll','libcrypto-3-x64.dll','libffi-8.dll'):
                self.assertEqual((internal/name).read_bytes(), b'python library')
            self.assertEqual((internal/'other.dll').read_bytes(), b'keep')
            self.assertFalse((internal/'unrelated.dll').exists())
            self.assertTrue((bundle/'licenses/OpenSSL/LICENSE.txt').read_text().strip().startswith('Apache'))
            self.assertIn('Anthony Green', (bundle/'licenses/libffi/LICENSE.txt').read_text())


class DesktopFonts(unittest.TestCase):
    def test_use_system_font_stack_only_in_the_linux_bundle(self):
        from tools.build_portable import desktop_fonts
        with tempfile.TemporaryDirectory() as temp:
            bundle=Path(temp)
            folder=bundle/'_internal'
            folder.mkdir()
            for name in ('libfontconfig.so.1','libfreetype.so.6','libQt6Core.so.6'):
                (folder/name).touch()
            desktop_fonts(bundle,'windows')
            self.assertEqual(len(list(folder.iterdir())),3)
            desktop_fonts(bundle,'linux')
            self.assertEqual([p.name for p in folder.iterdir()],['libQt6Core.so.6'])
            desktop_fonts(bundle,'linux')
