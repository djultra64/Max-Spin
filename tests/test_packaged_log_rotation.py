"""A detached launcher can still be rotating yesterday's log. djultra64."""
import importlib.util
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("session_probe", HERE/"check_packaged_session.py")
probe = importlib.util.module_from_spec(spec)
with patch.object(sys, "path", [str(HERE), *sys.path]):
    spec.loader.exec_module(probe)


class PackagedLogRotation(unittest.TestCase):
    def test_waits_for_new_log_and_closed_session(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            log, sessions = root/"MaxSpin.log", root/"Sessions"
            sessions.mkdir()
            expected = "STORAGE-FIXTURE"
            log.write_text(expected)
            previous = log.stat()

            def finished():
                return probe.dispatch_finished(log, previous, sessions, expected)

            with patch.object(Path, "read_text", side_effect=AssertionError("opened the old log")):
                self.assertFalse(finished())
            log.rename(root/"MaxSpin-1.log")
            self.assertFalse(finished())
            log.write_text(expected)
            with patch.object(Path, "read_text", side_effect=PermissionError("locked")):
                with patch.object(probe, "WINDOWS_HOST", True):
                    self.assertFalse(finished())
                with patch.object(probe, "WINDOWS_HOST", False), self.assertRaises(PermissionError):
                    finished()
            (sessions/"live").touch()
            self.assertFalse(finished())
            (sessions/"live").unlink()
            self.assertTrue(finished())
