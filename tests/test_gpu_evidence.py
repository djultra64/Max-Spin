"""The graphics test suite must identify each hardware device. djultra64."""
import importlib.util
import re
from pathlib import Path
import unittest


path = Path(__file__).resolve().parents[1] / 'native-linux/tests/gpu_evidence.py'
spec = importlib.util.spec_from_file_location('gpu_evidence', path)
checks = importlib.util.module_from_spec(spec)
spec.loader.exec_module(checks)


class GpuEvidence(unittest.TestCase):
    card = '[PC-GPU] discrete adapter=Test GPU (RADV) vendor=1002 device=42ab driver=00408000 queue=2'
    integrated = '[PC-GPU] integrated adapter=Some GPU vendor=8086 device=0011 driver=00000010 queue=0'

    def test_standalone_linux_raster_runner_links_the_same_probes_as_cmake(self):
        frontend = path.parents[1]
        cmake = (frontend / 'CMakeLists.txt').read_text(encoding='utf-8')
        flags = cmake.split('target_link_options(topspin_vulkan_replay_raster PRIVATE', 1)[1].split(')', 1)[0]
        runner = (path.parent / 'run_vulkan_replay_raster.sh').read_text(encoding='utf-8')
        wrappers = r'--wrap=(vk\w+)'
        self.assertEqual(set(re.findall(wrappers, runner)), set(re.findall(wrappers, flags)))
        for case in ('window-*', 'limit-*', 'gpu-pacing'):
            self.assertIn(case, runner)

    def test_real_adapter_types_and_multiple_workers(self):
        data = 'work\n' + self.card + '\n[worker] ' + self.integrated + '\n'
        self.assertEqual(checks.hardware('render', data, 2), [self.card, self.integrated])

    def test_each_worker_must_name_hardware(self):
        for data in ('', 'PASS', self.card, self.card + '\n' + self.card.replace('discrete', 'cpu'),
                     self.card + '\n' + self.integrated.split(' driver=')[0]):
            with self.subTest(data=data), self.assertRaisesRegex(RuntimeError, 'render'):
                checks.hardware('render', data, 2)

    def test_mixed_output_or_diagnostics_fail_despite_a_hardware_line(self):
        for text in ('VUID-vkDevice-test', 'SYNC-HAZARD-OTHER', 'Validation Warning: test',
                     'validation error : test', '[PC-GPU] virtual adapter=other'):
            with self.subTest(text=text), self.assertRaisesRegex(RuntimeError, 'render'):
                checks.hardware('render', self.integrated + '\n' + text)
