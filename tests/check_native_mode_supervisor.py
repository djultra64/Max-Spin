"""Run native supervisors with synthetic workers and no game data. djultra64."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import threading
import time


ROOT = Path(__file__).resolve().parents[1]
FRONTEND = ROOT / "native-linux"
WINDOWS = ROOT / "windows/native"
sys.path.insert(0, str(FRONTEND / "tests"))
try:
    from gpu_evidence import check_vulkan_logs, hardware
finally:
    sys.path.pop(0)
IMAGES = json.loads((FRONTEND / "config/images.json").read_text())
ROUTE = (
    "boot", "menu", "game", "menu", "training", "menu", "career",
    "playercreator", "career", "shop", "online", "stop",
)
WINDOWS_HOST = sys.platform == "win32"


def run_build(command, work, log_name):
    with (work / log_name).open("wb") as log:
        result = subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, timeout=120)
    if result.returncode:
        print((work / log_name).read_text(errors="replace"), file=sys.stderr)
        result.check_returncode()


def build_fixture_launcher(cc, work):
    # The same validator hashes generated fixture bytes. A test-only import
    # suppresses modal error dialogs so malformed-record runs can exit.
    original = b"original synthetic mode fixture\n"
    patched = b"patched synthetic mode fixture\n"
    asset_name = "mode-authentication-fixture.dat"
    (work / "auth-original").write_bytes(original)
    (work / "auth-patched").write_bytes(patched)
    header = work / "synthetic_resources.h"
    header.write_text(
        '#define TOPSPIN_UI_LAYOUT_RESOURCES_H\n'
        'static const struct TopspinUILayoutResource {const char *path,*original,*patched;} '
        'topspin_ui_layout_resources[] = {\n'
        f'  {{"{asset_name}", "{hashlib.sha256(original).hexdigest()}", '
        f'"{hashlib.sha256(patched).hexdigest()}"}}\n}};\n',
        encoding="ascii",
    )
    modal = work / "suppress_modal.c"
    modal.write_text(
        '#include <windows.h>\n'
        'int WINAPI __wrap_MessageBoxW(HWND w, LPCWSTR text, LPCWSTR title, UINT flags)\n'
        '{ (void)w; (void)text; (void)title; (void)flags; return IDOK; }\n'
        'int (WINAPI *__wrap___imp_MessageBoxW)(HWND, LPCWSTR, LPCWSTR, UINT) = __wrap_MessageBoxW;\n',
        encoding="ascii",
    )
    sources = (
        "launcher_windows.c", "session_picture.c", "graphics_settings_windows.c", "ui_layout_windows.c",
        "character_windows.c", "character_launcher.c", "character_launcher_windows.c",
        "character_command.c",
    )
    launcher = work / "fixture-launcher.exe"
    run_build([
        cc, "-std=gnu11", "-O1", "-DTOPSPIN_UI_LAYOUT_LAUNCHER=1",
        "-I", str(FRONTEND / "src"), "-include", str(header),
        *(str(WINDOWS / "src" / source) for source in sources),
        str(FRONTEND / "src/graphics_settings.c"), str(modal), "-mwindows", "-municode",
        "-Wl,--stack,8388608,--wrap=MessageBoxW,--wrap=__imp_MessageBoxW",
        "-lshell32", "-lcomdlg32", "-luser32", "-lgdi32", "-lole32", "-ladvapi32",
        "-o", str(launcher),
    ], work, "fixture-launcher-build.log")
    return launcher, asset_name


def presentation_inputs(build, sdk):
    runtime = build / ("title/runtime/src" if WINDOWS_HOST else "runtime/src")
    renderer = [str(runtime / "d3d/libxbox_d3d8.a"), str(runtime / "platform/libplatform.a")]
    sources = [str(FRONTEND / "tests/mode_worker_present.c"),
               str(FRONTEND / "src/graphics_settings.c"),
               str(FRONTEND / "src/render_config.c"),
               str(sdk / "src/kernel/resource_provenance.c")]
    flags = ["-DMODE_FIXTURE_VULKAN", f"-I{sdk / 'src/d3d'}", f"-I{sdk / 'src/kernel'}"]
    if WINDOWS_HOST:
        sources.append(str(WINDOWS / "src/host_windows.c"))
        sources.append(str(WINDOWS / "src/graphics_settings_windows.c"))
        flags.extend(["-include", str(WINDOWS / "src/host_windows.h")])
        flags.append(f"-I{WINDOWS / 'src'}")
        platform = ["-lvulkan-1", "-lshaderc_shared", "-ladvapi32"]
    else:
        cache = (build / "CMakeCache.txt").read_text(encoding="utf-8")
        sources.append(str(FRONTEND / "src/graphics_settings_posix.c"))
        entries = dict(re.findall(r"^([^:#/\n]+):[^=]+=([^\n]+)$", cache, re.MULTILINE))
        flags.extend(f"-I{entries[key]}" for key in ("TOPSPIN_SDL3_INCLUDE", "Vulkan_INCLUDE_DIR"))
        platform = [entries[key] for key in ("Vulkan_LIBRARY", "SHADERC_LIBRARY", "TOPSPIN_SDL3")]
        platform.append("-lm")
    platform.append("-lpthread")
    wrappers = ["vkQueuePresentKHR", "vkAcquireNextImageKHR", "vkCreateSwapchainKHR",
                "vkGetPhysicalDeviceSurfaceFormatsKHR", "vkGetPhysicalDeviceSurfaceCapabilitiesKHR",
                "vkGetSwapchainImagesKHR"]
    return flags, sources, [*renderer, *platform, *("-Wl,--wrap=" + fn for fn in wrappers)]


def build_protocol_owner(args, work):
    """Only for the no-display test. Never install this in a real package."""
    if not args.protocol_only:
        return None
    if WINDOWS_HOST or args.present:
        raise ValueError("--protocol-only is for Linux runs without --present or --wsi-recovery")
    output = work / "fixture-protocol-owner"
    run_build([args.cc, "-std=gnu11", "-O1", "-I", str(FRONTEND / "src"),
               str(FRONTEND / "src/window_host.c"), str(FRONTEND / "tests/mode_owner_protocol.c"),
               "-o", str(output)], work, "fixture-protocol-owner-build.log")
    return output


def build_worker(args, work):
    output = work / ("worker.exe" if WINDOWS_HOST else "worker")
    sdk = ROOT / "vendor/xboxrecomp"
    if WINDOWS_HOST:
        cache = (args.build / "CMakeCache.txt").read_text(encoding="utf-8")
        entry = re.search(r"^TOPSPIN_SDK_ROOT:[^=]+=(.+)$", cache, re.MULTILINE)
        sdk = Path(entry[1]) if entry else args.build / "sdk-windows"
    handoff = (WINDOWS / "src/image_handoff_windows.c" if WINDOWS_HOST
               else FRONTEND / "src/image_handoff.c")
    if WINDOWS_HOST:
        flags = ["-DWIN32_LEAN_AND_MEAN", "-DNOMINMAX", "-DGUEST_TURN_NO_WRAPPERS=",
                 "-I", str(WINDOWS / "runtime")]
        libraries = ["-luser32"]
        view = work / "presentation-view.exe"
        run_build([args.cc, "-std=gnu11", "-O1", *flags, "-I", str(sdk/"src"),
                   "-I", str(sdk/"src/d3d"), str(WINDOWS/"tests/presentation_view.c"),
                   str(WINDOWS/"runtime/guest_turn_windows.c"),
                   "-lvulkan-1", "-luser32", "-ladvapi32", "-o", str(view)], work, "fixture-view-build.log")
        subprocess.run([str(view)], cwd=work, check=True, timeout=15)
    elif args.protocol_only:
        flags, libraries = ["-DMODE_FIXTURE_IPC"], []
    else:
        flags = ["-I", str(args.x11_include)] if args.x11_include else []
        libraries = [args.x11_library]
    sources = [str(FRONTEND / "tests/mode_worker_fixture.c"), str(handoff)]
    if args.present:
        render_flags, render_sources, render_libraries = presentation_inputs(args.build, sdk)
        flags.extend(render_flags)
        sources.extend(render_sources)
        libraries = render_libraries + libraries
    run_build([
        args.cc, "-std=gnu11", "-O1", "-I", str(sdk / "src"),
        "-I", str(FRONTEND / "src"), *flags,
        *sources, *libraries, "-o", str(output),
    ], work, "fixture-worker-build.log")
    return output


def run_case(args, work, scenario, worker, windows_fixture, protocol_owner):
    run = work / scenario
    run.mkdir()
    state = run / "recompdata" if args.managed else run
    state.mkdir(exist_ok=True)
    assets = state / "assets"
    assets.mkdir()
    (assets / "resource").write_bytes(b"original player")
    saves = state / "Saves"
    saves.mkdir()
    logs = state / "Logs"
    logs.mkdir()
    if WINDOWS_HOST and not args.managed:
        (run/"portable-install.json").write_text('{"schema":1,"platform":"windows"}')
        for name in ("MaxSpin.log", "MaxSpin-1.log", "MaxSpin-2.log"):
            (logs / name).write_text(name)
    settings = state / "Settings/graphics.ini"
    settings.parent.mkdir()
    settings.write_bytes(b"version=1\nresolution_height=1440\naa=guest\nfilter2d=original\n"
                         b"frame_cap=60\nwindow_mode=windowed\n")
    for image, original in IMAGES.items():
        (assets / original).write_bytes(b"presence marker only\n")
        name = f"topspin_{image}" + (".exe" if WINDOWS_HOST else "")
        shutil.copy2(worker, run / name)
    env = os.environ.copy()
    env.pop("MAX_SPIN_PORTABLE_ROOT", None)
    env.pop("RECOMPLAUNCHER_DATA", None)
    if args.managed:
        env.update(RECOMPLAUNCHER_DATA=str(state), RECOMPLAUNCHER="1",
                   MAX_SPIN_PORTABLE_ROOT=str(run), APPDIR=str(run))
        env.pop("APPIMAGE", None)
        (state/"characters").mkdir()
    env.pop("RECOMP_HEADLESS", None)
    env.update(
        MODE_FIXTURE_SCENARIO=scenario,
        MODE_FIXTURE_DEFAULT_ASSETS=str(assets.resolve()),
        MODE_FIXTURE_WSI_RECOVERY="1" if args.wsi_recovery else "0",
        MODE_FIXTURE_SETTINGS=str(settings),
        TOPSPIN_CONTROLLER_FAMILY="xbox",
        TOPSPIN_GRAPHICS_INI=str(settings),
        TOPSPIN_FRAME_CSV=str(logs / "frames"),
        TOPSPIN_CAREER_TRACE=str(logs / "career"),
        TOPSPIN_SESSION_INTERNAL_HEIGHT="720",  # stale value from an earlier session
    )
    if WINDOWS_HOST:
        launcher, asset = windows_fixture
        shutil.copy2(launcher, run / "MaxSpin.exe")
        shutil.copy2(work / "auth-original", assets / asset)
        resources = state / "cache/resources" if args.managed else run / "native-linux/cache"
        layout = resources / "ui-layout-v1/patches"
        layout.mkdir(parents=True)
        shutil.copy2(work / "auth-patched", layout / asset)
        for name in ("menu-pc-v5/manifest.json", "sprite-ui-v1-menu/manifest.json",
                     "controller-prompts-v4-extended9-hud-v1/menu/manifest.txt"):
            marker = resources / name
            marker.parent.mkdir(parents=True)
            marker.write_bytes(b"synthetic presence marker\n")
        command = [str(run / "MaxSpin.exe"), "--image", "boot"]
        if args.managed:
            command.extend(["--assets", str(assets), "--resources", str(resources),
                            "--saves", str(saves), "--graphics", str(settings),
                            "--characters", str(state/"characters")])
    else:
        shutil.copy2(protocol_owner or args.build / "topspin_window_host", run / "topspin_window_host")
        if protocol_owner:
            env["MODE_FIXTURE_CLOSE"] = str(run / "close-request")
        capabilities = state/"cache/resources" if args.managed else run
        capabilities.mkdir(parents=True, exist_ok=True)
        (capabilities/"manifest.json").write_text('{"video_config_query":true}\n')
        env.update(TOPSPIN_PERSISTENT_WINDOW="1", TOPSPIN_VIDEO_CONFIG_QUERY="0",
                   SDL_WINDOW_ACTIVATE_WHEN_SHOWN="0", SDL_WINDOW_ACTIVATE_WHEN_RAISED="0",
                   MAX_SPIN_PORTABLE_ROOT=str(run))
        command = [
            sys.executable, str(FRONTEND / "launch.py"), "boot", "--build-dir", str(run),
            "--assets", str(assets), "--saves", str(saves),
            "--characters", str(state / "characters"),
        ]

    supervisor_log = run / "supervisor.log"
    reader = None
    if WINDOWS_HOST and not args.managed and scenario == "normal":
        # Read the current log through the first rotation. Windows disallows
        # the second rename while the viewer lacks FILE_SHARE_DELETE.
        def hold_current(stream):
            deadline = time.monotonic() + 5
            while (logs / "MaxSpin-1.log").exists() and time.monotonic() < deadline:
                time.sleep(.005)
            time.sleep(.08)
            stream.close()

        reader = threading.Thread(target=hold_current, args=((logs / "MaxSpin.log").open("rb"),))
        reader.start()
    try:
        with supervisor_log.open("wb") as log:
            result = subprocess.run(command, env=env, stdin=subprocess.DEVNULL,
                                    stdout=log, stderr=subprocess.STDOUT, timeout=35)
    finally:
        if reader is not None:
            reader.join()
    supervisor_text = supervisor_log.read_text(errors="replace")
    if (assets / "resource").read_bytes() != b"original player":
        raise RuntimeError("A mode switch modified the original athlete resource")
    worker_log = logs / "MaxSpin.log"
    trace = worker_log.read_text(errors="replace") if WINDOWS_HOST and worker_log.exists() else supervisor_text
    check_vulkan_logs(scenario, supervisor=supervisor_text, worker=trace)
    rows = re.findall(r"^MODE-FIXTURE (\d+) (\d+) (.+)$", trace, re.MULTILINE)
    presentations = re.findall(r"^MODE-PRESENT (\d+) (\d+)$", trace, re.MULTILINE)
    observed = [(int(step), image) for step, _, image in rows]
    expected_route = ROUTE if scenario == "normal" else ROUTE[:1]
    expected = [(step, IMAGES[image]) for step, image in enumerate(expected_route)]
    diagnostics = re.findall(r"^MODE-TRACE (\d+) (\S+) (\S+)$", trace, re.MULTILINE)
    expected_diagnostics = [
        (str(step), f"frames.{step:06d}-{image}.csv", f"career.{step:06d}-{image}" if step else "career")
        for step, image in enumerate(expected_route)
    ]
    if diagnostics != expected_diagnostics:
        raise RuntimeError(f"Diagnostic files would be lost at a handoff: {diagnostics!r}\n"
                           f"{supervisor_text[-2048:]}\n{trace[-2048:]}")
    if WINDOWS_HOST and not args.managed:
        if ((logs/"MaxSpin-1.log").read_bytes() != b"MaxSpin.log" or
                (logs/"MaxSpin-2.log").read_bytes() != b"MaxSpin-1.log" or
                (saves/"MaxSpin.log").exists()):
            raise RuntimeError("Standalone logs did not rotate in Logs/")
    status = 0 if scenario in ("normal", "cancel") else 1 if WINDOWS_HOST else (
        17 if scenario == "worker-error" else 2
    )
    if args.managed and scenario == "worker-error":
        status = 17
    if scenario == "gpu-startup-error":
        status = 123
    if scenario == "publish-error":
        status = 74 if args.managed or not WINDOWS_HOST else 1
    expected_error = {
        "unknown": "not whitelisted",
        "truncated": "exactly 4096 bytes",
        "oversized": "exactly 4096 bytes",
        "nonfile": "not a regular file",
        "worker-error": "The game worker stopped" if WINDOWS_HOST else "[LAUNCH] boot exited with status 17",
        "gpu-startup-error": "Could not start Vulkan",
        "publish-error": "Cannot transfer the next mode" if WINDOWS_HOST else "failed to publish launch page",
    }
    if WINDOWS_HOST:
        for invalid in ("unknown", "truncated", "oversized", "nonfile"):
            expected_error[invalid] = "invalid launch request"
    diagnostic = expected_error.get(scenario)
    if not WINDOWS_HOST and scenario == "cancel" and "[LAUNCH] boot exited with status" in supervisor_text:
        raise RuntimeError("A requested window close was logged as a worker failure")
    if (result.returncode != status or observed != expected
            or len({window for _, window, _ in rows}) != 1
            or (diagnostic and diagnostic not in supervisor_text)):
        raise RuntimeError(f"{scenario}: exit {result.returncode} (expected {status})\n"
                           f"{supervisor_text}\n{trace}")
    if args.present and scenario == "normal":
        if presentations != [(step, window) for step, window, _ in rows]:
            raise RuntimeError(f"Vulkan presentation records do not match the workers\n{trace}")
        # Each worker ends its own rendering before MODE-PRESENT. Do not let
        # duplicate records from one worker hide missing ones in the next.
        segments = re.split(r"^MODE-PRESENT \d+ \d+$", trace, flags=re.MULTILINE)
        raster = re.compile(r"\[RASTER\] frame=\d+ source=main logical=1280x720 "
                            r"raster=2560x1440 canvas=2560x1440 window=[1-9]\d*x[1-9]\d*")
        devices = []
        for (step, _, image), output in zip(rows, segments[:-1], strict=True):
            name = f"{scenario} worker {step} ({image})"
            devices.extend(hardware(name, output))
            if len(raster.findall(output)) != 1:
                raise RuntimeError(f"{name}: expected one 1440p presentation\n{output[-2000:]}")
        hardware(scenario, segments[-1], count=0)
        for gpu in dict.fromkeys(devices):
            print(gpu, flush=True)
        kind = "recovery" if args.wsi_recovery else "presentation"
        print(f"PASS Vulkan {kind}: {len(presentations)} workers on one owned window at 1440p", flush=True)
    sessions = state / "cache/Sessions" if args.managed else run / "Cache/Sessions"
    if args.managed and ((run/"Cache").exists() or worker_log.exists() or (saves/"MaxSpin.log").exists()):
        raise RuntimeError(f"{scenario}: leaked managed data to the installation or saves")
    if not sessions.is_dir() or (scenario != "nonfile" and any(sessions.iterdir())):
        raise RuntimeError(f"{scenario}: the supervisor did not release its private session")
    owner = "one native window"
    if protocol_owner:
        ids = re.findall(r"^\[MODE-IPC\] owner=(\d+) no display$", trace, re.MULTILINE)
        if ids != [rows[0][1]] or presentations:
            raise RuntimeError(f"{scenario}: unexpected owner or rendering during IPC test")
        owner = "one IPC owner (no display)"
    print(f"PASS {scenario}: {len(rows)} worker(s), {owner}, exit {status}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--cc", default="clang" if WINDOWS_HOST else "cc")
    parser.add_argument("--x11-include", type=Path)
    parser.add_argument("--x11-library", default="-lX11")
    parser.add_argument("--protocol-only", action="store_true", help="Linux IPC checks without X11 or graphics")
    parser.add_argument("--present", action="store_true", help="Present a Vulkan frame in every normal worker")
    parser.add_argument("--wsi-recovery", action="store_true",
                        help="Inject transient Vulkan window failures in the synthetic workers")
    parser.add_argument("--managed", action="store_true", help="Check launcher-managed paths on every handoff")
    args = parser.parse_args()
    if args.wsi_recovery:
        args.present = True
    args.build = args.build.resolve(strict=True)
    work = args.work.resolve()
    work.mkdir()
    protocol_owner = build_protocol_owner(args, work)
    worker = build_worker(args, work)
    windows_fixture = build_fixture_launcher(args.cc, work) if WINDOWS_HOST else None
    for scenario in ("normal", "unknown", "truncated", "oversized", "worker-error", "cancel",
                     "nonfile", "publish-error", "gpu-startup-error"):
        run_case(args, work, scenario, worker, windows_fixture, protocol_owner)


if __name__ == "__main__":
    main()
