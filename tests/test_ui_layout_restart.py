"""Regression for a failed second launch from a portable Linux install. djultra64."""
import importlib.util
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]


@unittest.skipUnless(sys.platform.startswith("linux"), "Linux uses the symbolic-link view")
class Restart(unittest.TestCase):
    def setUp(self):
        tools = ROOT / "native-linux/tools"
        spec = importlib.util.spec_from_file_location("test_layout", tools / "ui_layout.py")
        self.ui = importlib.util.module_from_spec(spec)
        with patch.object(sys, "path", [str(tools), *sys.path]):
            spec.loader.exec_module(self.ui)
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.base = base = Path(tmp.name)
        self.ui.NATIVE = base
        self.cache = base / "cache/ui-layout-v1"
        self.view = self.cache / "view"
        self.disc = base / "assets"
        paths = ("Media/Rui/MatchIntro.rui", self.ui.SAVE_PROMPT_ARCHIVE)
        for rel in paths:
            for folder in (self.disc, self.view, self.cache / "patches"):
                (folder / rel).parent.mkdir(parents=True)
            (self.disc / rel).write_bytes(b"original")
            (self.cache / "patches" / rel).write_bytes(b"patched")
            (self.view / rel).symlink_to(self.cache / "patches" / rel)
        (self.disc / "Menu.xbe").write_bytes(b"test")
        (self.view / "Menu.xbe").symlink_to(self.disc / "Menu.xbe")
        (base / "config").mkdir()
        original = self.ui.sha(b"original")
        (base / "config/ui_layout_sources.json").write_text(json.dumps(dict.fromkeys(paths, original)))
        identity = {"original_sha256": original, "patched_sha256": self.ui.sha(b"patched")}
        manifest = {"source": "../../assets", "version": self.ui.VERSION, "intro_fixed": True,
                    "footer_nodes": 12, "footer_delta": self.ui.FOOTER_DY,
                    "archives": dict.fromkeys(paths, identity)}
        (self.cache / "manifest.json").write_text(json.dumps(manifest))
        self.tdata = self.view / "TDATA"

    def select(self):
        return self.ui.select_assets(self.disc, self.cache)

    def test_only_legacy_empty_title_root_repaired_on_restart(self):
        self.assertEqual(self.select(), self.view)
        self.tdata.mkdir()
        for _ in range(2):
            self.assertEqual(self.select(), self.view)
            self.assertFalse(self.tdata.exists())
            self.assertFalse((self.disc / "TDATA").exists())

    def test_real_or_redirected_data_and_other_inventory_changes_rejected(self):
        self.tdata.mkdir()
        (self.tdata / "save").write_bytes(b"preserve")
        with self.assertRaisesRegex(ValueError, "inventory"):
            self.select()
        self.assertEqual((self.tdata / "save").read_bytes(), b"preserve")
        target = self.tdata.rename(self.base / "real")
        self.tdata.symlink_to(target)
        with self.assertRaisesRegex(ValueError, "inventory"):
            self.select()
        self.assertTrue(self.tdata.is_symlink())
        self.assertEqual((target / "save").read_bytes(), b"preserve")
        self.tdata.unlink()
        self.tdata.mkdir()
        (self.view / "extra").mkdir()
        with self.assertRaisesRegex(ValueError, "inventory"):
            self.select()
        self.assertTrue(self.tdata.is_dir())

    def test_unchanged_disc_with_its_own_title_folder(self):
        (self.disc / "TDATA").mkdir()
        self.tdata.symlink_to(self.disc / "TDATA")
        self.assertEqual(self.select(), self.view)
        self.assertTrue(self.tdata.is_symlink())
