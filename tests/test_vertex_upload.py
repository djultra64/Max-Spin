"""CPU-only differential tests for the Vulkan vertex upload. Own work: djultra64."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]


class VertexUpload(unittest.TestCase):
    def test_formats_and_windows(self):
        available = [cc for cc in ('clang', 'gcc') if shutil.which(cc)]
        if not available:
            self.skipTest('C compiler required')
        for cc in available:
            with self.subTest(cc=cc), tempfile.TemporaryDirectory() as folder:
                exe = Path(folder) / ('vertex.exe' if os.name == 'nt' else 'vertex')
                subprocess.run([cc, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                                '-I', ROOT / 'vendor/xboxrecomp/src',
                                ROOT / 'native-linux/tests/vertex_upload.c', '-o', exe],
                               check=True, cwd=folder)
                result = subprocess.run([exe], capture_output=True, text=True,
                                        cwd=folder, timeout=30, check=True)
                self.assertIn('PASS 3072 vertex upload cases', result.stdout)
