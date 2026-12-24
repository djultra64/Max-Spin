"""Check a shipped frontend + supervisor with *only* inert workers. djultra64.

This optional private test needs a local USA ISO and a clean package. It creates
its own data root. It neither copies nor executes a real image worker. On Linux,
use an isolated hardware-accelerated X11 display or --protocol-only to check
IPC, launch arguments, settings, diagnostics and saves without any display.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import time

from check_native_mode_supervisor import IMAGES, ROUTE, WINDOWS_HOST, build_protocol_owner, build_worker


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def stage_fixture(package, target, worker, protocol_owner=None):
    manifest = json.loads((package / "RELEASE_MANIFEST.json").read_bytes())
    platform = "windows" if WINDOWS_HOST else "linux"
    if manifest["platform"] != platform:
        raise ValueError("This package is for a different platform")
    workers = {("topspin_" + name + ".exe" if WINDOWS_HOST else "bin/topspin_" + name)
               for name in IMAGES}
    if not workers.issubset(manifest["files"]):
        raise ValueError("The package must contain all nine image names")
    replacements = dict.fromkeys(workers, worker)
    if protocol_owner:
        if WINDOWS_HOST or "bin/topspin_window_host" not in manifest["files"]:
            raise ValueError("Missing Linux window host")
        replacements["bin/topspin_window_host"] = protocol_owner
    expected = {name: digest(source) for name, source in replacements.items()}
    target.mkdir()
    for name, original in manifest["files"].items():
        if Path(name).anchor or ".." in Path(name).parts:
            raise ValueError(name)
        path = target / name
        path.parent.mkdir(exist_ok=True, parents=True)
        if name in replacements:
            shutil.copy2(replacements[name], path)
            manifest["files"][name] = expected[name]
        else:
            source = package / name
            if not source.is_file() or digest(source) != original:
                raise ValueError("Changed package file " + name)
            shutil.copy2(source, path)
    manifest["fixture_only"] = True
    (target / "RELEASE_MANIFEST.json").write_text(json.dumps(manifest), encoding="utf-8")

    def check_workers(root=target):
        if (not json.loads((root / "RELEASE_MANIFEST.json").read_bytes()).get("fixture_only") or
                any((root / name).is_symlink() or digest(root / name) != sha for name, sha in expected.items())):
            raise RuntimeError("Refusing to run with a non-fixture worker")

    return check_workers


def dispatch_finished(log, previous, sessions, expected):
    # Do not open a previous session's log while the detached Windows
    # supervisor needs to rename it. Either file can be between names.
    try:
        if not sessions.is_dir() or any(sessions.iterdir()):
            return False
        current = log.stat()
        if previous is not None and os.path.samestat(previous, current):
            return False
        return expected in log.read_text(encoding="utf-8", errors="replace")
    except FileNotFoundError:
        return False
    except PermissionError:
        if not WINDOWS_HOST:
            raise
        return False


def installed_dispatch(work, target, data, iso, verify, managed_env, preferences):
    """Use the shipped installer and both Play paths, with the same inert workers."""
    installed = work / "Instalación de prueba"
    setup = target / "portable-runtime" / ("MaxSpin-Setup.exe" if WINDOWS_HOST else "MaxSpin-Setup")
    env = {k: v for k, v in managed_env.items() if not k.startswith("RECOMPLAUNCHER")}
    fallback = work / "Empty data home"
    fallback.mkdir()
    env.update(LOCALAPPDATA=str(fallback), XDG_DATA_HOME=str(fallback),
               MODE_FIXTURE_SCENARIO="storage")
    verify()
    result = subprocess.run([str(setup), "--install", str(iso), str(installed)], cwd=work,
                            env=env, capture_output=True, stdin=subprocess.DEVNULL, timeout=300)
    (work / "install.txt").write_bytes(result.stdout + result.stderr)
    if result.returncode or not (installed / "portable-install.json").is_file():
        raise RuntimeError("Test installation failed. See install.txt")
    verify(installed)
    entry = installed / ("MaxSpin.exe" if WINDOWS_HOST else "MaxSpin.sh")
    seeds = {}
    for folder, kind in ((installed, "standalone"), (data, "managed")):
        marker = folder / "Saves/UserData/fixture-only.txt"
        marker.parent.mkdir(parents=True, exist_ok=True)
        with marker.open("xb") as stream:
            stream.write(kind.encode("ascii"))
        seeds[marker] = digest(marker)
        (folder / "Settings/graphics.ini").write_bytes(preferences)

    for family, args, folder, code in (
            ("auto", [], installed, 0),
            ("nintendo", ["--play", "--controller-family", "nintendo"], installed, 0),
            ("playstation", ["--play", "--controller-family=playstation"], data, 37)):
        verify(installed)
        launch_env = dict(env, MODE_FIXTURE_SETTINGS=str(folder / "Settings/graphics.ini"))
        if folder == data:
            launch_env["RECOMPLAUNCHER_DATA"] = str(data)
        log = folder / "Logs/MaxSpin.log"
        previous = log.stat() if log.exists() else None
        # A standalone frontend may return before its window host. File-backed
        # output also prevents an inherited pipe from delaying that return.
        with (work / f"storage-{family}.txt").open("xb") as output:
            run = subprocess.run([str(entry), *args], cwd=work, env=launch_env, stdout=output,
                                 stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, timeout=120)
        if run.returncode != code:
            raise RuntimeError(f"{family} exited with {run.returncode}, expected {code}")
        sessions = folder / ("cache/Sessions" if folder == data else "Cache/Sessions")
        expected = f"STORAGE-FIXTURE {'managed' if folder == data else 'standalone'} {family}"
        deadline = time.monotonic() + 45
        while True:
            if dispatch_finished(log, previous, sessions, expected):
                break
            if time.monotonic() > deadline:
                raise AssertionError(f"Missing {expected} or incomplete cleanup. See {log}")
            time.sleep(.1)
        if any(digest(marker) != expected_hash for marker, expected_hash in seeds.items()):
            raise AssertionError("A fixture marker changed during dispatch")
        if (fallback / "MaxSpin").exists() or (installed / "recompdata").exists():
            raise AssertionError("Unexpected fallback data directory")
        print(f"PASS installed {family} dispatch, isolated saves, exit {code}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("package", "work", "build", "iso"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--cc", default="clang" if WINDOWS_HOST else "cc")
    parser.add_argument("--x11-include", type=Path)
    parser.add_argument("--x11-library", default="-lX11")
    parser.add_argument("--protocol-only", action="store_true", help="Linux IPC checks without X11 or graphics")
    parser.add_argument("--check-installed", action="store_true",
                        help="also test a fresh wizard installation and no-argument startup")
    args = parser.parse_args()
    args.present = False
    args.build = args.build.resolve(strict=True)
    work = args.work.resolve()
    work.mkdir()
    protocol_owner = build_protocol_owner(args, work)
    worker = build_worker(args, work)
    target, data = work / "Test package", work / "Datos de prueba ñ"
    verify = stage_fixture(args.package.resolve(), target, worker, protocol_owner)
    profile = json.loads((target / "recomplauncher.json").read_bytes())
    entry = target / ("MaxSpin.exe" if WINDOWS_HOST else "MaxSpin.sh")
    settings = data / "Settings/graphics.ini"
    env = {k: v for k, v in os.environ.items()
           if not k.startswith(("TOPSPIN_", "MAX_SPIN_", "RECOMP", "MODE_FIXTURE_"))}
    env.update(RECOMPLAUNCHER_DATA=str(data), RECOMPLAUNCHER="1",
               MODE_FIXTURE_FROM_MENU="1",
               MODE_FIXTURE_SETTINGS=str(settings), SDL_WINDOW_ACTIVATE_WHEN_SHOWN="0",
               SDL_WINDOW_ACTIVATE_WHEN_RAISED="0")
    if WINDOWS_HOST:
        windows = os.environ["SystemRoot"]
        env["PATH"] = windows + "\\System32;" + windows

    def execute(step, arguments, expected):
        verify()
        result = subprocess.run([str(entry), *arguments], cwd=work, env=env,
                                capture_output=True, timeout=300, stdin=subprocess.DEVNULL)
        (work / (step + ".txt")).write_bytes(result.stdout + result.stderr)
        if result.returncode != expected:
            raise RuntimeError(f"{step} exited {result.returncode} instead of {expected}. "
                               f"See {work} and {data / 'Logs'}")
        print(f"PASS {step} (exit {expected})", flush=True)
        return result.stdout.decode("utf-8")

    iso = args.iso.resolve(strict=True)
    args_prepare = [value.replace("{input:game}", str(iso)) for value in profile["prepare"]["args"]]
    if not args_prepare or args_prepare[0] != "--prepare":
        raise ValueError("Expected the launcher's preparation step")
    execute("prepare", args_prepare, 0)
    # The fixture checks that the windowed desktop preference survives Play.
    env["RECOMPLAUNCHER_MODE"] = "desktop"
    for name in profile["prepare"]["done"]:
        if not Path(name.replace("{data}", str(data))).is_file():
            raise AssertionError(name)
    # Supply the same settings that the launcher's controls would write.
    launch_settings = (b"version=1\nresolution_height=1440\naa=guest\nfilter2d=original\n"
                       b"frame_cap=60\nwindow_mode=windowed\n")
    settings.write_bytes(launch_settings)
    logs = data / "Logs"
    for filename in ("MaxSpin.log", "MaxSpin-1.log", "MaxSpin-2.log"):
        (logs / filename).write_text(filename, encoding="ascii")
    env["MODE_FIXTURE_SCENARIO"] = "normal"
    play = [*profile["start"]["args"], "--controller-family=xbox"]
    execute("relay", play, 0)
    current = (logs / "MaxSpin.log").read_text(encoding="utf-8", errors="replace")
    rows = re.findall(r"MODE-FIXTURE (\d+) (\d+) ([^\r\n]+)", current)
    expected = [(str(step), IMAGES[mode]) for step, mode in enumerate(ROUTE) if step]
    if [(step, image) for step, _, image in rows] != expected or len({row[1] for row in rows}) != 1:
        raise AssertionError(rows)
    if protocol_owner and re.findall(r"^\[MODE-IPC\] owner=(\d+) no display$", current, re.MULTILINE) != [rows[0][1]]:
        raise AssertionError("Unexpected IPC owner")
    if ((logs / "MaxSpin-1.log").read_bytes() != b"MaxSpin.log" or
            (logs / "MaxSpin-2.log").read_bytes() != b"MaxSpin-1.log"):
        raise AssertionError("Unexpected log rotation")
    # Simulate an error after a successful first run and the file write
    # applied by the fixture. Play must wait and forward the exact result.
    settings.write_bytes(launch_settings)
    env["MODE_FIXTURE_SCENARIO"] = "publish-error"
    execute("publish-error", play, 74)
    if ("failed to publish launch page" not in
            (logs / "MaxSpin.log").read_text(encoding="utf-8", errors="replace")):
        raise AssertionError("Missing transition diagnostic")
    settings.write_bytes(launch_settings)
    env["MODE_FIXTURE_SCENARIO"] = "gpu-startup-error"
    execute("gpu-startup-error", play, 123)
    if ("Could not start Vulkan" not in
            (logs / "MaxSpin.log").read_text(encoding="utf-8", errors="replace")
            or "Vulkan" not in profile["exit_codes"]["123"]):
        raise AssertionError("Missing Vulkan startup diagnostic")
    if any((data / "cache/Sessions").iterdir()) or any(
            (target / name).exists() for name in ("Saves", "Settings", "Cache", "Logs", "recompdata")):
        raise AssertionError("Session evidence outside managed folders")
    owner = "one IPC owner (no display)" if protocol_owner else "one window"
    print(f"PASS test-only package, 11 synthetic workers, {owner}, log rotation and isolated data")
    if args.check_installed:
        installed_dispatch(work, target, data, iso, verify, env, launch_settings)


if __name__ == "__main__":
    main()
