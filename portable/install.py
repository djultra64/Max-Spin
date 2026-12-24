"""Portable installation and launch, with no machine-wide changes. djultra64."""
from contextlib import contextmanager
import errno
import hashlib
import importlib
import importlib.util
import json
import os
from pathlib import Path
import shutil
import stat
import struct
import sys
import time

from portable.host_paths import system_home
from portable import VERSION, shader_cache

MARKER = 'portable-install.json'


def _plain_parents(path):
    for part in (path, *path.parents):
        if part.is_symlink() or (hasattr(part, 'is_junction') and part.is_junction()):
            raise ValueError('Elige una carpeta local sin enlaces ni redirecciones.')


def validate_destination(destination, payload):
    destination, payload = system_home(Path(destination).absolute()), Path(payload).resolve()
    _plain_parents(destination)
    destination = destination.resolve()
    # Leave room for the deepest resource preparation path and terminator.
    if os.name == 'nt' and len(str(destination).encode('utf-16-le')) // 2 > 118:
        raise ValueError('Installation path too long')
    if destination == payload or destination.is_relative_to(payload) or payload.is_relative_to(destination):
        raise ValueError('Elige otra carpeta para instalar el juego, fuera del paquete descargado.')
    if destination.exists() and (not destination.is_dir() or any(destination.iterdir())):
        raise ValueError('La carpeta elegida contiene archivos. Elige una carpeta vacía.')
    if not destination.parent.is_dir():
        raise ValueError('La carpeta que contiene el destino no existe.')
    return destination


def _hash(path, cancelled=None):
    digest = hashlib.sha256()
    with path.open('rb') as stream:
        while True:
            _cancel(cancelled)
            block = stream.read(1024*1024)
            if not block:
                break
            digest.update(block)
    return digest.hexdigest()


def _payload_files(payload, cancelled=None, progress=None):
    encoded = (payload/'RELEASE_MANIFEST.json').read_bytes()
    manifest = json.loads(encoded)
    if manifest.get('platform') not in ('windows', 'linux') or not isinstance(manifest.get('files'), dict):
        raise ValueError('El paquete está incompleto. Descarga el paquete completo de Max Spin.')
    files = []
    for index, (relative, digest) in enumerate(manifest['files'].items()):
        _cancel(cancelled)
        if progress:
            progress('validate', index, len(manifest['files']), relative)
        item = Path(relative)
        if item.is_absolute() or '..' in item.parts or '\\' in relative or ':' in relative:
            raise ValueError('El paquete contiene una ruta inválida.')
        source = payload/item
        _plain_parents(source)
        if not source.is_file() or _hash(source, cancelled) != digest:
            raise ValueError('El paquete está incompleto o dañado: '+relative)
        files.append((source, item, digest))
    suffix = '.exe' if manifest['platform'] == 'windows' else ''
    required = {'portable-runtime/MaxSpin-Setup'+suffix, 'native-linux/tools/setup_game.py',
                'native-linux/config/original-images.json'}
    if not required.issubset(manifest['files']):
        raise ValueError('Este paquete no incluye el instalador portátil completo.')
    # Preserve the exact validated manifest; do not reread a mutable download
    # after its members have been checked and copied.
    return manifest['platform'], files, encoded


def _cancel(cancelled):
    if cancelled and cancelled():
        raise InterruptedError('Instalación cancelada.')


def _verify_copied(root, files, cancelled):
    """Recheck installed bytes before executing helpers and publishing success."""
    for _, relative, checksum in files:
        path = root/relative
        _plain_parents(path)
        if not path.is_file() or _hash(path, cancelled) != checksum:
            raise ValueError('El paquete cambió o está dañado: '+str(relative))


def prepare_resources(root, platform=None, progress=None, cancelled=None, *, assets=None, cache=None):
    root = Path(root)
    platform = platform or ('windows' if os.name == 'nt' else 'linux')
    tools = root/'native-linux/tools'
    spec = importlib.util.spec_from_file_location('_maxspin_prepare', tools/'setup_game.py')
    module = importlib.util.module_from_spec(spec)
    # A retry may select another destination after the previous one was removed.
    # Helpers such as ui_layout cache their installed root in module globals.
    # Evict every local helper name, then restore the caller's imports on both
    # success and failure so no import retains a stale installation directory.
    helper_names = {path.stem for path in tools.glob('*.py') if path.stem.isidentifier()}
    def is_helper(name):
        return name.partition('.')[0] in helper_names
    previous_modules = {name: value for name, value in tuple(sys.modules.items()) if is_helper(name)}
    for name in previous_modules:
        del sys.modules[name]
    previous_path = sys.path[:]
    sys.path.insert(0, str(tools))
    importlib.invalidate_caches()
    previous = sys.dont_write_bytecode
    sys.dont_write_bytecode = True
    try:
        spec.loader.exec_module(module)
        options = {'manifest_path': cache/'manifest.json'} if cache is not None else {}
        module.prepare(assets or root/'assets', root if platform == 'windows' else root/'bin',
                       cache or root/'native-linux/cache', root/'native-linux/assets/controller-prompts-xelu',
                       progress=progress, cancelled=cancelled, **options)
    finally:
        sys.dont_write_bytecode = previous
        sys.path[:] = previous_path
        for name in tuple(sys.modules):
            if is_helper(name):
                del sys.modules[name]
        sys.modules.update(previous_modules)


def _relocatable_layout(root, *, assets=None, resources=None):
    cache = (resources or root/'native-linux/cache')/'ui-layout-v1'
    _plain_parents(cache)
    if not cache.is_dir():
        return
    # The preparer seals its generated trees. Change only our freshly prepared
    # tree; never chmod a symlink target in the extracted originals.
    for current, directories, files in os.walk(cache):
        _plain_parents(Path(current))
        Path(current).chmod(0o700)
        for name in directories + files:
            link = Path(current)/name
            if hasattr(link, 'is_junction') and link.is_junction():
                raise ValueError('Un recurso preparado contiene una redirección de carpetas.')
            if link.is_symlink():
                target = link.resolve()
                if not target.is_relative_to(root):
                    raise ValueError('Un recurso preparado apunta fuera de la instalación.')
                link.unlink()
                link.symlink_to(os.path.relpath(target, link.parent))
    manifest = cache/'manifest.json'
    _plain_parents(manifest)
    report = json.loads(manifest.read_text())
    report['source'] = os.path.relpath(assets or root/'assets', cache)
    manifest.chmod(0o600)
    manifest.write_text(json.dumps(report, indent=2)+'\n', encoding='utf-8')
    # The portable source path is part of the hashed layout manifest. Finish
    # the index only after rewriting that path and the links above.
    for index in ([resources/'manifest.json'] if resources else
                  [root/'bin/manifest.json', root/'manifest.json']):
        _plain_parents(index)
        if not index.is_file():
            continue
        metadata = json.loads(index.read_bytes())
        checksums = metadata.get('local_resource_sha256', {})
        name = 'ui-layout-v1/manifest.json'
        if name in checksums:
            checksums[name] = _hash(manifest)
            index.write_text(json.dumps(metadata, indent=2)+'\n', encoding='utf-8')


def _remove_owned(root):
    # Never chmod through a replaced root, symlink, or Windows junction.
    _plain_parents(root)
    for current, directories, files in os.walk(root):
        directories[:] = [name for name in directories
                          if not (Path(current)/name).is_symlink()
                          and not (hasattr(Path(current)/name, 'is_junction')
                                   and (Path(current)/name).is_junction())]
        Path(current).chmod(0o700)
        for name in files:
            file = Path(current)/name
            info = file.lstat()
            if stat.S_ISREG(info.st_mode) and info.st_nlink == 1:
                file.chmod(0o600)
    shutil.rmtree(root)


def _european_top_spin(image):
    # Region is only a diagnostic. Only an exact SHA-256 can admit a file.
    if len(image) < 0x11c or image[:4] != b'XBEH':
        return False
    base, = struct.unpack_from('<I', image, 0x104)
    address, = struct.unpack_from('<I', image, 0x118)
    certificate = address - base
    if not 0x11c <= certificate <= len(image) - 0xa4:
        return False
    title, = struct.unpack_from('<I', image, certificate + 8)
    region, = struct.unpack_from('<I', image, certificate + 0xa0)
    return title == 0x4d530035 and region == 4


# Common XISO trimming tools turn the conditional jump after this call into an
# unconditional one, so a trimmed copy never asks the drive about its media.
# The supported identities describe that form. A full dump keeps the original.
_MEDIA_CHECK = bytes.fromhex('e8cafdffff85c0')
_MEDIA_RETAIL, _MEDIA_SUPPORTED = 0x7d, 0xeb


def _retail_media_check(image, checksum):
    """Find the byte that separates an untouched disc from the supported image."""
    at = image.find(_MEDIA_CHECK + bytes((_MEDIA_RETAIL,)))
    if at < 0:
        return None
    at += len(_MEDIA_CHECK)
    supported = image[:at] + bytes((_MEDIA_SUPPORTED,)) + image[at+1:]
    return at if hashlib.sha256(supported).hexdigest() == checksum else None


def verify_game(disc, payload, cancelled=None):
    """Require the nine USA images. Untouched discs are then served as supported."""
    from portable.xdvdfs import InvalidXboxISO
    expected = json.loads((payload/'native-linux/config/original-images.json').read_text())
    entries = {str(entry.path).casefold(): entry for entry in disc.entries if not entry.is_dir}
    for name, checksum in expected.items():
        _cancel(cancelled)
        entry = entries.get(name.casefold())
        if not entry:
            raise InvalidXboxISO('Falta un archivo de Top Spin USA (MS-053): ' + name)
        image = disc.read(entry) if entry.size <= 64*1024*1024 else None
        if image is None or hashlib.sha256(image).hexdigest() != checksum:
            media_check = _retail_media_check(image, checksum) if image else None
            if media_check is not None:
                disc.replace_byte(entry, media_check, _MEDIA_SUPPORTED)
                continue
            if image and _european_top_spin(image):
                raise InvalidXboxISO('European edition detected. Select Top Spin USA (MS-053).')
            raise InvalidXboxISO('Este archivo difiere de Top Spin USA (MS-053) sin modificar: ' + name)


def require_space(directory, required):
    free = shutil.disk_usage(directory).free
    if free < required:
        raise ValueError(f'Not enough space (required / available): {required/1e9:.2f} GB / {free/1e9:.2f} GB')


def install(iso, destination, payload, progress=None, cancelled=None):
    from portable.xdvdfs import InvalidXboxISO, open_game
    if not Path(iso).exists():
        raise InvalidXboxISO('Xbox ISO must be a regular file')
    payload = Path(payload).resolve()
    destination = validate_destination(destination, payload)
    if Path(iso).is_dir() and destination.is_relative_to(Path(iso).resolve()):
        raise ValueError('Elige un destino fuera de la carpeta del juego original.')
    report = progress or (lambda *args: None)
    _cancel(cancelled)
    report('validate', 0, 0, 'Comprobando la ISO y el paquete…')
    platform, files, manifest_bytes = _payload_files(payload, cancelled, report)
    with open_game(iso) as disc:
        verify_game(disc, payload, cancelled)
        required_bytes = disc.total_bytes + sum(src.stat().st_size for src, _, _ in files)
        # Resource preparation needs working space alongside its final caches.
        require_space(destination.parent, required_bytes + 1024**3)
        existed = destination.exists()
        if not existed: destination.mkdir()
        # Reserve an existing empty destination, then recheck it before writing.
        reservation = destination/'.maxspin-installing'
        try:
            with reservation.open('x') as stream: stream.write('Max Spin — djultra64\n')
        except BaseException:
            if not existed and destination.exists() and not any(destination.iterdir()): destination.rmdir()
            raise
        # This is still an unowned folder until the reservation check succeeds.
        # Another process may have placed documents here after validation; only
        # our reservation can be removed when that happens.
        try:
            if set(destination.iterdir()) != {reservation}:
                raise ValueError('La carpeta de destino cambió. Elige una carpeta vacía.')
        except BaseException:
            reservation.unlink(missing_ok=True)
            if not existed and destination.exists() and not any(destination.iterdir()):
                destination.rmdir()
            raise
        try:
            total = sum(src.stat().st_size for src, _, _ in files)
            done = 0
            for source, relative, checksum in files:
                _cancel(cancelled)
                target = destination/relative
                target.parent.mkdir(parents=True, exist_ok=True)
                copied_hash = hashlib.sha256()
                with source.open('rb') as incoming, target.open('xb') as outgoing:
                    for block in iter(lambda: incoming.read(1024*1024), b''):
                        _cancel(cancelled)
                        outgoing.write(block); done += len(block)
                        copied_hash.update(block)
                        report('copy', done, total, 'Copiando Max Spin…')
                if copied_hash.hexdigest() != checksum:
                    raise ValueError('El paquete cambió o está dañado: '+str(relative))
                shutil.copymode(source, target)
            with (destination/'RELEASE_MANIFEST.json').open('xb') as stream:
                stream.write(manifest_bytes)
            disc.extract(destination/'assets',
                         progress=lambda done, total, path: report('extract', done, total, str(path)),
                         cancelled=cancelled)
            _cancel(cancelled)
            _state_directories(destination)
            write_initial_graphics(destination)
            report('prepare', 0, 0, 'Preparando los recursos del juego…')
            _verify_copied(destination, files, cancelled)
            prepare_resources(destination, platform, progress=report, cancelled=cancelled)
            _relocatable_layout(destination)
            shader_cache.prepare(destination, platform, json.loads(manifest_bytes)['files'],
                                 destination/'assets', destination/'Cache/Shaders',
                                 lambda done, count: report('prepare', done, count,
                                                            'Preparando los sombreadores de Vulkan…'),
                                 cancelled)
            _verify_copied(destination, files, cancelled)
            _cancel(cancelled)
            with (destination/MARKER).open('x', encoding='utf-8') as stream:
                stream.write(json.dumps({'schema':1, 'platform':platform, 'author':'djultra64'})+'\n')
            reservation.unlink()
            report('complete', 1, 1, 'Max Spin está listo para jugar.')
            return destination
        except BaseException:
            try:
                _remove_owned(destination)
                if existed:
                    destination.mkdir()
            except (OSError, ValueError):
                # A locked or redirected folder must not mask the setup error.
                pass
            raise


def _cinematic_default():
    # Read the same release profile used to configure both native builds.
    base = Path(sys.executable if getattr(sys, 'frozen', False) else __file__).resolve().parents[1]
    try:
        settings = json.loads((base/'recomplauncher.json').read_bytes())['settings']
        value = next(s['defaults']['cinematic_fps'] for s in settings if s['id'] == 'cinematic_fps')
        if value in ('60', 'original'):
            return value
    except (OSError, ValueError, KeyError, TypeError, StopIteration):
        pass
    return 'original'


def write_initial_graphics(root, *, fullscreen=False):
    """Return True only when creating a new INI matching the native menu."""
    graphics = root/'Settings/graphics.ini'
    _plain_parents(graphics)
    if graphics.exists():
        return False
    mode = 'fullscreen' if fullscreen else 'windowed'
    with graphics.open('x', encoding='utf-8', newline='\n') as out:
        out.write(
            '# Max Spin settings format. Restart the game to apply changes.\nversion=1\n'
            '# 16:9 height in pixels. Choose 720, 900, 1080, 1440, 1800 or 2160.\nresolution_height=720\n'
            '# Game AA (guest) usually uses one sample in matches. ssaa2x2 doubles both axes before viewport fitting.\n'
            '# 1080p with SSAA is 1:1 at 4K. Hardware limits drop SSAA first, then resolution. See MaxSpin.log.\naa=guest\n'
            '# Selected menu sprites. Choose original, superxbr2x or superxbr4x.\nfilter2d=original\n'
            '# Game speed is calibrated for 60 FPS.\nframe_cap=60\n'
            f'# Use windowed or fullscreen (desktop resolution).\nwindow_mode={mode}\n'
            '# Game language. Choose english, french or german.\nlanguage=english\n'
            '# 60 starts each supported sequence at 60 FPS. Sustained overload can return it to 30 until the next sequence.\n'
            f'# Choose 60 or original. Original keeps the game\'s timing.\ncinematic_fps={_cinematic_default()}\n'
        )
    return True


def _state_directories(root, managed=False):
    cache = root/('cache' if managed else 'Cache')
    directories = [root/'Saves', root/'Settings', root/'Logs']
    directories.extend(cache/name for name in ('Temp', 'Sessions', 'Shaders', 'Config', 'Data', 'LocalAppData'))
    if managed:
        directories.extend(root/'characters'/str(slot) for slot in range(1, 33))
    else:
        directories.append(root/'native-linux/cache')
    for path in directories:
        _plain_parents(path)
        path.mkdir(mode=0o700, parents=True, exist_ok=True)


def _rotate_log(earlier, older):
    # A Windows log reader can briefly hold the source (32) or the
    # destination (5). Only retry the blocked move, never the entire chain.
    for attempt in range(13):
        try:
            earlier.replace(older)
            return
        except PermissionError as error:
            if (attempt == 12 or os.name != 'nt'
                    or getattr(error, 'winerror', None) not in (5, 32, 33)):
                raise
            time.sleep(.025)
            _plain_parents(earlier)
            _plain_parents(older)


def session_log(directory):
    """Rotate complete sessions, keeping one file across all mode changes."""
    paths = [Path(directory)/name for name in ('MaxSpin.log', 'MaxSpin-1.log', 'MaxSpin-2.log')]
    for path in paths:
        _plain_parents(path)
        if path.exists() and not path.is_file():
            raise OSError(f'Expected a regular file at {path}')
    for earlier, older in reversed(list(zip(paths, paths[1:]))):
        if earlier.is_file():
            _rotate_log(earlier, older)
    return paths[0].open('xb')


def write_log_header(log):
    log.write(f'Max Spin {VERSION}\n'.encode('ascii'))
    version = os.environ.get('RECOMPLAUNCHER_VERSION', '')
    if version and len(version) <= 64 and version.isascii() and all(
            c.isalnum() or c in '.+-_' for c in version):
        log.write(f'RecompLauncher {version}\n'.encode('ascii'))
    log.flush()


def try_session_lock(fd):
    """Return the locked descriptor, or None only where flock is unavailable."""
    import fcntl
    try:
        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError as error:
        if error.errno not in (errno.ENOLCK, errno.EOPNOTSUPP, errno.ENOTSUP, errno.ENOSYS):
            raise
        return None
    return fd


@contextmanager
def session_lock_descriptor(path, inherited):
    """Own the supervisor's copy of the descriptor until the session ends."""
    _plain_parents(path)
    if inherited is None:
        path.parent.mkdir(mode=0o700, exist_ok=True)
        fd = os.open(path, os.O_RDWR | os.O_CREAT | os.O_NOFOLLOW | os.O_NONBLOCK, 0o600)
    else:
        fd = int(inherited)
        if not 3 <= fd <= 0x7fffffff or not os.path.samestat(os.fstat(fd), path.lstat()):
            raise ValueError('La instalación está incompleta.')
    try:
        if not stat.S_ISREG(os.fstat(fd).st_mode):
            raise ValueError(f'Expected a regular file at {path}')
        yield fd
    finally:
        # Do not LOCK_UN here. The child's inherited descriptor keeps the lock.
        os.close(fd)


@contextmanager
def standalone_lock(root, inherited=None):
    """Share a Linux lock with the supervisor, window host and workers."""
    with session_lock_descriptor(Path(root)/'Cache/MaxSpin.lock', inherited) as fd:
        try:
            locked = try_session_lock(fd)
        except BlockingIOError as error:
            raise ValueError('Max Spin is already running.') from error
        yield locked


def launch_command(root, platform=None, *, data=None, assets=None):
    root = Path(root).resolve()
    managed = data is not None
    if managed:
        if assets is None or not assets.is_relative_to(data/'game'):
            raise ValueError('The prepared game is missing. Run Easy Setup again.')
        state, cache, resources = data, data/'cache', data/'cache/resources'
    else:
        try:
            manifest = json.loads((root/MARKER).read_text(encoding='utf-8'))
        except (ValueError, RecursionError) as error:
            raise ValueError('La instalación está incompleta.') from error
        if not isinstance(manifest, dict) or manifest.get('schema') != 1:
            raise ValueError('La instalación está incompleta.')
        platform = platform or manifest.get('platform')
        if platform not in ('windows', 'linux'):
            raise ValueError('La instalación está incompleta.')
        state, cache, resources, assets = root, root/'Cache', root/'native-linux/cache', root/'assets'
    _state_directories(state, managed)
    env = os.environ.copy()
    env.update({'MAX_SPIN_PORTABLE_ROOT':str(root), 'PYTHONDONTWRITEBYTECODE':'1',
                'TOPSPIN_GRAPHICS_INI':str(state/'Settings/graphics.ini'),
                'TOPSPIN_PERSISTENT_WINDOW':'1', 'RECOMP_SHADER_CACHE':str(cache/'Shaders'),
                'TMPDIR':str(cache/'Temp'), 'TEMP':str(cache/'Temp'), 'TMP':str(cache/'Temp'),
                'XDG_CACHE_HOME':str(cache), 'XDG_CONFIG_HOME':str(cache/'Config'),
                'XDG_DATA_HOME':str(cache/'Data'), 'LOCALAPPDATA':str(cache/'LocalAppData'),
                'APPDATA':str(cache/'Config'), 'MESA_SHADER_CACHE_DIR':str(cache/'Shaders'),
                '__GL_SHADER_DISK_CACHE_PATH':str(cache/'Shaders'), 'RECOMP_RUNTIME_QUIET':'1',
                'RECOMP_PAD_HOST':'1', 'RECOMP_PB_EXEC':'1', 'RECOMP_VBLANK':'1',
                'RECOMP_USB':'1', 'RECOMP_TITLE_KEVENTS':'1', 'RECOMP_CONTIG_RECLAIM':'1',
                'RECOMP_GUEST_TARGETS':'1', 'RECOMP_NO_FENCE_CATCHUP':'1', 'RECOMP_NO_FENCE_FOLLOW':'1',
                'RECOMP_WATCHDOG_SECS':'0'})
    for key in tuple(env):
        if key.startswith('TOPSPIN_VISUAL_') or key in ('RECOMP_HEADLESS','RECOMP_PAD_SCRIPT','RECOMP_PAD_PRESS','RECOMP_INPUT_VIRTUAL_PADS'):
            env.pop(key)
    if managed:
        env['RECOMPLAUNCHER_DATA'] = str(state)
        # The launcher's INI is authoritative even after a developer session.
        for key in ('TOPSPIN_INTERNAL_HEIGHT', 'TOPSPIN_RENDER_SCALE', 'TOPSPIN_SESSION_INTERNAL_HEIGHT'):
            env.pop(key, None)
    else:
        # The wizard installs a self-contained copy even if it was opened
        # from a process with a different launcher's environment.
        env.pop('RECOMPLAUNCHER_DATA', None)
    if platform == 'windows':
        env['MAX_SPIN_PYTHON'] = str(root/'portable-runtime/MaxSpin-Setup.exe')
        command = [str(root/'MaxSpin.exe'), '--assets', str(assets), '--resources', str(resources),
                   '--saves', str(state/'Saves'), '--graphics', str(state/'Settings/graphics.ini'), '--characters', str(state/'characters')]
    elif platform == 'linux':
        command = [str(root/'portable-runtime/MaxSpin-Setup'), '--tool', str(root/'native-linux/launch.py'),
                   'menu', '--build-dir', str(root/'bin'), '--assets', str(assets), '--saves', str(state/'Saves'),
                   '--characters', str(state/'characters')]
        env['LD_LIBRARY_PATH'] = str(root/'bin')
    else: raise ValueError('Plataforma no compatible.')
    return command, env, state/'Logs' if managed else root
