"""Exercise isolated SDK refresh without touching an earlier build. djultra64."""
from contextlib import redirect_stderr, redirect_stdout
import importlib.util
from io import StringIO
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("ms_sdk", ROOT / "windows/native/prepare_sdk.py")
sdk = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sdk)


class WindowsSdk(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        self.source = root / "source"
        self.source.mkdir()
        (self.source / "device.c").write_bytes(b"plain\n")
        self.file = root / "windows.patch"
        self.file.write_bytes(b"--- a/device.c\n+++ b/device.c\n@@ -1,1 +1,1 @@\n-plain\n+native\n")
        self.path = root / "build with spaces" / "sdk-windows"

    def prepare(self, managed=True):
        flags = ["prepare_sdk.py", "--source", str(self.source), "--destination", str(self.path)]
        if managed:
            flags.append("--managed")
        out = StringIO()
        with patch.object(sys, "argv", flags), patch.object(sdk, "PATCHES", [self.file]), \
                redirect_stdout(out), redirect_stderr(StringIO()):
            sdk.main()
        return Path(out.getvalue().strip())

    def test_refresh_changed_source_and_patch(self):
        first = self.prepare()
        self.assertEqual(first, self.path.resolve())
        self.assertEqual(first, self.prepare())
        (self.source / "fresh.h").write_bytes(b"v2")
        second = self.prepare()
        self.assertNotEqual(first, second)
        self.assertEqual((second / "fresh.h").read_bytes(), b"v2")
        self.assertFalse((first / "fresh.h").exists())
        self.file.write_bytes(self.file.read_bytes().replace(b"+native", b"+corrected"))
        third = self.prepare()
        self.assertNotEqual(third, second)
        self.assertEqual((third / "device.c").read_bytes(), b"corrected\n")
        self.assertEqual((first / "device.c").read_bytes(), b"native\n")
        self.assertEqual((self.source / "device.c").read_bytes(), b"plain\n")
        self.assertEqual(self.prepare(), third)
        with self.assertRaises(SystemExit):
            self.prepare(managed=False)

    def test_unmanaged_folder_survives_and_bad_patch_still_fails(self):
        self.path.mkdir(parents=True)
        (self.path / "keep").write_bytes(b"untouched")
        selected = self.prepare()
        self.assertNotEqual(selected, self.path)
        self.assertEqual((self.path / "keep").read_bytes(), b"untouched")
        (self.source / "device.c").write_bytes(b"incompatible\n")
        with self.assertRaisesRegex(ValueError, "SDK differs"):
            self.prepare()
        self.assertEqual((selected / "device.c").read_bytes(), b"native\n")
