"""Cross-platform launcher settings, renderer and on-disk round trip. djultra64."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
NATIVE = ROOT / 'native-linux/src'
WINDOWS = ROOT / 'windows/native/src'
PROFILE = json.loads((ROOT / 'recomplauncher.json').read_bytes())
DEFAULTS = PROFILE['config'][0]['ensure']
INTERPOLATION = next(s for s in PROFILE['settings'] if s['id'] == 'interpolation')


class VideoSettings(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        compiler = os.environ.get('CC') or ('clang' if sys.platform == 'win32' else 'cc')
        if not shutil.which(compiler):
            raise unittest.SkipTest('Native C compiler required')
        output = tempfile.TemporaryDirectory()
        cls.addClassCleanup(output.cleanup)
        cls.binary = Path(output.name) / ('video.exe' if os.name == 'nt' else 'video')
        if os.name == 'nt':
            adapter = ['-include', WINDOWS / 'host_windows.h', WINDOWS / 'graphics_settings_windows.c']
        else:
            adapter = [NATIVE / 'graphics_settings_posix.c']
        subprocess.run([compiler, '-std=gnu11', '-Wall', '-Wextra',
                        '-I', NATIVE, '-I', ROOT / 'vendor/xboxrecomp/src', *adapter,
                        ROOT / 'tests/pc_video_settings.c', NATIVE / 'render_config.c',
                        NATIVE / 'graphics_settings.c', NATIVE / 'native_graphics.c',
                        '-o', cls.binary], check=True)

    def setUp(self):
        output = tempfile.TemporaryDirectory()
        self.addCleanup(output.cleanup)
        self.base = Path(output.name)
        self.ini = self.base / 'graphics.ini'
        self.environment = {k: v for k, v in os.environ.items() if not k.startswith(('TOPSPIN_', 'RECOMP_'))}

    def launch(self, values, height, raster, factor=1, mode=0, **overrides):
        text = ''.join(f'{k}={v}\n' for k, v in (DEFAULTS | values).items())
        self.ini.write_bytes(text.encode('ascii'))
        env = dict(self.environment, TOPSPIN_GRAPHICS_INI=str(self.ini), **overrides)
        result = subprocess.run([self.binary], capture_output=True, text=True, cwd=self.base, env=env)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(list(map(int, result.stdout.split())), [height // 9 * 16, height, raster, factor, mode])
        self.assertEqual(self.ini.read_bytes(), text.encode('ascii'), 'startup must not overwrite preferences')

    def test_interpolation_legacy_choices_and_overrides(self):
        self.assertEqual(INTERPOLATION['defaults'], {'interpolation': 'pan'})
        self.assertEqual([s['set'] for s in INTERPOLATION['choices']],
                         [{'interpolation': name} for name in ('on', 'pan', 'off')])
        for line, variable, expected in (('', None, 'pan'), ('interpolation=pan\n', None, 'pan'),
                                         ('interpolation=off\n', None, 'not set'), ('interpolation=on\n', None, '1'),
                                         ('', '0', '0'), ('interpolation=off\n', '1', '1')):
            with self.subTest(line=line.strip(), variable=variable):
                text = ''.join(f'{k}={v}\n' for k, v in DEFAULTS.items()) + line
                self.ini.write_bytes(text.encode('ascii'))
                env = dict(self.environment, TOPSPIN_GRAPHICS_INI=str(self.ini))
                if variable is not None:
                    env['TOPSPIN_INTERP'] = variable
                result = subprocess.run([self.binary, 'interpolation'], capture_output=True, text=True, cwd=self.base, env=env)
                self.assertEqual((result.returncode, result.stdout.strip()), (0, expected), result.stderr)
                self.assertEqual(self.ini.read_bytes(), text.encode('ascii'))

    def test_menu_changes_only_the_next_session(self):
        values = DEFAULTS | {'language': 'french', 'cinematic_fps': 'original'}
        old = ''.join(f'{k}={v}\n' for k, v in values.items()).encode('ascii')
        self.ini.write_bytes(old)
        session = self.base / 'session.ini'
        session.write_bytes(old + b'interpolation=on\n')
        env = dict(self.environment, TOPSPIN_GRAPHICS_INI=str(self.ini),
                   TOPSPIN_SESSION_RENDER_INI=str(session))
        result = subprocess.run([self.binary, 'menu'], capture_output=True, text=True, cwd=self.base, env=env)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(session.read_bytes(), old + b'interpolation=on\n')
        saved = dict(line.split('=', 1) for line in self.ini.read_text().splitlines()
                     if line and not line.startswith('#'))
        self.assertEqual(saved, values | {'interpolation': 'off'})

    def test_every_resolution_and_ssaa_pair_matches_the_profile(self):
        options = next(setting for setting in PROFILE['settings'] if 'resolution_height' in setting.get('defaults', {}))
        for choice in options['choices']:
            with self.subTest(choice=choice['label']):
                value = choice['set']
                height = int(value['resolution_height'])
                self.launch(value, height, height * (2 if value['aa'] == 'ssaa2x2' else 1))

    def test_device_limits_cover_menu_and_scene_without_resizing_or_rewriting(self):
        heights = (720, 900, 1080, 1440, 1800, 2160)
        options = next(s for s in PROFILE['settings'] if 'resolution_height' in s.get('defaults', {}))
        for choice in options['choices']:
            values = DEFAULTS | choice['set']
            data = ''.join(f'{k}={v}\n' for k, v in values.items()).encode('ascii')
            self.ini.write_bytes(data)
            env = dict(self.environment, TOPSPIN_GRAPHICS_INI=str(self.ini))
            h = int(values['resolution_height'])
            ssaa = values['aa'] == 'ssaa2x2'
            for mw, mh in ((15360, 4320), (15359, 4320), (15360, 4319), (8192, 4096), (7680, 2160), (7679, 2160), (4096, 4096),
                           (5120, 1440), (8192, 1000), (2560, 720), (2559, 4096), (8192, 719)):
                with self.subTest(choice=choice['label'], mw=mw, mh=mh):
                    run = subprocess.run([self.binary, 'fit', str(mw), str(mh)], capture_output=True,
                                         text=True, cwd=self.base, env=env)
                    self.assertEqual(run.returncode, 0, run.stderr)
                    actual = list(map(int, run.stdout.split()))
                    self.assertEqual(self.ini.read_bytes(), data)
                    limit = min(mw * 9 // 32, mh)
                    base = max((v for v in heights if v <= min(h, limit)), default=0)
                    keep = ssaa and h * 2 <= limit
                    raster = base * (2 if keep else 1)
                    exact = base == h and keep == ssaa
                    expected = [h // 9 * 16, h, raster // 9 * 16, raster, base, int(keep), int(exact)]
                    self.assertEqual(actual, expected if base else [0])
                    self.assertEqual('Admission limit' in run.stderr, not exact)

    def test_device_budget_accounts_for_depth_alignment_and_shared_attachments(self):
        heights = (720, 900, 1080, 1440, 1800, 2160)
        env = dict(self.environment, TOPSPIN_GRAPHICS_INI=str(self.ini))
        for h, aa in ((2160, 'guest'), (1080, 'ssaa2x2'), (2160, 'ssaa2x2')):
            values = DEFAULTS | dict(resolution_height=h, aa=aa)
            data = ''.join(f'{k}={v}\n' for k, v in values.items()).encode('ascii')
            self.ini.write_bytes(data)
            for depth, pad in ((4, 0), (4, 65536), (8, 32768)):
                def size(lines):
                    extra = 2 if lines > 2160 else 0
                    return lines * (lines // 9 * 16) * ((6 + extra) * 4 + 4 * depth) + pad * (8 + extra)
                target = h * (2 if aa == 'ssaa2x2' else 1)
                for budget, extended in ((size(2160), 0), (size(2160) - 1, size(4320)),
                                         (128 << 20, 0), (size(720), 0), (size(720) - 1, 0),
                                         (size(2160), size(4320)), (size(2160), size(4320) - 1),
                                         (size(4320), 0), (size(4320), size(4320) - 1)):
                    with self.subTest(h=h, aa=aa, depth=depth, pad=pad, budget=budget, extended=extended):
                        run = subprocess.run([self.binary, 'fit', '15360', '4320', str(budget),
                                              str(depth), str(pad), str(extended)], cwd=self.base, env=env,
                                             text=True, capture_output=True)
                        self.assertEqual(run.returncode, 0, run.stderr)
                        base = max((v for v in heights if v <= h and size(v) <= budget), default=0)
                        limit = (extended or budget) if target > 2160 else budget
                        keep = base == h and aa == 'ssaa2x2' and limit >= size(target)
                        raster = base * (2 if keep else 1)
                        expected = [h // 9 * 16, h, raster // 9 * 16, raster, base,
                                    int(keep), int(raster == target)]
                        self.assertEqual(list(map(int, run.stdout.split())), expected if base else [0])
                        self.assertEqual(self.ini.read_bytes(), data)

    def test_unsupported_saved_aa_does_not_prevent_start_or_drop_the_resolution(self):
        for height in (1440, 1800, 2160):
            for aa in ('off', 'msaa2', 'msaa4', 'msaa8'):
                with self.subTest(height=height, aa=aa):
                    self.launch(dict(resolution_height=height, aa=aa, filter2d='superxbr2x',
                                     window_mode='fullscreen'), height, height, 2, 1)

    def test_session_pin_preserves_supersampling_above_4k(self):
        self.launch(dict(aa='ssaa2x2'), 2160, 4320, TOPSPIN_SESSION_INTERNAL_HEIGHT='2160')

    def test_unimplemented_cap_does_not_change_render_size(self):
        self.launch(dict(resolution_height=900, frame_cap=120), 900, 900)

    def test_default_and_saved_ini_are_self_documenting(self):
        subprocess.run([self.binary, 'write'], cwd=self.base, env=self.environment, check=True)
        lines = self.ini.read_text().splitlines()
        options = {}
        for i, line in enumerate(lines):
            if '=' in line and not line.startswith(('#', ';')):
                self.assertTrue(i and lines[i - 1].startswith('# '), line)
                key, value = line.split('=')
                options[key] = value
        # Keep optional keys out of ensure for older workers.
        self.assertNotIn('language', DEFAULTS)
        self.assertNotIn('cinematic_fps', DEFAULTS)
        self.assertNotIn('interpolation', DEFAULTS)
        self.assertEqual(options, DEFAULTS | {'language': 'english', 'cinematic_fps': '60', 'interpolation': 'on'})
        from portable.install import write_initial_graphics
        installed = self.base / 'installation'
        (installed / 'Settings').mkdir(parents=True)
        write_initial_graphics(installed)
        settings = installed / 'Settings/graphics.ini'
        self.assertEqual(settings.read_bytes(), self.ini.read_bytes())
        settings.write_bytes(b'user preferences')
        write_initial_graphics(installed, fullscreen=True)
        self.assertEqual(settings.read_bytes(), b'user preferences')


if __name__ == '__main__':
    unittest.main()
