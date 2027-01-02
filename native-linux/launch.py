#!/usr/bin/env python3
"""Run whitelisted native images and preserve original Xbox launch pages.
Own work: djultra64. No guest assets are modified.
"""
import argparse
import fcntl
from contextlib import nullcontext
import json
import os
from pathlib import Path
import re
import stat
import struct
import subprocess
import sys
import tempfile
import time
from window_owner import PersistentWindow

HERE = Path(__file__).resolve().parent
IMAGES = json.loads((HERE / 'config/images.json').read_text())


def resource_root(environment):
    data = environment.get('RECOMPLAUNCHER_DATA')
    return Path(data)/'cache/resources' if data else HERE/'cache'


def select_prompt_cache(build_dir, environment):
    """Select new resources only for an explicitly capable frozen build."""
    cache = resource_root(environment)
    path = (cache if environment.get('RECOMPLAUNCHER_DATA') else build_dir) / 'manifest.json'
    try:
        fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK | os.O_CLOEXEC)
    except FileNotFoundError:
        return
    try:
        info = os.fstat(fd)
        if not stat.S_ISREG(info.st_mode) or info.st_size > 2 * 1024 * 1024:
            raise ValueError('Invalid prompt capability manifest')
        raw = os.read(fd, 2 * 1024 * 1024 + 1)
        def unique(pairs):
            result = {}
            for key, value in pairs:
                if key in result:
                    raise ValueError('Duplicate prompt capability key')
                result[key] = value
            return result
        manifest = json.loads(raw, object_pairs_hook=unique)
        if not isinstance(manifest, dict):
            raise ValueError('Invalid prompt capability manifest')
        if 'career_save_version' in manifest:
            career = manifest['career_save_version']
            sdk = manifest.get('sdk_patches_through')
            if type(career) is not int or career != 1 or type(sdk) is not int or sdk < 136:
                raise ValueError('Invalid Career save capability/runtime')
            environment['TOPSPIN_CAREER_SAVE_VERSION'] = '1'
            environment['TOPSPIN_CREATOR_MATERIAL_COHERENCE'] = '1'
            environment['RECOMP_SYNTHETIC_PHYSICAL_NAMESPACE'] = '1'
        version = manifest.get('controller_cache_version')
        slots = manifest.get('controller_glyph_slots')
        hud = manifest.get('controller_hud_cache_version')
        if 'controller_hud_cache_version' in manifest:
            if type(hud) is not int or hud != 1 or type(version) is not int or version != 4 or type(slots) is not int or slots != 9:
                raise ValueError('Invalid native HUD controller cache capability')
        sprite_version = manifest.get('sprite_ui_cache_version')
        ui_version = manifest.get('ui_cache_version')
        if type(ui_version) is int and ui_version == 3 and manifest.get('native_graphics_screen') is True:
            environment['TOPSPIN_MENU_PC_DIR'] = str(cache / 'menu-pc-v3')
        if type(ui_version) is int and ui_version == 4 and manifest.get('native_graphics_screen') is True and manifest.get('window_mode_options') is True:
            environment['TOPSPIN_MENU_PC_DIR'] = str(cache / 'menu-pc-v5')
        if type(sprite_version) is int and sprite_version == 1:
            environment['TOPSPIN_SPRITE_UI_CACHE'] = str(cache / 'sprite-ui-v1-menu')
        if type(version) is int and version == 4 and type(slots) is int and slots == 9:
            environment['TOPSPIN_PROMPTS_ROOT'] = str(cache / ('controller-prompts-v4-extended9-hud-v1' if hud == 1 else 'controller-prompts-v4-extended9'))
    finally:
        os.close(fd)


def canonical_controller_family(value):
    if value == 'switch':
        return 'nintendo'
    if value not in ('auto', 'xbox', 'playstation', 'nintendo'):
        raise ValueError('invalid TOPSPIN_CONTROLLER_FAMILY')
    return value


def read_controller_family(path):
    # The session belongs to the supervisor, rather than a caller-supplied
    # preferences path. Reject nonregular/symlink state without blocking on a
    # pipe. Read a bounded canonical token; never inspect guest launch data.
    fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK | os.O_CLOEXEC)
    try:
        info = os.fstat(fd)
        if (not stat.S_ISREG(info.st_mode) or info.st_uid != os.getuid()
                or stat.S_IMODE(info.st_mode) != 0o600 or info.st_size > 16):
            raise ValueError('invalid controller family session file')
        raw = os.read(fd, 17)
    finally:
        os.close(fd)
    if raw not in (b'auto\n', b'xbox\n', b'playstation\n', b'nintendo\n'):
        raise ValueError('invalid controller family session state')
    return raw[:-1].decode('ascii')


def resolve_destination(path):
    """Accept disc-root XAPI destinations, never arbitrary host/guest paths."""
    if not isinstance(path, str) or not path or any(ord(c) < 32 for c in path):
        raise ValueError('empty or invalid launch destination')
    name = path
    if path.casefold().startswith('\\device\\cdrom0;'):
        name = path[len('\\Device\\CdRom0;'):]
    elif path.casefold().startswith('\\device\\cdrom0\\'):
        name = path[len('\\Device\\CdRom0\\'):]
    elif path[:3].casefold() == 'd:\\':
        name = path[3:]
    if any(c in name for c in '\\/:;') or name in ('.', '..'):
        raise ValueError(f'launch path is outside the allowed disc root: {path!r}')
    for key, filename in IMAGES.items():
        if name.casefold() == filename.casefold():
            return key
    raise ValueError(f'launch image is not whitelisted: {path!r}')


def page_destination(page):
    if len(page) != 4096:
        raise ValueError(f'launch page must contain exactly 4096 bytes (got {len(page)})')
    field = page[8:528]
    end = field.find(b'\0')
    if end < 0:
        raise ValueError('launch destination has no terminator in its 520-byte field')
    try:
        return resolve_destination(field[:end].decode('ascii'))
    except UnicodeDecodeError as error:
        raise ValueError('launch destination is not ASCII') from error


def image_command(image, build_dir, assets, saves):
    executable = build_dir / ('topspin_' + image)
    original = assets / IMAGES[image]
    if not executable.is_file() or not os.access(executable, os.X_OK):
        raise ValueError(f'Image is not built: {image}; expected {executable}. Run pipeline.py {image} and build TOPSPIN_IMAGE={image}.')
    if not original.is_file():
        raise ValueError(f'Missing original image: {original}')
    return [str(executable), str(assets), str(original), str(saves)]



def freeze_render_preferences(environment, session):
    """Freeze bounded raw INI once, before owner query; C remains its parser."""
    environment.pop('TOPSPIN_SESSION_RENDER_INI', None)
    raw = b''
    source = environment.get('TOPSPIN_GRAPHICS_INI')
    if source:
        try:
            fd = os.open(source, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK | os.O_CLOEXEC)
        except OSError:
            fd = None  # Same unavailable-INI fallback as the C consumer.
        if fd is not None:
            try:
                before = os.fstat(fd)
                if stat.S_ISREG(before.st_mode) and before.st_size <= 4096:
                    candidate = os.read(fd, 4097)
                    after = os.fstat(fd)
                    if (len(candidate) <= 4096 and len(candidate) == before.st_size
                            and (before.st_size, before.st_mtime_ns, before.st_ctime_ns)
                            == (after.st_size, after.st_mtime_ns, after.st_ctime_ns)):
                        raw = candidate
            finally:
                os.close(fd)
    if environment.get('GAMESCOPE_WAYLAND_DISPLAY'):
        # Older INIs omit window_mode. Keep this override in the session only.
        if not raw:
            raw = b'version=1\nresolution_height=720\naa=guest\nfilter2d=original\nframe_cap=60\n'
        if not re.search(rb'(?m)^[ \t]*window_mode[ \t]*=', raw):
            raw = raw.rstrip(b'\r\n') + b'\nwindow_mode=fullscreen\n'
        else:
            raw = re.sub(rb'(?m)^[ \t]*window_mode[ \t]*=[ \t]*windowed[ \t]*(?=\r?$)',
                         b'window_mode=fullscreen', raw)
    path = session / 'render-startup.ini'
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_CLOEXEC, 0o400)
    os.fchmod(fd, 0o400)
    with os.fdopen(fd, 'wb') as stream:
        stream.write(raw)
    environment['TOPSPIN_SESSION_RENDER_INI'] = str(path)


def review_route(environment):
    if environment.get('TOPSPIN_REVIEW_ROUTE') != '1':
        return False
    conflicts = (
        'TOPSPIN_SCENE_RATE', 'TOPSPIN_SCENE_RATE_INTRO', 'TOPSPIN_INTERNAL_HEIGHT',
        'TOPSPIN_RENDER_SCALE', 'TOPSPIN_SESSION_INTERNAL_HEIGHT', 'TOPSPIN_REVIEW_LEG',
        'RECOMP_TEXTURE_EPOCH', 'RECOMP_VBLANK_HZ', 'RECOMP_FRAMES_IN_FLIGHT',
        'RECOMP_PRESENT_HOST_WAIT', 'RECOMP_RT_BUDGET_MB', 'RECOMP_TIMER_DEADLINE_WAIT',
        'TOPSPIN_FLIP_SYNC', 'TOPSPIN_NATIVE_SCANOUT', 'TOPSPIN_NATIVE_FRAME_REQUESTS',
        'TOPSPIN_NATIVE_VBLANK', 'TOPSPIN_COMMAND_WAIT', 'TOPSPIN_NATIVE_SUBMIT',
        'TOPSPIN_MANUAL_DIAGNOSTICS', 'RECOMP_HEADLESS', 'RECOMP_PAD_SCRIPT', 'RECOMP_PAD_PRESS',
        'RECOMP_PAD_LIVE', 'RECOMP_INPUT_VIRTUAL_PADS', 'TOPSPIN_DIAGNOSTIC_VIRTUAL_PAD',
        'RECOMP_WINDOW_SHOT', 'TOPSPIN_CAPTURE_PREFIX', 'TOPSPIN_BLACK_WATCH_PREFIX',
        'TOPSPIN_REPLAY_SAMPLE_PREFIX', 'TOPSPIN_CROWD_CAPTURE_PREFIX',
        'RECOMP_POINT_CAPTURE_PREFIX', 'RECOMP_HAIR_CAPTURE_PREFIX', 'TOPSPIN_FRAME_CSV',
        'TOPSPIN_DRIVER_PRESENT_TIMING',
    )
    for name in conflicts:
        if name == 'TOPSPIN_MANUAL_DIAGNOSTICS' and environment.get(name) == '0':
            continue
        if environment.get(name):
            raise ValueError(f'Owner review conflicts with {name}')
    if environment.get('TOPSPIN_REVIEW_1080') == '1':
        print('[LAUNCH] review 1080 client is Windows-only', flush=True)
    return True


def supervise(image, build_dir, assets, saves, *, lock_fd=None):
    # Never import caller-supplied IN/OUT, including snapshots from a past run.
    child_env = os.environ.copy()
    review = review_route(child_env)
    if not review:
        child_env.pop('TOPSPIN_REVIEW_LEG', None)
    select_prompt_cache(build_dir, child_env)
    child_env.pop('TOPSPIN_LAUNCH_PAGE_IN', None)
    child_env.pop('TOPSPIN_LAUNCH_PAGE_OUT', None)
    child_env.pop('TOPSPIN_CONTROLLER_SESSION_FILE', None)
    child_env.pop('TOPSPIN_SESSION_RENDER_INI', None)
    initial_family = canonical_controller_family(child_env.get('TOPSPIN_CONTROLLER_FAMILY', 'auto'))
    csv_prefix = child_env.pop('TOPSPIN_FRAME_CSV', None)
    initial_command = image_command(image, build_dir, assets, saves)
    portable = os.environ.get('MAX_SPIN_PORTABLE_ROOT')
    session_root = None
    data = os.environ.get('RECOMPLAUNCHER_DATA')
    if portable or data:
        session_root = Path(data)/'cache/Sessions' if data else Path(portable).resolve() / 'Cache/Sessions'
        session_root.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='topspin-launch-', dir=session_root) as directory:
        freeze_render_preferences(child_env, Path(directory))
        return _supervise_session(image, build_dir, assets, saves, child_env, initial_command,
                                  directory, initial_family, csv_prefix, lock_fd, review)

def run_worker(window, command, env, image, number, previous):
    """Exchange only two monotonic timestamps, outside the guest launch page."""
    env.pop('TOPSPIN_HANDOFF_CLOCK', None)
    env['TOPSPIN_WORKER_GENERATION'] = str(number)
    clock = None
    try:
        clock = os.memfd_create('frame-clock', os.MFD_CLOEXEC | os.MFD_ALLOW_SEALING)
        os.ftruncate(clock, 16)
        fcntl.fcntl(clock, fcntl.F_ADD_SEALS,
                   fcntl.F_SEAL_SHRINK | fcntl.F_SEAL_GROW | fcntl.F_SEAL_SEAL)
        env['TOPSPIN_HANDOFF_CLOCK'] = str(clock)
    except (OSError, AttributeError):
        if clock is not None:
            os.close(clock)
        clock = None
    first = last = 0
    try:
        spawn = time.monotonic_ns()
        status = window.run(command, env, image=image, clock_fd=clock)
        exit_time = time.monotonic_ns()
        if clock is not None:
            try:
                first, last = struct.unpack('=QQ', os.pread(clock, 16, 0))
            except (OSError, struct.error):
                pass
    finally:
        if clock is not None:
            os.close(clock)
    gap = first - previous if first >= previous > 0 else 'unknown'
    print(f'[HANDOFF] gen={number} image={image} spawn_ns={spawn} exit_ns={exit_time} '
          f'previous_ns={previous} first_ns={first} last_ns={last} gap_ns={gap}', flush=True)
    return status, last


def _supervise_session(image, build_dir, assets, saves, child_env, initial_command, directory,
                       initial_family, csv_prefix, lock_fd, review=False):
    imported = None
    with PersistentWindow(build_dir, child_env, video_executable=Path(initial_command[0]),
                          lock_fd=lock_fd) as window:
        child_env = window.environment
        if window.session_height is not None:
            # Saving a new INI affects the next supervisor session, not the
            # next image in this same persistent window. The query itself and
            # the parent SDL owner never receive this child-only pin.
            child_env['TOPSPIN_SESSION_INTERNAL_HEIGHT'] = str(window.session_height)
        session = Path(directory)
        family_path = session / 'controller-family'
        fd = os.open(family_path, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_CLOEXEC, 0o600)
        with os.fdopen(fd, 'wb') as stream:
            stream.write((initial_family + '\n').encode('ascii'))
        child_env['TOPSPIN_CONTROLLER_SESSION_FILE'] = str(family_path)
        generation = 0
        last_queue = 0
        game_starts = 0
        while True:
            closing = window.close_status()
            if closing is not None:
                return closing
            filename = IMAGES[image]
            base = (child_env.get('MAXSPIN_SELECTOR_ORIGINAL')
                    if image not in ('menu','game') and child_env.get('MAXSPIN_SELECTOR_A') else None)
            command = image_command(image, build_dir, Path(base) if base else assets, saves)
            output = session / f'{generation:06d}-{image}.page'
            env = child_env.copy()
            # A selected AUTO must replace an initial environment override.
            # Existing image input initialization consumes this canonical env.
            env['TOPSPIN_CONTROLLER_FAMILY'] = read_controller_family(family_path)
            env['TOPSPIN_LAUNCH_PAGE_OUT'] = str(output)
            if imported is not None:
                env['TOPSPIN_LAUNCH_PAGE_IN'] = str(imported)
            if csv_prefix:
                env['TOPSPIN_FRAME_CSV'] = f'{csv_prefix}.{generation:06d}-{image}.csv'
            if generation:
                if env.get('TOPSPIN_TEST_SCRIPT_INITIAL_ONLY') == '1':
                    env.pop('RECOMP_PAD_SCRIPT', None)
                    env.pop('RECOMP_PAD_SCRIPT_FORMAT', None)
                # Preserve the preceding image's diagnostic evidence. Input
                # commands from its menu must not replay in the next image.
                for variable in ('TOPSPIN_CAPTURE_PREFIX', 'TOPSPIN_BLACK_WATCH_PREFIX',
                                 'RECOMP_POINT_CAPTURE_PREFIX', 'TOPSPIN_REPLAY_SAMPLE_PREFIX',
                                 'RECOMP_HAIR_CAPTURE_PREFIX', 'TOPSPIN_CROWD_CAPTURE_PREFIX',
                                 'TOPSPIN_PHYSICS_TRACE', 'TOPSPIN_RENDER_TRACE',
                                 'TOPSPIN_INTERVAL_EVENTS', 'TOPSPIN_TIMING_TRACE',
                                 'TOPSPIN_CPU_PROFILE', 'TOPSPIN_MENU_INPUT_TRACE',
                                 'TOPSPIN_CAREER_TRACE', 'TOPSPIN_SCHEDULER_TRACE'):
                    if env.get(variable):
                        env[variable] = f'{env[variable]}.{generation:06d}-{image}'
                if env.get('RECOMP_PAD_LIVE'):
                    live = session / f'{generation:06d}-{image}.input'
                    live.write_text('')
                    env['RECOMP_PAD_LIVE'] = str(live)
                    print(f'[LAUNCH] fresh live input: {live}', flush=True)
            if review:
                if image == 'game':
                    game_starts += 1
                leg = game_starts if image == 'game' and game_starts <= 3 else 0
                env['TOPSPIN_REVIEW_LEG'] = str(leg)
                if leg == 3:
                    env['TOPSPIN_SCENE_RATE'] = 'original'
                rate = 'original' if leg == 3 else 'saved'
                print(f'[LAUNCH] review gen={generation + 1} image={image} leg={leg} '
                      f'game_starts={game_starts} rate={rate} height=saved', flush=True)
            print(f'[LAUNCH] {generation}: {image} ({filename})', flush=True)
            # No shell, pipes, backgrounding, display/focus or console overrides.
            status, last_queue = run_worker(window, command, env, image, generation + 1, last_queue)
            if status == 123:  # TOPSPIN_VULKAN_STARTUP_ERROR in image_handoff.h
                print('Could not start Vulkan. Max Spin needs a discrete or integrated GPU with Vulkan 1.1 or newer. Check the graphics driver and MaxSpin.log.', file=sys.stderr, flush=True)
            if status != 0:
                return status if status > 0 else 128 - status
            try:
                fd = os.open(output, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK | os.O_CLOEXEC)
            except FileNotFoundError:
                return 0
            try:
                if not stat.S_ISREG(os.fstat(fd).st_mode):
                    raise ValueError('launch page is not a regular file')
                with os.fdopen(fd, 'rb', closefd=False) as stream:
                    page = stream.read(4097)
            finally:
                os.close(fd)
            destination = page_destination(page)
            # Keep the exact bytes needed to diagnose preferences/port routing
            # after the temporary supervisor session has gone away. One small,
            # private record per valid handoff alongside the existing log CSV;
            # no guest-memory edits, extra title runs or input injection.
            if csv_prefix:
                archive = Path(f'{csv_prefix}.{generation:06d}-{image}.launch-page')
                try:
                    fd = os.open(archive, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
                    with os.fdopen(fd, 'wb') as stream:
                        stream.write(page)
                except OSError as error:
                    print(f'[LAUNCH] cannot archive launch evidence: {error}', file=sys.stderr, flush=True)
            image = destination
            imported = output
            generation += 1


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', choices=IMAGES, nargs='?', default='game')
    parser.add_argument('--build-dir', type=Path, default=HERE / 'build')
    parser.add_argument('--assets', type=Path, default=HERE.parent / 'assets')
    parser.add_argument('--saves', type=Path, default=HERE / 'saves')
    parser.add_argument('--characters', type=Path, default=HERE.parent / 'characters',
                        help='Optional numbered character folders; empty slots use originals')
    args = parser.parse_args(argv)
    try:
        lock = nullcontext()
        root = os.environ.get('MAX_SPIN_PORTABLE_ROOT')
        data = os.environ.get('RECOMPLAUNCHER_DATA')
        inherited = os.environ.pop('MAX_SPIN_LOCK_FD', None)
        standalone = root and not data
        if standalone or (data and inherited is not None):
            sys.path.insert(0, str(HERE.parent))
            from portable.install import session_lock_descriptor, standalone_lock
            if data:
                # Managed Play already acquired the lock. Validate the inherited
                # descriptor against the managed path before passing it on.
                lock = session_lock_descriptor(Path(data)/'cache/MaxSpin.lock', inherited)
            else:
                lock = standalone_lock(root, inherited)
        with lock as lock_fd:
            if standalone and lock_fd is None:
                print('[LAUNCH] Warning: file locking unavailable. Avoid running multiple copies of Max Spin.',
                      file=sys.stderr, flush=True)
            return launch_session(args, lock_fd)
    except (KeyError, ValueError, OSError) as error:
        print(f'[LAUNCH] {error}', file=sys.stderr)
        return 2
    except KeyboardInterrupt:
        return 130


def launch_session(args, lock_fd):
    build_dir = args.build_dir.resolve()
    print(f'[BUILD] {build_dir.name!r}; fixed for this session', flush=True)
    assets = args.assets.resolve()
    cache = resource_root(os.environ)
    originals = assets
    layout = cache / 'ui-layout-v1'
    sys.path.insert(0, str(HERE / 'tools'))
    if (layout.exists() or layout.is_symlink()) and (
            os.environ.get('RECOMPLAUNCHER_DATA') or assets == (HERE.parent / 'assets').resolve()):
        from ui_layout import select_assets
        assets = select_assets(assets, layout)
        from exhibition import linux_session
        with linux_session(originals, args.characters.absolute(), assets, cache/'session-tmp') as (directory, index):
            os.environ['MAXSPIN_SELECTOR_A'] = str(index)
            os.environ.pop('MAXSPIN_SELECTOR_ORIGINAL', None)
            return supervise(args.image, build_dir, directory, args.saves.resolve(), lock_fd=lock_fd)
    if os.environ.get('MAXSPIN_SELECTOR_A') == '1':
        from selector_roster import library_for, prepared_session
        library = library_for(cache / 'selector-a-v2', args.characters.absolute())
        with tempfile.TemporaryDirectory(prefix='maxspin-selector-') as temp:
            directory = Path(temp)
            prepared_session(assets, args.characters.absolute(), library, directory)
            os.environ['MAXSPIN_SELECTOR_A'] = str(library)
            os.environ['MAXSPIN_SELECTOR_ORIGINAL'] = str(assets)
            return supervise(args.image, build_dir, directory, args.saves.resolve(), lock_fd=lock_fd)
    from character_packages import asset_session
    # Freeze one view for the complete session, including every original
    # image handoff. Keep it alive until the persistent window has closed.
    with asset_session(assets, args.characters.absolute(),
                       temporary_root=cache / 'session-tmp') as selected_assets:
        return supervise(args.image, build_dir, selected_assets, args.saves.resolve(), lock_fd=lock_fd)


if __name__ == '__main__':
    sys.exit(main())
