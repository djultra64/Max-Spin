"""GPU selection with synthetic adapter metadata. Own work by djultra64."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class GpuSelection(unittest.TestCase):
    def test_raphael_and_ordered_mesh_upload(self):
        compiler = shutil.which('clang') or shutil.which('gcc')
        if not compiler:
            self.skipTest('C compiler required')
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / ('mesh.exe' if os.name == 'nt' else 'mesh')
            subprocess.run([compiler, '-std=c11', '-Wall', '-Wextra', '-Werror',
                            '-I', ROOT / 'vendor/xboxrecomp/src/d3d',
                            ROOT / 'native-linux/tests/mesh_upload.c', '-o', exe],
                           cwd=tmp, check=True)
            subprocess.run([exe], cwd=tmp, check=True, timeout=10)

    def test_physical_graphics_and_present(self):
        compilers = [cc for cc in ('clang', 'gcc') if shutil.which(cc)]
        if not compilers:
            self.skipTest('C compiler required')
        available = 0
        for cc in compilers:
            # Build-only environments can run this test without a Vulkan loader.
            flags = []
            if os.environ.get('VULKAN_SDK'):
                flags.extend(['-I', str(Path(os.environ['VULKAN_SDK']) / 'Include')])
            probe = subprocess.run([cc, *flags, '-E', '-x', 'c', '-'],
                                   input=b'#include <vulkan/vulkan.h>\n', capture_output=True)
            if probe.returncode:
                continue
            available += 1
            with self.subTest(cc=cc), tempfile.TemporaryDirectory() as tmp:
                exe = Path(tmp) / ('gpu.exe' if os.name == 'nt' else 'gpu')
                subprocess.run([cc, *flags, '-std=c11', '-Wall', '-Wextra', '-Werror',
                                '-I', ROOT / 'vendor/xboxrecomp/src/d3d',
                                ROOT / 'native-linux/tests/pc_gpu.c', '-o', exe],
                               cwd=tmp, check=True)
                run = subprocess.run([exe], capture_output=True, text=True, timeout=10, cwd=tmp)
                self.assertEqual(run.returncode, 0, run.stderr)
                self.assertIn('PASS 19 GPU selection cases', run.stdout)
        if not available:
            self.skipTest('Vulkan development headers required')
