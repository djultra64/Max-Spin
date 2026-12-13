"""Exercise packaged-session guards without a display or original data. djultra64."""
import importlib.util
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch


HERE = Path(__file__).parent
spec = importlib.util.spec_from_file_location("session_probe", HERE / "check_packaged_session.py")
probe = importlib.util.module_from_spec(spec)
sys.path.insert(0, str(HERE))
try:
    spec.loader.exec_module(probe)
finally:
    sys.path.pop(0)


class ProtocolSession(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        root = Path(directory.name)
        self.target, self.package = root / "staged", root / "package"
        self.worker, self.host = root / "worker", root / "owner"
        self.worker.write_bytes(b"inert worker")
        self.host.write_bytes(b"protocol only")
        self.package.mkdir()
        self.manifest = self.package / "RELEASE_MANIFEST.json"
        self.files = {f"bin/topspin_{mode}": "unused" for mode in probe.IMAGES}
        self.owner = "bin/topspin_window_host"

    def stage(self):
        self.manifest.write_text(json.dumps({"platform": "linux", "files": self.files}))
        with patch.object(probe, "WINDOWS_HOST", False):
            return probe.stage_fixture(self.package, self.target, self.worker, self.host)

    def test_protocol_host_is_required(self):
        with self.assertRaisesRegex(ValueError, "host"):
            self.stage()

    def test_guard_verifies_each_replacement_again_after_install(self):
        self.files[self.owner] = "unused"
        check = self.stage()
        check()
        for name in self.files:
            with self.subTest(name=name):
                path = self.target / name
                expected = self.host if name == self.owner else self.worker
                self.assertEqual(path.read_bytes(), expected.read_bytes())
                path.write_bytes(b"unexpected executable")
                with self.assertRaisesRegex(RuntimeError, "fixture"):
                    check()
                path.write_bytes(expected.read_bytes())
