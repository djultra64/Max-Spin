"""Windowless preparation and supervised play for RecompLauncher. djultra64."""
from __future__ import annotations

import argparse
from contextlib import contextmanager
import json
import os
from pathlib import Path
import re
import stat
import subprocess
import sys
import tempfile

from portable.host_paths import system_home
from portable import shader_cache
from portable.install import (
    _payload_files, _plain_parents, _relocatable_layout, _remove_owned,
    _state_directories, launch_command, prepare_resources, require_space, session_log,
    try_session_lock, verify_game, write_initial_graphics, write_log_header,
)
from portable.xdvdfs import InvalidXboxISO, XboxFolder, open_game
from portable.i18n import translate_message

# Increment only when previously generated resources are no longer usable.
RESOURCE_VERSION = 4
CONTROLLER_FAMILIES = ('auto', 'xbox', 'playstation', 'nintendo')
PLATFORM = 'windows' if os.name == 'nt' else 'linux'
OUTPUTS = ('manifest.json', 'menu-pc-v5/manifest.json', 'sprite-ui-v1-menu/manifest.json',
           'controller-prompts-v4-extended9-hud-v1/menu/manifest.txt', 'ui-layout-v1/manifest.json')
OWNER = b'Max Spin managed cache v1\n'
FIRST_PLAY = 'cache/.maxspin-first-play'


def data_directory(root):
    """Keep manual command-line setup writable across package replacements."""
    supplied = os.environ.get('RECOMPLAUNCHER_DATA')
    if supplied:
        return Path(supplied)
    previous = root/'recompdata'
    if os.environ.get('RECOMPLAUNCHER') == '1' or (previous/'game/source.json').is_file():
        return previous
    # An AppImage can be a read-only mount, or extracted with APPIMAGE unset.
    # Resolve only the OS-provided base (e.g. /home -> /var/home on Bazzite).
    # The MaxSpin directory and everything inside it still reject redirects.
    key = 'LOCALAPPDATA' if os.name == 'nt' else 'XDG_DATA_HOME'
    base = Path(os.environ.get(key, ''))
    if not base.is_absolute():
        base = Path.home()/('AppData/Local' if os.name == 'nt' else '.local/share')
    return base.resolve()/'MaxSpin'


def line(text, *, error=False):
    stream = sys.stderr if error else sys.stdout
    if stream is not None:
        print(' '.join(str(text).splitlines()), file=stream, flush=True)


def progress(start, end, message):
    previous = -1
    def update(done, total, _name):
        nonlocal previous
        percent = start + (end-start)*done//max(total, 1)
        if percent != previous:
            line(f'progress {percent/100:.2f} {message}')
            previous = percent
    return update


def atomic_write(path, content):
    _plain_parents(path)
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as out:
        temporary = Path(out.name)
        try:
            out.write(content)
            out.flush()
            os.fsync(out.fileno())
        except BaseException:
            out.close()
            temporary.unlink()
            raise
    try:
        temporary.replace(path)
    finally:
        temporary.unlink(missing_ok=True)


def atomic_json(path, value):
    atomic_write(path, json.dumps(value).encode('utf-8'))


@contextmanager
def exclusive(data):
    """On POSIX, Play shares this lock with the supervisor and its children."""
    lock = data/'cache/MaxSpin.lock'
    _plain_parents(lock)
    with lock.open('a+b') as stream:
        fd = stream.fileno()
        try:
            if os.name == 'nt':
                import msvcrt
                stream.seek(0)
                msvcrt.locking(fd, msvcrt.LK_NBLCK, 1)
            else:
                fd = try_session_lock(fd)
        except OSError as error:
            if os.name != 'nt' and not isinstance(error, BlockingIOError):
                raise
            raise ValueError('Max Spin is already running or preparing this folder.') from error
        if fd is None:
            line(translate_message('en', 'Session locking unavailable'), error=True)
        yield fd


def discard_cache(path):
    """Recovery is limited to marked application scratch, never originals or saves."""
    marker = path/'.maxspin-cache'
    _plain_parents(marker)
    if path.exists():
        if path.is_dir() and not any(path.iterdir()):
            path.rmdir()
        elif marker.is_file() and marker.read_bytes() == OWNER:
            _remove_owned(path)
        else:
            raise ValueError(f'Unrecognized data in {path}. Choose a clean cache folder.')


@contextmanager
def scratch(cache, name):
    path = cache/name
    discard_cache(path)
    path.mkdir()
    (path/'.maxspin-cache').write_bytes(OWNER)
    try:
        yield path
    finally:
        if path.exists():
            discard_cache(path)


def read_source(data):
    record = data/'game/source.json'
    _plain_parents(record)
    if not record.is_file():
        raise InvalidXboxISO('Choose your Top Spin Xbox disc image or extracted folder.')
    try:
        source = json.loads(record.read_text(encoding='utf-8'))
    except ValueError as error:
        raise InvalidXboxISO('The import record is damaged. Select the original game again.') from error
    if not isinstance(source, str) or not re.fullmatch('[0-9a-f]{64}', source):
        raise InvalidXboxISO('The imported copy is incomplete.')
    assets = data/'game'/source
    _plain_parents(assets)
    if not assets.is_dir():
        raise InvalidXboxISO('The imported game is missing.')
    return assets


def invalidate_ready(data):
    # RecompLauncher checks file existence. An old marker cannot outlive the
    # retained copy it identifies, even if setup dies before generating art.
    resources = data/'cache/resources'
    _plain_parents(resources/'.maxspin-cache')
    if resources.exists():
        if (resources/'.maxspin-cache').read_bytes() != OWNER:
            raise ValueError('Cannot replace an unrecognized resource folder.')
        _plain_parents(resources/'ready.json')
        (resources/'ready.json').unlink(missing_ok=True)


def import_copy(root, data, game):
    if not game:
        assets = read_source(data)
        with XboxFolder(assets) as retained:
            verify_game(retained, root)
            if retained.content_id(progress(5, 75, 'Checking imported files')) != assets.name:
                raise InvalidXboxISO('The imported files have changed. Select the original game again.')
        return assets
    if not game.exists() or (game.is_dir() and data.is_relative_to(game.resolve())):
        raise InvalidXboxISO('Choose a separate, readable game image or extracted folder.')
    with open_game(game) as disc:
        verify_game(disc, root)
        key = disc.content_id(progress(5, 35, 'Checking game files'))
        assets = data/'game'/key
        _plain_parents(assets)
        repair = False
        if assets.is_dir():
            with XboxFolder(assets) as retained:
                checking = progress(35, 50, translate_message('en', 'Checking the saved copy'))
                repair = retained.content_id(checking) != key
        elif assets.exists():
            raise ValueError('The import location is occupied by a file.')
        if repair or not assets.exists():
            require_space(data, disc.total_bytes + 1024**3)
            with scratch(data/'cache', '.maxspin-import') as stage:
                disc.extract(stage/'assets', progress=progress(50 if repair else 35, 65, 'Importing game files'))
                with XboxFolder(stage/'assets') as imported:
                    if imported.content_id(progress(65, 75, 'Verifying imported files')) != key:
                        raise InvalidXboxISO('The selected copy changed while it was being imported.')
                backup = None
                if repair:
                    invalidate_ready(data)
                    backup = Path(tempfile.mkdtemp(prefix='preserved-', dir=data/'game'))/key
                    assets.rename(backup)
                try:
                    (stage/'assets').rename(assets)
                except BaseException:
                    if backup and not assets.exists():
                        backup.rename(assets)
                    raise
    # Commit the retained copy independently. A killed cache build can resume
    # without the original ISO. Other imports stay intact, even on a switch.
    if not ready(data/'cache/resources', assets):
        invalidate_ready(data)
    atomic_json(data/'game/source.json', key)
    return assets


def stamp(assets):
    return {'version': RESOURCE_VERSION, 'platform': PLATFORM, 'copy': assets.name}


def ready(resources, assets):
    for name in ('ready.json', *OUTPUTS):
        path = resources/name
        _plain_parents(path)
        if not path.is_file() or not path.stat().st_size:
            return False
    try:
        return json.loads((resources/'ready.json').read_text(encoding='utf-8')) == stamp(assets)
    except (ValueError, UnicodeError):
        return False


def prepare(root, data, game):
    line('progress 0 Checking Max Spin')
    cache = data/'cache'
    resources = cache/'resources'
    for name in ('.maxspin-import', '.maxspin-build', '.maxspin-old'):
        discard_cache(cache/name)
    _plain_parents(data/'game')
    (data/'game').mkdir(exist_ok=True)
    # Verification may touch thousands of files on a slow disk. Use the
    # previously idle first 5% without leaking installation paths to the host.
    last = 0
    def checking(_stage, done, total, _relative):
        nonlocal last
        step = 50 * done // max(1, total)
        if step > last:
            line(f'progress {step / 1000:.3f} Checking Max Spin ({done}/{total})')
            last = step
    platform, _, manifest = _payload_files(root, progress=checking)
    if platform != PLATFORM:
        raise ValueError('Install the Max Spin download for this operating system.')
    first = not (data/'game/source.json').exists()
    assets = import_copy(root, data, game)
    created = write_initial_graphics(data)
    if first or created:
        # Only Play tells us which launcher UI the player used.
        atomic_write(data/FIRST_PLAY, OWNER)
    # Cached programs are disposable. A newer build may replace the GPU
    # translator without changing the version of menus or other resources.
    shader_cache.prepare_install(root, platform, json.loads(manifest)['files'], assets, cache/'Shaders',
                                 lambda done, count: line(
                                     f'progress {0.75+0.12*done/count:.3f} Preparing Vulkan shaders'))
    if ready(resources, assets):
        line('progress 1 Already built')
        return
    invalidate_ready(data)
    def report(_stage, done, total, detail):
        line(f'progress {0.87+0.11*done/max(total, 1):.3f} {translate_message("en", detail)}')
    # Build at the final depth so Linux relative links survive the rename.
    with scratch(cache, '.maxspin-build') as stage:
        prepare_resources(root, platform, progress=report, assets=assets, cache=stage)
        _relocatable_layout(data, assets=assets, resources=stage)
        atomic_json(stage/'ready.json', stamp(assets))
        if not ready(stage, assets):
            raise ValueError('Missing generated resources. Check the package and available disk space.')
        if resources.exists():
            _plain_parents(resources/'.maxspin-cache')
            if (resources/'.maxspin-cache').read_bytes() != OWNER:
                raise ValueError('Cannot replace an unrecognized resource folder.')
            resources.rename(cache/'.maxspin-old')
        stage.rename(resources)
        discard_cache(cache/'.maxspin-old')
    line('progress 1 Ready to play')


def protect_restored_saves(saves):
    """Bring the launcher's restored copies in line with the POSIX save contract.

    A cloud restore under umask 002 may produce 0775/0664. Only remove shared
    write access from the player's own managed save files. Never follow links,
    grant permissions, touch the disc, or change original standalone saves.
    """
    if os.name != 'posix':
        return
    flags = os.O_RDONLY | os.O_CLOEXEC | os.O_NOFOLLOW | os.O_NONBLOCK
    invalid = 'Cannot use this save restore. Check ownership, links and permissions.'

    def protect(fd):
        info = os.fstat(fd)
        if info.st_uid != os.getuid() or not (stat.S_ISDIR(info.st_mode) or
                (stat.S_ISREG(info.st_mode) and info.st_nlink == 1)):
            raise ValueError(invalid)
        if info.st_mode & 0o022:
            os.fchmod(fd, stat.S_IMODE(info.st_mode) & ~0o022)

    def visit(directory, depth):
        if depth > 18:
            raise ValueError(invalid)
        protect(directory)
        names = ('UserData', 'TitleData', 'Imported') if not depth else os.listdir(directory)
        for name in names:
            try:
                info = os.stat(name, dir_fd=directory, follow_symlinks=False)
            except FileNotFoundError:
                if not depth:
                    continue
                raise
            folder = stat.S_ISDIR(info.st_mode)
            if not folder and (not depth or not stat.S_ISREG(info.st_mode) or info.st_nlink != 1):
                raise ValueError(invalid)
            child = os.open(name, flags | (os.O_DIRECTORY if folder else 0), dir_fd=directory)
            try:
                if not os.path.samestat(info, os.fstat(child)):
                    raise ValueError(invalid)
                if folder and (depth or name != 'Imported'):
                    visit(child, depth+1)
                else:
                    protect(child)
            finally:
                os.close(child)

    root = os.open(saves, flags | os.O_DIRECTORY)
    try:
        visit(root, 0)
    finally:
        os.close(root)


def apply_first_play_mode(data):
    marker = data/FIRST_PLAY
    _plain_parents(marker)
    if not marker.is_file() or marker.stat().st_size != len(OWNER) or marker.read_bytes() != OWNER:
        return
    if os.environ.get('RECOMPLAUNCHER_MODE') == 'bigpicture':
        path = data/'Settings/graphics.ini'
        _plain_parents(path)
        if path.is_file() and path.stat().st_size <= 4096:
            raw = path.read_bytes()
            updated = re.sub(rb'(?m)^[ \t]*window_mode[ \t]*=[ \t]*windowed[ \t]*(?=\r?$)',
                             b'window_mode=fullscreen', raw)
            if updated != raw and len(updated) <= 4096:
                atomic_write(path, updated)
    marker.unlink()


# RecompLauncher has a name map but no key allowlist. Match the keys delivered
# to topspin_action_bind_key, including the native aliases for Return and Escape.
KEY_NAME = re.compile(rb'[A-Z0-9]|F(?:[1-9]|1[0-2])|Space|Return|Enter|Esc(?:ape)?|Tab|'
                      rb'[LR]Shift|Left|Right|Up|Down|None', re.I)
ACTION_LINE = re.compile(rb'(?m)^[ \t]*(confirm|cancel|alternate|help|normal_shot|topspin|slice|lob|pause|back)'
                         rb'[ \t]*=([^\r\n]*)')


def filter_keyboard_bindings(data, log):
    path = data/'Settings/controls.ini'
    _plain_parents(path)
    if not path.is_file() or path.stat().st_size > 16384:
        return

    def supported(match):
        keys = [key.strip() for key in match[2].split(b',') if key.strip()]
        valid = [key for key in keys if KEY_NAME.fullmatch(key)]
        if valid == keys:
            return match[0]
        log.write(b'[INPUT] Ignored unsupported keyboard binding for ' + match[1] + b'\n')
        # An absent action falls back to its native default on both platforms.
        return match[1] + b'=' + b','.join(valid) if valid else b''

    raw = path.read_bytes()
    updated = ACTION_LINE.sub(supported, raw)
    if updated != raw:
        atomic_write(path, updated)
        log.flush()


def play(root, data, family, lock_fd):
    assets = read_source(data)
    if not ready(data/'cache/resources', assets):
        raise ValueError('Run Easy Setup again to finish preparing Max Spin.')
    apply_first_play_mode(data)
    command, env, working = launch_command(root, PLATFORM, data=data, assets=assets)
    env.pop('MAX_SPIN_LOCK_FD', None)
    options = {}
    if os.name == 'posix' and lock_fd is not None:
        env['MAX_SPIN_LOCK_FD'] = str(lock_fd)
        options['pass_fds'] = (lock_fd,)
    protect_restored_saves(data/'Saves')
    if family is not None:
        env['TOPSPIN_CONTROLLER_FAMILY'] = family
    if os.name == 'nt' and getattr(sys, 'frozen', False):
        import ctypes
        ctypes.windll.kernel32.SetDllDirectoryW(None)
    # Keep Play attached until the supervisor and all image handoffs finish.
    # Cloud backups must see the last save, including a late Career write.
    with session_log(working) as log:
        write_log_header(log)
        filter_keyboard_bindings(data, log)
        code = subprocess.run(command, cwd=working, env=env, stdout=log, stderr=log,
                              stdin=subprocess.DEVNULL, **options).returncode
    return 128-code if code < 0 and os.name == 'posix' else code


def main(root, args):
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, 'reconfigure'):
            stream.reconfigure(encoding='utf-8', errors='replace')
    parser = argparse.ArgumentParser(prog='Max Spin', allow_abbrev=False, add_help=False)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--prepare', action='store_true')
    mode.add_argument('--play', action='store_true')
    parser.add_argument('--game', type=Path)
    parser.add_argument('--controller-family', choices=CONTROLLER_FAMILIES)
    opts = parser.parse_args(args)
    try:
        data = system_home(data_directory(root))
        if not data.is_absolute() or '..' in data.parts or data == root or root.is_relative_to(data):
            raise ValueError('Choose a separate absolute Max Spin data folder.')
        _plain_parents(data)
        if opts.game and opts.game.is_dir() and data.is_relative_to(opts.game.resolve()):
            raise InvalidXboxISO('Choose an extracted folder separate from the installation.')
        _state_directories(data, managed=True)
        with exclusive(data) as lock_fd:
            if opts.prepare or opts.game:
                prepare(root, data, opts.game)
            if not opts.prepare:
                return play(root, data, opts.controller_family, lock_fd)
            return 0
    except InvalidXboxISO as error:
        detail = translate_message('en', str(error))
        if opts.prepare:
            line('wrong-input game ' + detail)
        line(detail, error=True)
        return 3
    except (OSError, ValueError, KeyError) as error:
        line(translate_message('en', str(error)), error=True)
        return 2
