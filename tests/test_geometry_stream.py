"""Native geometry spans under both compilers. Own work: djultra64."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class GeometryStream(unittest.TestCase):
    def test_packet_boundaries(self):
        compilers = [cc for cc in ('clang', 'gcc') if shutil.which(cc)]
        if not compilers:
            self.skipTest("C compiler required")
        env = {k: v for k, v in os.environ.items() if not k.startswith(('RECOMP_', 'TOPSPIN_'))}
        env.update(RECOMP_PB_EXEC='1')
        for cc in compilers:
            with self.subTest(cc=cc), tempfile.TemporaryDirectory() as tmp:
                probe = Path(tmp) / ('geometry.exe' if os.name == 'nt' else 'geometry')
                sdk = ROOT / 'vendor/xboxrecomp/src'
                subprocess.run([cc, '-std=gnu11', '-O2', '-Wall', '-Wextra',
                                '-I', sdk, '-I', sdk / 'kernel', '-I', sdk / 'd3d',
                                ROOT / 'native-linux/tests/geometry_stream.c', '-o', probe],
                               check=True, cwd=tmp)
                for survey in (False, True):
                    with self.subTest(survey=survey):
                        options = dict(env, RECOMP_PB_SCAN="1") if survey else env
                        result = subprocess.run([probe], cwd=tmp, env=options, capture_output=True,
                                                timeout=35, text=True)
                        self.assertEqual(result.returncode, 0, result.stderr)
                        self.assertIn('PASS 8192 split packets', result.stdout)
