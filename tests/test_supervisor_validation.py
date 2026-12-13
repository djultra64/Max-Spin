"""Vulkan messages must fail synthetic mode handoffs even with exit code 0."""
import importlib.util
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location(
    'handoff_probe', Path(__file__).with_name('check_native_mode_supervisor.py'))
probe = importlib.util.module_from_spec(spec)
spec.loader.exec_module(probe)


class SupervisorValidation(unittest.TestCase):
    def test_validation_diagnostics_fail_the_run_even_in_the_worker_log(self):
        for text in ('Validation Error: [ UNASSIGNED-ObjectTracker ]',
                     'validation warning : resource still in use',
                     '[ VUID-vkQueuePresentKHR-pWaitSemaphores-03268 ]',
                     'ERROR: SYNC-HAZARD-READ-AFTER-WRITE'):
            for log in ('supervisor', 'worker'):
                with self.subTest(log=log, text=text):
                    with self.assertRaisesRegex(RuntimeError, log):
                        probe.check_vulkan_logs('journey', **{log: 'MODE-PRESENT 1 1\n' + text})

    def simulate_handoffs(self, steps):
        # No worker executable or renderer is used. Feed records through the
        # same path as a Linux supervisor run, including the final acceptance.
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            args = SimpleNamespace(build=root, managed=False, present=True, wsi_recovery=False)
            owner = root / "topspin_window_host"
            owner.write_bytes(b"not executable")

            def write_trace(command, *, stdout, **kwargs):
                (root / "normal/Cache/Sessions").mkdir(parents=True)
                for step, name in enumerate(probe.ROUTE):
                    for key in steps.get(step, ("gpu", "raster")):
                        if key == "gpu":
                            stdout.write(b"[PC-GPU] integrated adapter=A vendor=1002 device=164e "
                                         b"driver=00000001 queue=0\n")
                        else:
                            stdout.write(b"[RASTER] frame=1 source=main logical=1280x720 "
                                         b"raster=2560x1440 canvas=2560x1440 window=800x450\n")
                    suffix = f".{step:06d}-{name}" if step else ""
                    stdout.write((f"MODE-PRESENT {step} 41\nMODE-FIXTURE {step} 41 {probe.IMAGES[name]}\n"
                                  f"MODE-TRACE {step} frames.{step:06d}-{name}.csv career{suffix}\n").encode())
                return SimpleNamespace(returncode=0)

            with (patch.object(probe, "WINDOWS_HOST", False),
                  patch.object(probe.subprocess, "run", side_effect=write_trace)):
                probe.run_case(args, root, "normal", owner, None, None)

    def test_each_presenting_worker_needs_its_own_adapter_and_raster_record(self):
        self.simulate_handoffs({})
        for key, other in (("gpu", "raster"), ("raster", "gpu")):
            with self.subTest(record=key), self.assertRaises(RuntimeError):
                # Aggregate counts still match, but a later worker has no evidence.
                self.simulate_handoffs({2: (key, key, other), 4: (other,)})
        with self.assertRaises(RuntimeError):
            self.simulate_handoffs({0: ("raster",)})

    def test_expected_injected_failures_are_not_validation_layer_messages(self):
        probe.check_vulkan_logs('journey',
                                supervisor='VK_LAYER_KHRONOS_validation is active',
                                worker='[PRESENT] Vulkan frame failed\nMODE-PRESENT 2 1')
