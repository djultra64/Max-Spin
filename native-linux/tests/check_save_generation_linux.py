"""Build and exercise the native Linux save APIs with disposable synthetic trees.

Own work: djultra64. Run inside the Linux test PC sandbox with --work pointing to
an existing directory. --source optionally selects the runtime under test.
"""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

TITLE = "4d530035"
FIRST = f".{TITLE}.g-{'1' * 32}"
SECOND = f".{TITLE}.g-{'2' * 32}"
MARKER = f".{TITLE}.current"


def manifest(name):
    return f"MAXSPIN1\n{name}\n".encode("ascii")


def tree(path, data):
    slot = path / "Slot"
    slot.mkdir(parents=True)
    (slot / "CAREER.DAT").write_bytes(data)
    (slot / "REMOVE.DAT").write_bytes(b"disposable")
    return path


def fixture(parent, case, marker=None, *, plain=True):
    root = parent / case
    disc = root / "disc"
    seed = disc / "UDATA" / TITLE
    seed.mkdir(parents=True)
    (seed / "Seed.xbx").write_bytes(b"synthetic first run metadata")
    saves = root / "Saves"
    userdata = saves / "UserData"
    if plain:
        tree(userdata / TITLE, b"legacy-data")
    active = tree(userdata / FIRST, b"windows-new")
    titledata = saves / "TitleData" / TITLE
    titledata.mkdir(parents=True)
    (titledata / "TITLE.DAT").write_bytes(b"title-state")
    if marker is not None:
        (userdata / MARKER).write_bytes(marker)
    return saves, disc, userdata, active


def build(source, executable, *, transaction):
    sdk = source / "vendor/xboxrecomp/src"
    native = source / "native-linux"
    test = Path(__file__).with_name("save_generation_linux.c")
    subprocess.run([
        os.environ.get("CC", "cc"), "-std=gnu11", "-O2", "-ffunction-sections",
        "-fdata-sections", "-pthread", "-Wl,--gc-sections",
        f"-I{sdk}", f"-I{sdk / 'kernel'}", f"-I{native / 'src'}",
        str(test), str(sdk / "kernel/kernel_path.c"), str(sdk / "kernel/kernel_file.c"),
        str(sdk / "platform/win32_compat.c"),
        *([str(native / "src/material_save_transaction.c")] if transaction else []),
        "-o", str(executable),
    ], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--case", action="append")
    parser.add_argument("--roundtrip", type=Path,
                        help="Copy a Windows --roundtrip-export fixture to --work and update the copy")
    args = parser.parse_args()
    # Build private fixture trees while retaining the caller's umask in the runtime.
    runtime_umask = os.umask(0o077)
    try:
        run_suite(args, runtime_umask)
    finally:
        os.umask(runtime_umask)


def run_suite(args, runtime_umask):
    with tempfile.TemporaryDirectory(dir=args.work.resolve(), prefix="save-") as work:
        parent = Path(work)
        executable = parent / "contract"
        sdk_only = parent / "sdk-only"
        build(args.source.resolve(), executable, transaction=True)
        build(args.source.resolve(), sdk_only, transaction=False)
        env = {**os.environ, "TOPSPIN_CAREER_SAVE_VERSION": "1"}

        def run(mode, saves, disc, *rest):
            runtime = sdk_only if mode in ("direct", "invalid", "stale-handle", "committed") else executable
            subprocess.run([runtime, mode, saves, disc, *rest], env=env, check=True,
                           umask=runtime_umask)

        if args.roundtrip:
            source = args.roundtrip.resolve(strict=True)
            if source.name != "MaxSpin-synthetic-roundtrip":
                parser.error("Expected a save_contract --roundtrip-export fixture")
            marker = (source / "UserData" / MARKER).read_bytes()
            match = re.fullmatch(rb"MAXSPIN1\n(\.4d530035\.g-[a-f0-9]{32})\n", marker)
            if not match:
                parser.error("Expected a Windows test generation")
            selected = match[1].decode("ascii")
            expected = {f"UserData/{MARKER}": marker,
                        f"UserData/{TITLE}/Slot/CAREER.DAT": b"legacy-data",
                        f"UserData/{selected}/Slot/CAREER.DAT": b"windows-new",
                        f"TitleData/{TITLE}/TITLE.DAT": b"title-state"}
            for name, value in expected.items():
                if (source/name).read_bytes() != value:
                    parser.error("Only synthetic save_contract files are accepted")
            output = parent.parent / source.name
            output.mkdir(mode=0o700)
            for name in expected:
                (output/name).parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(source/name, output/name)
            disc = parent / "disc"
            disc.mkdir()
            run("exchange", output, disc)
            run("committed", output, disc)
            run("repeat", output, disc)
            run("committed", output, disc)
            assert (output/"UserData"/MARKER).read_bytes() == marker
            assert (output/"Imported"/selected/"Slot/CAREER.DAT").read_bytes() == b"windows-new"
            assert (output/"UserData"/TITLE/"Slot/CAREER.DAT").read_bytes() == b"legacy-data"
            print("PASS Windows generation updated twice on Linux", output)
            return

        def preserved(userdata, active, expected=b"windows-new", *, plain=True, title=b"title-state"):
            assert (active / "Slot/CAREER.DAT").read_bytes() == expected
            assert list((active / "Slot").glob("career.dat")) == []
            if plain:
                assert (userdata / TITLE / "Slot/CAREER.DAT").read_bytes() == b"legacy-data"
                assert not (userdata / TITLE / "Seed.xbx").exists()
            else:
                assert not (userdata / TITLE).exists()
            assert (userdata / MARKER).read_bytes() == manifest(FIRST)
            assert sorted(userdata.glob(f".{TITLE}.g-*")) == [active]
            assert (userdata.parent / "TitleData" / TITLE / "TITLE.DAT").read_bytes() == title

        cases = ("direct", "exchange", "rollback", "active-only", "legacy",
                 "marker-change", "marker-arrival", "marker-replacement", "marker-removal",
                 "source-change", "stale-handle", "symlink", "malformed",
                 "backup-link", "backup-permissions", "backup-change")
        for case in args.case or cases:
            print(f"CASE {case}", flush=True)
            if case in ("direct", "exchange", "rollback", "active-only"):
                plain = case != "active-only"
                saves, disc, userdata, active = fixture(parent, case, manifest(FIRST), plain=plain)
                direct = case in ("direct", "active-only")
                run("direct" if direct else case, saves, disc)
                preserved(userdata, active, b"windows-new" if case == "rollback" else b"linux-write",
                          plain=plain, title=b"linux-title" if direct else b"title-state")
                if direct:
                    assert not (active / "Slot/REMOVE.DAT").exists()
                    if plain:
                        assert (userdata / TITLE / "Slot/REMOVE.DAT").is_file()
                if case == "exchange":
                    run("committed", saves, disc)
                    previous, = (saves / "Imported").iterdir()
                    assert previous.name == active.name
                    assert not list(userdata.glob(f".{TITLE}.linux-*"))
                    assert (previous / "Slot/CAREER.DAT").read_bytes() == b"windows-new"
                    run("repeat", saves, disc)
                    run("committed", saves, disc)
                    assert list((saves / "Imported").iterdir()) == [previous]
                    assert not list(userdata.glob(f".{TITLE}.linux-*"))
                    assert (previous / "Slot/CAREER.DAT").read_bytes() == b"windows-new"
            elif case.startswith("backup-"):
                saves, disc, userdata, active = fixture(parent, case, manifest(FIRST))
                backup = saves / "Imported" / FIRST
                backup.parent.mkdir()
                outside = tree(saves.parent / "outside", b"unrelated")
                if case == "backup-link":
                    backup.symlink_to(outside, target_is_directory=True)
                elif case == "backup-permissions":
                    backup.mkdir()
                    backup.chmod(0o775)
                run(case, saves, disc, backup)
                preserved(userdata, active)
                assert (outside / "Slot/CAREER.DAT").read_bytes() == b"unrelated"
                assert not list(userdata.glob(f".{TITLE}.linux-*"))
                assert not (active / "Slot/Staged.DAT").exists()
            elif case == "legacy":
                saves, disc, userdata, active = fixture(parent, case)
                run(case, saves, disc)
                assert (userdata / TITLE / "Slot/CAREER.DAT").read_bytes() == b"linux-write"
                assert (userdata / TITLE / "Seed.xbx").is_file()
                assert (active / "Slot/CAREER.DAT").read_bytes() == b"windows-new"
                assert not (userdata / MARKER).exists()
            elif case.startswith("marker-") or case == "stale-handle":
                marker = None if case == "marker-arrival" else manifest(FIRST)
                saves, disc, userdata, active = fixture(parent, case, marker)
                second = tree(userdata / SECOND, b"another Windows generation")
                pending = userdata / "next-marker"
                replacement = manifest(FIRST if case == "marker-replacement" else SECOND)
                pending.write_bytes(replacement)
                run(case, saves, disc, pending)
                if case == "marker-removal":
                    assert not (userdata / MARKER).exists()
                else:
                    assert (userdata / MARKER).read_bytes() == replacement
                assert (active / "Slot/CAREER.DAT").read_bytes() == b"windows-new"
                assert (second / "Slot/CAREER.DAT").read_bytes() == b"another Windows generation"
                assert (userdata / TITLE / "Slot/CAREER.DAT").read_bytes() == b"legacy-data"
            elif case == "source-change":
                saves, disc, userdata, active = fixture(parent, case, manifest(FIRST))
                run(case, saves, disc, active / "Slot/CAREER.DAT")
                preserved(userdata, active, b"changed elsewhere")
                assert not (active / "Slot/Staged.DAT").exists()
            elif case == "symlink":
                saves, disc, userdata, active = fixture(parent, case, manifest(FIRST))
                outside = tree(saves.parent / "outside", b"outside")
                (active / "outside.dat").symlink_to(outside / "Slot/CAREER.DAT")
                (active / "outside-dir").symlink_to(outside / "Slot")
                os.link(outside / "Slot/CAREER.DAT", active / "outside-hard.dat")
                run(case, saves, disc)
                assert not list(userdata.glob(f".{TITLE}.linux-*"))
                assert (outside / "Slot/CAREER.DAT").read_bytes() == b"outside"
                preserved(userdata, active)
            elif case == "malformed":
                bad = [b"", b"INVALID\n", manifest(FIRST)[:-1], manifest(FIRST) + b"\n",
                       manifest(FIRST).replace(b"\n", b"\r\n"), manifest(SECOND),
                       manifest("../" + FIRST), manifest(FIRST[:-1] + "A"),
                       manifest(FIRST[:-1] + "\0"), manifest(FIRST) + b"x" * 1024]
                for index, marker in enumerate(bad):
                    saves, disc, userdata, active = fixture(parent, f"bad-{index}", marker)
                    run("invalid", saves, disc)
                    assert (userdata / MARKER).read_bytes() == marker
                    assert (active / "Slot/CAREER.DAT").read_bytes() == b"windows-new"
                    assert not (userdata / TITLE / "Seed.xbx").exists()
                for kind in ("marker-link", "marker-hard-link", "generation-link",
                             "userdata-link", "marker-fifo", "generation-file"):
                    saves, disc, userdata, active = fixture(parent, kind)
                    marker = userdata / MARKER
                    if kind in ("marker-link", "marker-hard-link"):
                        target = saves.parent / "marker-target"
                        target.write_bytes(manifest(FIRST))
                        if kind == "marker-link":
                            marker.symlink_to(target)
                        else:
                            os.link(target, marker)
                    elif kind == "marker-fifo":
                        os.mkfifo(marker)
                    else:
                        name = FIRST
                        if kind == "generation-link":
                            name = SECOND
                            (userdata / name).symlink_to(active, target_is_directory=True)
                        elif kind == "generation-file":
                            name = SECOND
                            (userdata / name).touch()
                        marker.write_bytes(manifest(name))
                        if kind == "userdata-link":
                            target = saves.parent / "outside-userdata"
                            userdata.rename(target)
                            userdata.symlink_to(target, target_is_directory=True)
                    run("invalid", saves, disc)
                    assert (active / "Slot/CAREER.DAT").read_bytes() == b"windows-new"
            else:
                raise ValueError(case)
            print(f"PASS {case}", flush=True)


if __name__ == "__main__":
    main()
