#!/usr/bin/env python3
"""Archive a directory assembled by tools/pack_release.py.

Own work: djultra64. Linux produces a .tar.gz and a type-2 AppImage of the same
folder; Windows produces a .zip. Add --windows-package to the Linux invocation
to build both sets at once and --source-archive to include a prepared source tarball.
RecompLauncher copies get their own checksum list. The staged directory is
only read, the output directory must be new, and nothing is
downloaded, installed or published. mksquashfs and the AppImage runtime are
local files that the caller names.
"""
import argparse
import gzip
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import shutil
import stat
import struct
import subprocess
import sys
import tarfile
import tempfile
import time
import zipfile

sys.dont_write_bytecode = True
_spec = importlib.util.spec_from_file_location('pack_release', Path(__file__).resolve().with_name('pack_release.py'))
pack = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(pack)

APPIMAGE_ASSETS = Path(__file__).resolve().parent / 'appimage'
# 1980-01-01, the earliest time a ZIP entry can hold.
DEFAULT_EPOCH = 315532800
MANIFEST = 'RELEASE_MANIFEST.json'
RUNTIME_LICENSES = 'licenses/appimage-runtime'
LAUNCHER_FILES = ('AppRun', 'maxspin.desktop', 'maxspin.svg', '.DirIcon', RUNTIME_LICENSES)


def file_mode(path):
    if os.name == 'nt':
        raise ValueError('Linux archives need a POSIX host: Windows cannot preserve execute permissions')
    return stat.S_IMODE(os.lstat(path).st_mode) & 0o777


def set_mode(path, mode):
    os.chmod(path, mode)
    if file_mode(path) != mode:
        raise ValueError('this filesystem does not keep permissions: ' + str(path.parent))


def scan(package):
    """List (name, path, is_directory) for a tree of plain files and folders."""
    isjunction = getattr(os.path, 'isjunction', lambda path: False)
    result, pending = [], [package]
    while pending:
        with os.scandir(pending.pop()) as found:
            for item in found:
                path = Path(item.path)
                name = path.relative_to(package).as_posix()
                if item.is_symlink() or isjunction(item.path):
                    raise ValueError('link in package: ' + name)
                directory = item.is_dir(follow_symlinks=False)
                if directory:
                    pending.append(path)
                elif not item.is_file(follow_symlinks=False):
                    raise ValueError('special file in package: ' + name)
                result.append((name, path, directory))
    return sorted(result)


def verify_package(package, platform, version):
    """Require exactly the files and contents that pack_release.py recorded."""
    try:
        raw = (package / MANIFEST).read_bytes()
        manifest = json.loads(raw)
        if manifest['version'] != 1 or manifest['project'] != 'Max Spin' or not isinstance(manifest['files'], dict):
            raise ValueError('unsupported manifest')
        if manifest['platform'] != platform:
            raise ValueError('platform mismatch: the package was built for ' + str(manifest['platform']))
        if 'release' in manifest and manifest['release'] != version:
            raise ValueError(f"{platform} manifest release {manifest['release']!r} does not match --version {version}")
    except (OSError, KeyError, TypeError, ValueError) as error:
        raise ValueError('not a packaged release: ' + str(error)) from error
    entries = scan(package)
    if any(name.split('/')[0].casefold() == 'recompdata' for name, _, _ in entries):
        raise ValueError('never ship recompdata (managed user data)')
    expected = {**manifest['files'], MANIFEST: hashlib.sha256(raw).hexdigest()}
    actual = {name: path for name, path, directory in entries if not directory}
    for message, names in (('unlisted file in package', set(actual) - set(expected)),
                           ('file missing from package', set(expected) - set(actual))):
        if names:
            raise ValueError(message + ': ' + ', '.join(sorted(names)[:5]))
    for name, path in actual.items():
        if pack.sha(path) != expected[name]:
            raise ValueError('file changed after packaging: ' + name)
    pack.check_launcher(package, platform)
    if platform == 'windows':
        required = ['MaxSpin.exe', 'portable-runtime/MaxSpin-Setup.exe']
    else:
        required = ['MaxSpin.sh', 'portable-runtime/MaxSpin-Setup']
    for name in required:
        if name not in actual:
            raise ValueError('file missing from package: ' + name)
    if platform == 'linux':
        for name in required + [name for name in actual if name.startswith('bin/topspin_')
                                 or name == 'bin/MaxSpin-ShaderPrep']:
            if not file_mode(actual[name]) & 0o100:
                raise ValueError('execute permission was lost (copy the package keeping permissions): ' + name)
        if b'\r' in actual['MaxSpin.sh'].read_bytes():
            raise ValueError('MaxSpin.sh has CRLF line endings and cannot run on Linux')
    return entries, expected


def stream_sha(stream):
    checksum = hashlib.sha256()
    for block in iter(lambda: stream.read(1024 * 1024), b''):
        checksum.update(block)
    return checksum.hexdigest()


def require_same(found, expected):
    if found != expected:
        raise ValueError('archive differs from the manifest; did the package change while archiving?')


def write_tar(output, entries, expected, epoch):
    with output.open('xb') as raw, \
            gzip.GzipFile(filename='', mode='wb', fileobj=raw, mtime=0, compresslevel=6) as packed, \
            tarfile.open(fileobj=packed, mode='w', format=tarfile.PAX_FORMAT) as bundle:
        for name, path, directory in entries:
            info = tarfile.TarInfo(name)
            info.mtime, info.mode, info.uname, info.gname = epoch, file_mode(path), 'root', 'root'
            if directory:
                info.type = tarfile.DIRTYPE
                bundle.addfile(info)
            else:
                info.size = path.stat().st_size
                with path.open('rb') as stream:
                    bundle.addfile(info, stream)
    with tarfile.open(output, 'r:gz') as bundle:
        require_same({member.name: stream_sha(bundle.extractfile(member))
                      for member in bundle if member.isfile()}, expected)


def write_zip(output, entries, expected, epoch):
    with zipfile.ZipFile(output, 'x') as bundle:
        for name, path, directory in entries:
            info = zipfile.ZipInfo(name + '/' if directory else name, time.gmtime(epoch)[:6])
            # Fixed MS-DOS attributes: identical output from any build host.
            info.create_system = 0
            info.external_attr = 0x10 if directory else 0x20
            if directory:
                bundle.writestr(info, b'')
                continue
            info.compress_type = zipfile.ZIP_DEFLATED
            info.file_size = path.stat().st_size
            with path.open('rb') as source, bundle.open(info, 'w') as target:
                shutil.copyfileobj(source, target, 1024 * 1024)
    found = {}
    with zipfile.ZipFile(output) as bundle:
        for info in bundle.infolist():
            if not info.is_dir():
                with bundle.open(info) as stream:
                    found[info.filename] = stream_sha(stream)
    require_same(found, expected)


def read_runtime(path):
    """Accept only a bare x86-64 type-2 runtime, ready to have SquashFS appended."""
    data = path.read_bytes()
    if (len(data) < 64 or data[:6] != b'\x7fELF\x02\x01' or data[8:11] != b'AI\x02'
            or struct.unpack_from('<H', data, 18)[0] != 62):
        raise ValueError('AppImage runtime must be an x86-64 type-2 runtime: ' + str(path))
    table, = struct.unpack_from('<Q', data, 40)
    width, count = struct.unpack_from('<HH', data, 58)
    end = table + width * count
    if count and width >= 40 and end <= len(data):
        offset, size = struct.unpack_from('<QQ', data, end - width + 24)
        end = max(end, offset + size)
    # The runtime looks for its filesystem where its own ELF image ends.
    if end != len(data):
        raise ValueError('AppImage runtime is truncated or already carries a payload: ' + str(path))
    return data


def build_appdir(appdir, entries, expected, license_path):
    """Copy the verified folder and add only the AppImage launcher files."""
    names = {name for name, _, _ in entries}
    for name in LAUNCHER_FILES:
        if name in names:
            raise ValueError('package already contains AppImage file: ' + name)
    appdir.mkdir()
    directories = []
    for name, path, directory in entries:
        target = appdir / name
        if directory:
            target.mkdir()
            directories.append((target, file_mode(path)))
        else:
            shutil.copyfile(path, target)
            if pack.sha(target) != expected[name]:
                raise ValueError('file changed while archiving: ' + name)
            set_mode(target, file_mode(path))

    def add(name, data, mode=0o644):
        (appdir / name).write_bytes(data)
        set_mode(appdir / name, mode)

    def asset(name):
        return (APPIMAGE_ASSETS / name).read_bytes().replace(b'\r\n', b'\n')

    add('AppRun', asset('AppRun'), 0o755)
    add('maxspin.desktop', asset('maxspin.desktop'))
    add('maxspin.svg', asset('maxspin.svg'))
    add('.DirIcon', asset('maxspin.svg'))
    for folder in ('licenses', RUNTIME_LICENSES):
        if folder not in names:
            (appdir / folder).mkdir()
            directories.append((appdir / folder, 0o755))
    add(RUNTIME_LICENSES + '/' + license_path.name, license_path.read_bytes())
    for target, mode in reversed(directories):
        set_mode(target, mode)
    # The mounted or extracted root must be readable whatever the staging mode.
    set_mode(appdir, 0o755)


def write_appimage(output, appdir, runtime, mksquashfs, epoch):
    image = appdir.with_name('image.squashfs')
    command = [str(mksquashfs), str(appdir), str(image), '-noappend', '-all-root', '-no-xattrs',
               '-no-progress', '-comp', 'gzip', '-mkfs-time', str(epoch), '-all-time', str(epoch)]
    # mksquashfs rejects SOURCE_DATE_EPOCH combined with explicit timestamps.
    environment = {key: value for key, value in os.environ.items() if key != 'SOURCE_DATE_EPOCH'}
    result = subprocess.run(command, capture_output=True, text=True, errors='replace', env=environment)
    if result.returncode:
        raise ValueError('mksquashfs failed: ' + (result.stderr or result.stdout).strip())
    with image.open('rb') as source:
        if source.read(4) != b'hsqs':
            raise ValueError('mksquashfs did not produce a SquashFS image')
        source.seek(0)
        with output.open('xb') as target:
            target.write(runtime)
            shutil.copyfileobj(source, target, 1024 * 1024)
    set_mode(output, 0o755)


def archive(package, platform, version, output, epoch=DEFAULT_EPOCH,
            mksquashfs=None, appimage_runtime=None, runtime_license=None, *, windows_package=None,
            source_archive=None):
    """Create the release files in a new directory and return {name: sha256}."""
    if (not re.fullmatch(r'[0-9]+(?:\.[0-9]+){1,3}(?:-[0-9A-Za-z]+(?:\.[0-9A-Za-z]+)*)?', version)
            # RecompLauncher ignores release files whose names carry these words.
            or re.search(r'debug|symbols|pdb|source', version, re.I)):
        raise ValueError('version must look like 1.2.0 or 1.2.0-beta.1')
    if platform not in ('linux', 'windows'):
        raise ValueError('unknown platform')
    if not DEFAULT_EPOCH <= epoch < 2 ** 32:
        raise ValueError('epoch must be between 1980 and 2106')
    packages = {platform: Path(package).resolve()}
    if windows_package is not None:
        if platform != 'linux':
            raise ValueError('--windows-package needs a Linux package as the primary input')
        packages['windows'] = Path(windows_package).resolve()
    if source_archive is not None:
        source_archive = Path(source_archive)
        if not source_archive.is_file():
            raise ValueError('source archive file not found: ' + str(source_archive))
    output = Path(output).absolute()
    if output.exists() or output.is_symlink():
        raise ValueError('output must be a new directory; earlier releases are never replaced')
    for root in packages.values():
        if output.resolve().is_relative_to(root) or root.is_relative_to(output.resolve()):
            raise ValueError('output must be outside the package directory')
        if not root.is_dir():
            raise ValueError('package directory not found: ' + str(root))
    if platform == 'linux':
        inputs = (mksquashfs, appimage_runtime, runtime_license)
        if not all(item and Path(item).is_file() for item in inputs):
            raise ValueError('the AppImage needs --mksquashfs, --appimage-runtime and --runtime-license files')
        mksquashfs, appimage_runtime, runtime_license = (Path(item).resolve() for item in inputs)
        runtime = read_runtime(appimage_runtime)
    verified = {system: verify_package(root, system, version) for system, root in packages.items()}
    output.parent.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix='.max-spin-archive-', dir=output.parent))
    try:
        release = work / 'release'
        release.mkdir()
        stem = 'MaxSpin-v' + version
        names, copies = [], {}
        if 'windows' in verified:
            name = stem + '-Windows-x64.zip'
            write_zip(release / name, *verified['windows'], epoch)
            names.append(name)
            copies[f'Max-Spin-v{version}-windows-x86_64.zip'] = name
        if 'linux' in verified:
            entries, expected = verified['linux']
            name, image = stem + '-Linux-x64.tar.gz', stem + '-Linux-x64.AppImage'
            write_tar(release / name, entries, expected, epoch)
            build_appdir(work / 'AppDir', entries, expected, runtime_license)
            write_appimage(release / image, work / 'AppDir', runtime, mksquashfs, epoch)
            names.extend((name, image))
            copies[f'Max-Spin-v{version}-linux-x86_64.tar.gz'] = name
        if source_archive is not None:
            name = stem + '-source.tar.gz'
            shutil.copyfile(source_archive, release / name)
            names.append(name)
        checksums = {name: pack.sha(release / name) for name in sorted(names)}
        for alias, original in copies.items():
            shutil.copyfile(release / original, release / alias)
            checksums[alias] = pack.sha(release / alias)
            if checksums[alias] != checksums[original]:
                raise ValueError('RecompLauncher copy differs from ' + original)
        for filename, group in [('SHA256SUMS', sorted(names)), ('SHA256SUMS-RecompLauncher.txt', copies)]:
            lines = ''.join(f'{checksums[name]}  {name}\n' for name in group)
            (release / filename).write_bytes(lines.encode('ascii'))
        # Claim the directory exclusively, then move in the finished files.
        output.mkdir()
        for path in sorted(release.iterdir()):
            os.replace(path, output / path.name)
    finally:
        shutil.rmtree(work)
    return checksums


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--package', type=Path, required=True, help='directory written by tools/pack_release.py')
    parser.add_argument('--platform', choices=('linux', 'windows'), required=True)
    parser.add_argument('--windows-package', type=Path, help='Linux: also archive a staged Windows package')
    parser.add_argument('--source-archive', type=Path, help='include this prepared source tar.gz in SHA256SUMS')
    parser.add_argument('--version', required=True, help='release version without a leading v, such as 1.2.0')
    parser.add_argument('--output', type=Path, required=True, help='new directory for the release files')
    parser.add_argument('--epoch', type=int, help='timestamp for every entry; default SOURCE_DATE_EPOCH or 1980-01-01')
    parser.add_argument('--mksquashfs', type=Path, help='Linux: local mksquashfs 4.4 or newer')
    parser.add_argument('--appimage-runtime', type=Path, help='Linux: local x86-64 type-2 runtime file')
    parser.add_argument('--runtime-license', type=Path, help='Linux: license notices of that runtime')
    args = parser.parse_args(argv)
    try:
        epoch = args.epoch if args.epoch is not None else int(os.environ.get('SOURCE_DATE_EPOCH', DEFAULT_EPOCH))
        checksums = archive(args.package, args.platform, args.version, args.output, epoch,
                            args.mksquashfs, args.appimage_runtime, args.runtime_license,
                            windows_package=args.windows_package, source_archive=args.source_archive)
    except (OSError, ValueError, struct.error, tarfile.TarError, zipfile.BadZipFile) as error:
        parser.exit(2, 'Max Spin archiving failed: ' + str(error) + '\n')
    for name, checksum in checksums.items():
        print(checksum + '  ' + name)
    print('Archived locally. Platform acceptance and upload are separate steps.')


if __name__ == '__main__':
    main()
