"""Wayland-only and mixed Linux launcher contracts. Own work: djultra64."""
import importlib.util
import os
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

SPEC = importlib.util.spec_from_file_location(
    'maxspin_window_owner_test', Path(__file__).resolve().parents[1]/'window_owner.py')
owner = importlib.util.module_from_spec(SPEC)
# The supervisor's RLIMIT_FSIZE query runs only on Linux. Mock its boundary
# here so that driver choice is testable in the Windows source checkout too.
if os.name == 'nt':
    with patch.dict(sys.modules, resource=object()):
        SPEC.loader.exec_module(owner)
else:
    SPEC.loader.exec_module(owner)


class WaylandStartup(unittest.TestCase):
    def session(self, **env):
        return owner.PersistentWindow(Path('bin'), {'TOPSPIN_PERSISTENT_WINDOW': '1',
            'TOPSPIN_PARENT_X11_WINDOW': '234', **env}, video_executable=Path('bin/menu'))

    def test_native_wayland_without_x11_uses_each_worker_window(self):
        for wayland in ({'WAYLAND_DISPLAY': 'wayland-1'}, {'WAYLAND_SOCKET': '42'},
                        {'WAYLAND_DISPLAY': 'wayland-2', 'DISPLAY': ''},
                        {'DISPLAY': ':1', 'SDL_VIDEO_DRIVER': 'wayland'},
                        {'DISPLAY': ':1', 'SDL_VIDEODRIVER': 'wayland'}):
            with self.subTest(env=wayland), patch.object(owner, 'video_query_capable', return_value=True), \
                    patch.object(owner, 'query_video_size', return_value=(3840, 2160)) as query, \
                    patch.object(owner.subprocess, 'Popen', side_effect=AssertionError('spawned X11')), \
                    patch.object(owner.subprocess, 'run') as child:
                child.return_value.returncode = 37
                with self.session(**wayland) as win:
                    self.assertFalse(win.enabled)
                    self.assertNotIn('TOPSPIN_PARENT_X11_WINDOW', win.environment)
                    self.assertEqual(win.environment['SDL_VIDEO_DRIVER'], 'wayland')
                    self.assertEqual(win.environment['SDL_VIDEODRIVER'], 'wayland')
                    self.assertEqual(win.environment['TOPSPIN_PERSISTENT_WINDOW'], '0')
                    self.assertEqual(win.session_height, 2160)
                    self.assertEqual(win.environment['TOPSPIN_WINDOW_WIDTH'], '3840')
                    self.assertIsNone(win.close_status())
                    self.assertEqual(win.run(['bin/career'], win.environment.copy()), 37)
                    child.assert_called_once()
                    query.assert_called_once()

    def test_keep_x11_owner_when_available_or_selected(self):
        for env in ({'DISPLAY': ':3'}, {'DISPLAY': ':3', 'WAYLAND_DISPLAY': 'wayland-3'},
                    {'WAYLAND_DISPLAY': 'wayland-3', 'SDL_VIDEO_DRIVER': 'x11',
                     'SDL_VIDEODRIVER': 'wayland'}):
            with self.subTest(env=env):
                self.assertTrue(self.session(**env).enabled)

    def test_nonpersistent_diagnostics_do_not_start_a_host_or_probe(self):
        env = {'TOPSPIN_PERSISTENT_WINDOW':'0', 'WAYLAND_DISPLAY':'wayland-0'}
        with patch.object(owner, 'video_query_capable', side_effect=AssertionError('queried worker')):
            with owner.PersistentWindow(Path('bin'), env, Path('bin/menu')) as win:
                self.assertFalse(win.enabled)
                self.assertEqual(win.environment, env)
                self.assertIsNone(win.session_height)
