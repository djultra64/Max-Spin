"""Check that generation reuses analysis only for the same input image."""
import hashlib
import importlib.util
import json
import subprocess
import sys
from pathlib import Path

import pytest


@pytest.fixture
def pipeline(tmp_path, monkeypatch):
    path = Path(__file__).resolve().parents[1] / "native-linux/pipeline.py"
    spec = importlib.util.spec_from_file_location("maxspin_test_pipeline", path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    monkeypatch.setattr(mod, "ROOT", tmp_path)
    monkeypatch.setattr(mod, "HERE", tmp_path / "native-linux")
    assets = tmp_path / "assets"
    assets.mkdir()
    image = assets / mod.IMAGES["stop"]
    image.write_bytes(b"synthetic input v1")
    analysis = mod.HERE / "analysis/stop"
    analysis.mkdir(parents=True)
    manifest = analysis / "manifest.json"
    manifest.write_text(json.dumps({"sha256": hashlib.sha256(image.read_bytes()).hexdigest()}))
    return mod, image, manifest


def test_recomp_only_rejects_analysis_from_other_image(pipeline, monkeypatch, capsys):
    mod, image, _ = pipeline
    image.write_bytes(b"synthetic input v2")
    monkeypatch.setattr(sys, "argv", ["pipeline.py", "stop", "--recomp-only"])
    monkeypatch.setattr(subprocess, "run", lambda *a, **kw: pytest.fail("Invoked the translator"))
    with pytest.raises(SystemExit, match="2"):
        mod.main()
    assert "rerun without --recomp-only" in capsys.readouterr().err


def test_interrupted_analysis_invalidates_legacy_manifest(pipeline, monkeypatch, capsys):
    mod, _, _ = pipeline

    def stop_during_analysis(*args, **kwargs):
        raise subprocess.CalledProcessError(1, args[0])

    monkeypatch.setattr(subprocess, "run", stop_during_analysis)
    monkeypatch.setattr(sys, "argv", ["pipeline.py", "stop"])
    with pytest.raises(subprocess.CalledProcessError):
        mod.main()

    monkeypatch.setattr(sys, "argv", ["pipeline.py", "stop", "--recomp-only"])
    monkeypatch.setattr(subprocess, "run", lambda *a, **kw: pytest.fail("Invoked the translator"))
    with pytest.raises(SystemExit, match="2"):
        mod.main()
    assert "rerun without --recomp-only" in capsys.readouterr().err


def test_image_changed_during_analysis_leaves_cache_incomplete(pipeline, monkeypatch, capsys):
    mod, image, manifest = pipeline

    def change_input(command, **kwargs):
        assert "tools.recomp" not in command
        if "tools.abi_analysis" in command:
            image.write_bytes(b"synthetic input v2")

    monkeypatch.setattr(subprocess, "run", change_input)
    monkeypatch.setattr(sys, "argv", ["pipeline.py", "stop"])
    with pytest.raises(SystemExit, match="2"):
        mod.main()
    assert "changed during analysis" in capsys.readouterr().err
    assert (manifest.parent / "analysis-xbe.sha256").read_text() == ""


def test_recomp_only_preserves_valid_legacy_cache(pipeline, monkeypatch):
    mod, _, manifest = pipeline

    def fake_generate(command, **kwargs):
        assert "tools.recomp" in command
        stage = Path(command[command.index("--gen-dir") + 1])
        (stage / "recomp_types.h").touch()
        (stage / "recomp_0000.c").write_text("void synthetic(void) {}\n")

    monkeypatch.setattr(subprocess, "run", fake_generate)
    monkeypatch.setattr(sys, "argv", ["pipeline.py", "stop", "--recomp-only"])
    expected = json.loads(manifest.read_text())["sha256"]
    mod.main()
    assert json.loads(manifest.read_text())["sha256"] == expected


def test_manifest_identifies_effective_generator_and_final_generated_bytes(pipeline, monkeypatch):
    mod, _, manifest = pipeline
    sdk = manifest.parents[3] / "sdk"
    lifter = sdk / "tools/recomp/lifter.py"
    lifter.parent.mkdir(parents=True)
    lifter.write_bytes(b"first revision of a local tool")
    (sdk / "SOURCE_REVISION").write_text("a" * 40)
    monkeypatch.setattr(mod, "SDK", sdk)

    def fake_generate(command, **kwargs):
        stage = Path(command[command.index("--gen-dir") + 1])
        (stage / "recomp_types.h").touch()
        (stage / "recomp_0000.c").write_bytes(b"void synthetic(void) {}\n")
        (stage / "recomp_funcs.h").write_bytes(b"void sub_12345678(void);\r\n")

    monkeypatch.setattr(subprocess, "run", fake_generate)
    monkeypatch.setattr(sys, "argv", ["pipeline.py", "stop", "--recomp-only"])
    mod.main()
    first = json.loads(manifest.read_text())
    produced = mod.HERE / "src/recomp/stop"
    assert first["generation"]["analysis_mode"] == "cached"
    assert first["generation"]["outputs_sha256"] == {
        p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in produced.iterdir()
    }
    assert b"guest_code" in (produced / "recomp_funcs.h").read_bytes()
    assert b"\r" not in (produced / "recomp_funcs.h").read_bytes()

    cache = lifter.parent / "__pycache__"
    cache.mkdir()
    (cache / "lifter.pyc").write_bytes(b"local bytecode")
    mod.main()
    assert json.loads(manifest.read_text()) == first

    lifter.write_bytes(b"second revision of a local tool")
    mod.main()
    changed = json.loads(manifest.read_text())
    assert changed["commit"] == first["commit"]
    assert changed["generation"]["sdk_generator_sha256"] != first["generation"]["sdk_generator_sha256"]


@pytest.mark.parametrize("mutation", ["added", "removed", "changed", "legacy"])
def test_recomp_only_cannot_skip_new_dispatch_seeds(pipeline, monkeypatch, capsys, mutation):
    mod, _, manifest = pipeline
    seeds = mod.HERE/"config/stop-seeds.json"
    seeds.parent.mkdir()
    if mutation != "added":
        seeds.write_bytes(b'[]')

    def generate(command, **kwargs):
        if "tools.recomp" in command:
            stage = Path(command[command.index("--gen-dir") + 1])
            (stage/"recomp_types.h").touch()
            (stage/"recomp_0000.c").write_bytes(b"void synthetic(void) {}\r\n")

    monkeypatch.setattr(subprocess, "run", generate)
    if mutation != "legacy":
        monkeypatch.setattr(sys, "argv", ["pipeline.py", "stop"])
        mod.main()
        monkeypatch.setattr(sys, "argv", ["pipeline.py", "stop", "--recomp-only"])
        mod.main()
    if mutation == "removed":
        seeds.unlink()
    else:
        seeds.write_bytes(b'[{"start":"0x53600"}]')
    unchanged = manifest.read_bytes()
    monkeypatch.setattr(sys, "argv", ["pipeline.py", "stop", "--recomp-only"])
    monkeypatch.setattr(subprocess, "run", lambda *a, **kw: pytest.fail("Reused stale dispatch analysis"))
    with pytest.raises(SystemExit, match="2"):
        mod.main()
    assert "seeds" in capsys.readouterr().err
    assert manifest.read_bytes() == unchanged


def test_seeds_modified_during_analysis_cannot_publish_old_table(pipeline, monkeypatch, capsys):
    mod, _, manifest = pipeline
    seeds = mod.HERE/"config/stop-seeds.json"
    seeds.parent.mkdir()
    seeds.write_bytes(b'[]')

    def change_seeds(command, **kwargs):
        if "tools.abi_analysis" in command:
            seeds.write_bytes(b'[{"start":"0x53600"}]')
        assert "tools.recomp" not in command

    monkeypatch.setattr(subprocess, "run", change_seeds)
    monkeypatch.setattr(sys, "argv", ["pipeline.py", "stop"])
    with pytest.raises(SystemExit, match="2"):
        mod.main()
    assert "seeds" in capsys.readouterr().err
    assert (manifest.parent/"analysis-xbe.sha256").read_text() == ""


def test_manifest_tracks_cached_analysis_used_by_the_translator(pipeline, monkeypatch, capsys):
    mod, _, manifest = pipeline
    functions = manifest.parent / "disasm/functions.json"
    functions.parent.mkdir()
    functions.write_bytes(b"[]")

    def fake_generate(command, **kwargs):
        stage = Path(command[command.index("--gen-dir") + 1])
        (stage / "recomp_types.h").touch()
        (stage / "recomp_0000.c").write_bytes(b"void synthetic(void) {}\n")

    monkeypatch.setattr(subprocess, "run", fake_generate)
    monkeypatch.setattr(sys, "argv", ["pipeline.py", "stop", "--recomp-only"])
    mod.main()
    assert json.loads(manifest.read_text())["generation"]["analysis_sha256"] == {
        "disasm/functions.json": hashlib.sha256(b"[]").hexdigest(),
    }

    def change_analysis(command, **kwargs):
        fake_generate(command, **kwargs)
        functions.write_bytes(b"[{}]")

    previous = manifest.read_bytes()
    monkeypatch.setattr(subprocess, "run", change_analysis)
    with pytest.raises(SystemExit, match="2"):
        mod.main()
    assert "analysis inputs changed during translation" in capsys.readouterr().err
    assert manifest.read_bytes() == previous
