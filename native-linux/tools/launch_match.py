#!/usr/bin/env python3
"""Launch the local Vulkan match prototype. Own work by djultra64."""
import argparse
import fcntl
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from portable import shader_cache
from portable.install import _plain_parents


def _valid_book(path, seed):
    if not path.is_file() or not 32 < path.stat().st_size <= 32+256*80:
        return False
    data = path.read_bytes()
    if not 32 < len(data) <= 32+256*80:
        return False
    magic, revision, expected, count, stride = struct.unpack_from('<8sQQII', data)
    if (magic != b'MSVKPS01' or revision != seed or not 0 < count <= 256
            or stride != 80 or len(data) != 32+count*stride):
        return False
    value = revision
    for byte in data[32:]:
        value = ((value ^ byte) * 0x100000001b3) & 0xffffffffffffffff
    return value == expected


def restore_materials(root, files, cache):
    """Recover local fragment modules and the known recipes after cache loss."""
    prefix = 'native-linux/cache/match-startup/'
    restored = 0
    if prefix+'match-pipelines.bin' not in files or not any(name.startswith(prefix+'spirv/') for name in files):
        raise ValueError('Falta el conjunto local de materiales para la precarga')
    for name, expected in files.items():
        if not name.startswith(prefix):
            continue
        relative = name[len(prefix):]
        if not re.fullmatch(r'match-pipelines\.bin|spirv/[0-9a-f]{16}\.ps\.spv', relative):
            raise ValueError('Ruta de precarga inválida')
        source, dest = root/name, cache/relative
        _plain_parents(source)
        _plain_parents(dest)
        if not source.is_file() or not 32 < source.stat().st_size <= 16*1024*1024+56:
            raise ValueError('Falta un recurso de precarga local')
        data = source.read_bytes()
        if hashlib.sha256(data).hexdigest() != expected:
            raise ValueError('La copia de precarga local cambió')
        if relative == 'match-pipelines.bin':
            seed = struct.unpack_from('<Q', data, 8)[0]
            if not _valid_book(source, seed):
                raise ValueError('Índice de precarga incorrecto')
            if _valid_book(dest, seed):
                continue  # Preserve recipes learned on this graphics card.
        elif dest.is_file() and dest.stat().st_size == len(data) and dest.read_bytes() == data:
            continue
        with tempfile.NamedTemporaryFile(dir=dest.parent, delete=False) as tmp:
            staged = Path(tmp.name)
            try:
                tmp.write(data)
                tmp.close()
                os.replace(staged, dest)
            finally:
                staged.unlink(missing_ok=True)
        restored += 1
    return restored


def preflight(root):
    release = json.loads((root/'RELEASE_MANIFEST.json').read_bytes())
    if release['platform'] != 'linux' or os.environ.get('MAXSPIN_VK_MATCH') != '1':
        raise ValueError('El prototipo Vulkan requiere la instalación local de Linux')
    files = release['files']
    cache = root/'Cache/Shaders'
    _plain_parents(cache/'spirv')
    (cache/'spirv').mkdir(parents=True, exist_ok=True)
    with os.fdopen(os.open(cache/'.prepare.lock', os.O_CREAT | os.O_RDWR | os.O_NOFOLLOW, 0o600), 'r+b') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        # Private prototypes may have supplied an initial cache. Retail
        # packages build the complete catalogue locally with ShaderPrep.
        restored = (restore_materials(root, files, cache)
                    if any(k.startswith('native-linux/cache/match-startup/') for k in files) else 0)
        result = shader_cache.prepare(root, 'linux', files, root/'assets', cache)
        if not result or result[2] or not sum(result):
            raise ValueError('No se completó la preparación de los shaders de partido')
        compiled, reused, _ = result
        return f'compilados={compiled} reutilizados={reused} archivos_restaurados={restored}'


def request_match_data(assets):
    """Let Linux read the common archives while the menu is running."""
    if not hasattr(os, 'posix_fadvise') or not hasattr(os, 'POSIX_FADV_WILLNEED'):
        return 0
    requested = 0
    for name in ('GamePart.wad', 'GameIni.wad', 'Db.wad'):
        path = assets/'Media/Wads'/name
        try:
            _plain_parents(path)
            fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK | os.O_NOFOLLOW)
            try:
                info = os.fstat(fd)
                if stat.S_ISREG(info.st_mode) and 0 < info.st_size <= 64*1024*1024 - requested:
                    os.posix_fadvise(fd, 0, info.st_size, os.POSIX_FADV_WILLNEED)
                    requested += info.st_size
            finally:
                os.close(fd)
        except (OSError, ValueError):
            # Optional I/O hint. The worker validates and loads its own view.
            continue
    return requested


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--prepare-only', action='store_true')
    args = parser.parse_args()
    os.chdir(ROOT)
    os.environ.update(MAXSPIN_VK_MATCH='1', MAXSPIN_NATIVE_SCENE='1')
    try:
        print('Preparando los shaders del partido…', flush=True)
        message = preflight(ROOT)
        print(message, flush=True)
        if args.prepare_only:
            return 0
        request_match_data(ROOT/'assets')
        from portable.app import launch
        status = launch(ROOT).wait()
        if not status:
            return 0
        message = f'El juego terminó con el código {status}. Consulta {ROOT / "Logs/MaxSpin.log"}.'
    except (KeyError, OSError, ValueError) as error:
        message = str(error)
    print(f'Max Spin · {message}', file=sys.stderr, flush=True)
    dialog = shutil.which('kdialog')
    if not args.prepare_only and dialog and (os.environ.get('DISPLAY') or os.environ.get('WAYLAND_DISPLAY')):
        subprocess.run([dialog, '--title', 'Max Spin Vulkan 10', '--error', message], check=False)
    return 1


if __name__ == '__main__':
    raise SystemExit(main())
