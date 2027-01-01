#!/usr/bin/env python3
"""Package Max Spin native builds and portable runtime relinking materials.

Own work: djultra64. Inputs are explicit local artifacts; no network access or
machine control. Raw build metadata and original game files are never copied.
"""
import argparse
from collections import deque
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import struct
import subprocess
import tempfile

IMAGES = ('boot', 'menu', 'game', 'career', 'training', 'playercreator', 'shop', 'online', 'stop')
SYSTEM_DLLS = frozenset('''kernel32.dll kernelbase.dll ntdll.dll user32.dll gdi32.dll
 gdi32full.dll advapi32.dll shell32.dll shlwapi.dll ole32.dll oleaut32.dll uuid.dll
 comdlg32.dll comctl32.dll ws2_32.dll winmm.dll imm32.dll version.dll setupapi.dll
 hid.dll cfgmgr32.dll bcrypt.dll crypt32.dll secur32.dll iphlpapi.dll dnsapi.dll
 dwmapi.dll dinput8.dll dxgi.dll d3d11.dll d3d12.dll dxguid.dll dwrite.dll
 d2d1.dll uxtheme.dll powrprof.dll msimg32.dll opengl32.dll glu32.dll avrt.dll
 propsys.dll wintrust.dll normaliz.dll rpcrt4.dll winhttp.dll wininet.dll
 urlmon.dll psapi.dll dbghelp.dll msvcrt.dll ucrtbase.dll winspool.drv windowscodecs.dll
 shcore.dll wtsapi32.dll dxva2.dll mf.dll mfplat.dll mfreadwrite.dll mfuuid.dll
 mmdevapi.dll ksuser.dll msacm32.dll oleacc.dll vfw32.dll userenv.dll
 combase.dll dhcpcsvc.dll netapi32.dll wldap32.dll ncrypt.dll usp10.dll
 authz.dll win32u.dll cabinet.dll xinput1_4.dll xinput9_1_0.dll xaudio2_8.dll xaudio2_9.dll'''.split())
SOURCE_EXCLUDE = frozenset(('.git', '.github', 'agents.md', '.venv', '__pycache__', 'assets', 'build', 'bin', 'out',
                            'reports', 'analysis', 'cache', 'logs', 'saves', 'manual-builds',
                            'research', 'deps', 'sdk', 'xdk', 'proposed', 'save-backups'))
PRIVATE_DIRECTORY_NAMES = frozenset(('userdata', 'udata', 'titledata', 'tdata', 'cmakefiles',
                                     'recompdata', 'settings', '.pytest_cache', '.mypy_cache',
                                     '.ruff_cache', 'portable-runtime'))
BUILD_METADATA_NAMES = frozenset(('build.ninja', 'rules.ninja', 'compile_commands.json', 'cmakecache.txt'))
FORBIDDEN_SUFFIXES = frozenset(('.xbe', '.iso', '.xiso', '.xpr', '.abc', '.rui', '.ruirr', '.pml', '.spv',
                                '.xmv', '.xwb', '.xsb', '.wad', '.msd', '.img', '.chd', '.cci', '.cso',
                                '.log', '.pyc', '.exe', '.dll', '.o', '.obj', '.a', '.lib', '.rsp', '.pdb'))
ARTIFACT_SUFFIXES = ('.o', '.obj', '.a', '.lib', '.def', '.res')
# A packaged document must not name anyone's home folder; placeholders and
# words like "AppData/home/system" stay allowed.
HOME_FOLDER = re.compile(r'(?<![\w.])(?:/var)?/home/[^/\s`\'"|<>$%{}*]+'
                         r'|(?<!\w)[A-Za-z]:[/\\]Users[/\\][^/\\\s`\'"|<>$%{}*]+', re.I)


def sha(path):
    h = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            h.update(block)
    return h.hexdigest()


def runtime_receipt(source, platform):
    """Identify the frozen Python code separately from the native workers."""
    modules = {p.name: sha(p) for p in sorted((source/'portable').glob('*.py')) if p.is_file()}
    if not {'app.py', 'recomplauncher.py'} <= modules.keys():
        raise ValueError('missing portable runtime sources')
    return {'schema': 2, 'platform': platform, 'format': 'onedir', 'self_check': True,
            'modules': modules}


def ensure_icu_notices(bundle):
    """Carry the matching notice for ICU builds bundled by Qt for Python."""
    pattern = re.compile(r'(?:libicu[a-z0-9]+\.so\.([0-9]+)(?:\.[0-9]+)*|icu[a-z]+([0-9]+)d?\.dll)', re.I)
    majors = {match[1] or match[2] for path in (bundle/'_internal').rglob('*')
              if (match := pattern.fullmatch(path.name))}
    for major in sorted(majors):
        notice = bundle/'licenses/ICU'/f'ICU-{major}-LICENSE.txt'
        if notice.is_file() and notice.stat().st_size:
            continue
        if major != '73':
            raise ValueError(f'Include the notice for ICU {major} in licenses/ICU/{notice.name}')
        original = Path(__file__).resolve().parents[1]/'portable/licenses/ICU-73.2.txt'
        if sha(original) != 'f3005e195ff74d8812cc1f182a1c446fab678d70a10e3dada497585befee5416':
            raise ValueError('Incorrect ICU 73.2 notice')
        notice.parent.mkdir(exist_ok=True, parents=True)
        shutil.copyfile(original, notice)


def copy_portable_runtime(runtime, destination, platform):
    """Require a checked onedir frontend: no host Python or temp extraction."""
    runtime = Path(runtime)
    executable = runtime / ('MaxSpin-Setup.exe' if platform == 'windows' else 'MaxSpin-Setup')
    receipt = runtime / 'PORTABLE_RUNTIME.json'
    try:
        metadata = json.loads(receipt.read_text())
    except (OSError, ValueError) as error:
        raise ValueError('missing portable runtime build receipt') from error
    if (not executable.is_file() or not (runtime/'_internal').is_dir()
            or not any('python' in p.name.lower() for p in (runtime/'_internal').iterdir())):
        raise ValueError('incomplete portable runtime')
    if metadata != runtime_receipt(destination, platform):
        raise ValueError('stale portable runtime or wrong platform, rebuild with tools/build_portable.py')
    for name in ('LGPL-3.0.txt', 'GPL-3.0.txt', 'NOTICE.txt'):
        notice = runtime/'licenses/Qt'/name
        if not notice.is_file() or not notice.stat().st_size:
            raise ValueError(f'missing Qt notice in portable runtime: {name}')
    # Dereference only internal links: the distributable itself contains plain
    # files, avoiding Windows symlink privileges and install-time link writes.
    for entry in runtime.rglob('*'):
        if not entry.resolve().is_relative_to(runtime.resolve()):
            raise ValueError('portable runtime link escapes bundle')
    shutil.copytree(runtime, destination/'portable-runtime', symlinks=False)
    ensure_icu_notices(destination/'portable-runtime')


def collect_linux_libraries(binaries, destination):
    """Bundle ldd's non-glibc dependency closure, using exact loader names."""
    system = re.compile(r'^(?:ld-linux[^/]*|lib(?:c|m|pthread|dl|rt|resolv|util|anl)\.so(?:\..*)?)$')
    result = {}
    for binary in binaries:
        probe = subprocess.run(['ldd', str(binary)], capture_output=True, text=True)
        if probe.returncode or 'not found' in probe.stdout:
            raise ValueError('unresolved Linux runtime dependencies: '+binary.name+'\n'+probe.stdout+probe.stderr)
        for line in probe.stdout.splitlines():
            match = re.match(r'\s*(\S+)\s+=>\s+(/.*?)\s+\(0x[0-9a-fA-F]+\)', line)
            if not match: continue
            name, source = match.groups()
            if system.match(name): continue
            source = Path(source)
            checksum = sha(source)
            if name in result and result[name]['sha256'] != checksum:
                raise ValueError('conflicting Linux runtime library: '+name)
            target = destination/name
            if not target.exists(): shutil.copy2(source, target)
            result[name] = {'sha256':checksum}
            # Retain the installed distribution's authentic dependency notices.
            # Other build hosts can supply notices with --extra-license.
            if shutil.which('rpm'):
                owner = subprocess.run(['rpm','-qf','--qf','%{NAME}',str(source.resolve())],capture_output=True,text=True)
                if owner.returncode: continue
                inventory = subprocess.run(['rpm','-ql',owner.stdout],capture_output=True,text=True)
                for filename in inventory.stdout.splitlines():
                    notice = Path(filename)
                    if '/usr/share/licenses/' not in filename or not notice.is_file(): continue
                    output = destination.parent/'licenses/linux-libraries'/owner.stdout/notice.name
                    output.parent.mkdir(parents=True,exist_ok=True)
                    shutil.copy2(notice,output)
    return result


def normalized(value):
    return str(value).replace('\\', '/').rstrip('/')


def basename(value):
    return normalized(value).split('/')[-1]


def absolute(value):
    return str(value).startswith('/') or bool(re.match(r'^[A-Za-z]:[/\\]', str(value)))


def pe_imports(path):
    """Read normal and delay imports from a PE32/PE32+ file without executing it."""
    data = path.read_bytes()
    def unpack(fmt, at):
        size = struct.calcsize(fmt)
        if at < 0 or at + size > len(data):
            raise ValueError('truncated PE: ' + path.name)
        return struct.unpack_from(fmt, data, at)
    if data[:2] != b'MZ':
        raise ValueError('not a PE file: ' + path.name)
    pe, = unpack('<I', 0x3c)
    if data[pe:pe+4] != b'PE\0\0':
        raise ValueError('missing PE signature: ' + path.name)
    sections, = unpack('<H', pe + 6)
    optional_size, = unpack('<H', pe + 20)
    optional = pe + 24
    magic, = unpack('<H', optional)
    if magic not in (0x10b, 0x20b):
        raise ValueError('unsupported PE optional header')
    dd = optional + (96 if magic == 0x10b else 112)
    directory_count, = unpack('<I', dd - 4)
    image_base, = unpack('<I' if magic == 0x10b else '<Q', optional + (28 if magic == 0x10b else 24))
    if sections > 96 or optional_size < dd - optional:
        raise ValueError('invalid PE section/header bounds')
    section_start = optional + optional_size
    table = []
    for index in range(sections):
        start = section_start + 40 * index
        virtual_size, rva, raw_size, raw = unpack('<4I', start + 8)
        table.append((rva, max(virtual_size, raw_size), raw, raw_size))
    def offset(rva):
        for start, size, raw, raw_size in table:
            if start <= rva < start + size:
                delta = rva - start
                if delta >= raw_size or raw + delta >= len(data):
                    break
                return raw + delta
        if 0 <= rva < section_start:
            return rva
        raise ValueError('unmapped PE RVA in ' + path.name)
    def dll_name(rva):
        start = offset(rva)
        end = data.find(b'\0', start, min(len(data), start + 260))
        if end < 0:
            raise ValueError('unterminated PE import name')
        name = data[start:end].decode('ascii')
        if not re.fullmatch(r'[A-Za-z0-9_.+-]+\.(?:dll|drv)', name, re.I):
            raise ValueError('invalid PE dependency name: ' + name)
        return name
    result = set()
    for index, width in ((1, 20), (13, 32)):
        if directory_count <= index or dd + 8 * (index + 1) > optional + optional_size:
            continue
        rva, size = unpack('<2I', dd + 8 * index)
        if not rva:
            continue
        if size > 1024 * 1024:
            raise ValueError('unbounded PE import directory')
        start = offset(rva)
        for count in range(min(4096, max(1, size // width + 1))):
            fields = unpack('<' + 'I' * (width // 4), start + count * width)
            if not any(fields):
                break
            name_rva = fields[3] if index == 1 else fields[1]
            if index == 13 and not fields[0] & 1:
                name_rva -= image_base
            result.add(dll_name(name_rva))
        else:
            raise ValueError('unterminated PE import directory')
    return sorted(result, key=str.casefold)


class Paths:
    def __init__(self, maps):
        self.maps = sorted([(normalized(a), Path(b).resolve()) for a, b in maps],
                           key=lambda pair: len(pair[0]), reverse=True)

    def resolve(self, value, directory):
        clean = normalized(value)
        for prefix, local in self.maps:
            if clean.casefold() == prefix.casefold():
                return local
            if clean.casefold().startswith(prefix.casefold() + '/'):
                return local / clean[len(prefix)+1:]
        if os.name != 'nt' and re.match(r'^[A-Za-z]:/', clean):
            raise ValueError('unmapped Windows input path: ' + clean)
        path = Path(clean)
        if path.is_absolute():
            return path
        return self.resolve(directory, '.') / path if absolute(directory) else Path(directory).resolve() / path


def split_response(text):
    # Clang/GNU response syntax: backslashes before normal path characters are
    # literal; only quote/backslash escaping inside a quoted token is consumed.
    tokens, current, quote, i = [], [], None, 0
    while i < len(text):
        char = text[i]
        if char in ('"', "'"):
            if quote == char:
                quote = None
            elif quote is None:
                quote = char
            else:
                current.append(char)
        elif char == '\\' and i + 1 < len(text) and text[i+1] in ('"', '\\'):
            i += 1
            current.append(text[i])
        elif char.isspace() and quote is None:
            if current:
                tokens.append(''.join(current)); current = []
        else:
            current.append(char)
        i += 1
    if quote:
        raise ValueError('unterminated response-file quote')
    if current:
        tokens.append(''.join(current))
    return tokens


def ninja_commands(edges, platform):
    """Extract only expanded linker argv arrays. Never run a recorded command."""
    windows = platform == 'windows'
    names = {'topspin_' + image + ('.exe' if windows else '') for image in IMAGES}
    names.add('MaxSpin.exe' if windows else 'topspin_window_host')
    found = {}
    for edge in edges:
        output = edge.get('output', '').replace('\\', '/')
        name = output.rsplit('/', 1)[-1]
        command = edge.get('command')
        if name not in names or not command:
            continue  # Ninja's phony aliases have no command.
        if name in found:
            raise ValueError('duplicate Ninja link: ' + name)
        steps = [part.strip() for part in command.split(' && ') if ' -o ' in part]
        if len(steps) != 1:
            raise ValueError('unexpected Ninja link: ' + name)
        args = split_response(steps[0]) if windows else shlex.split(steps[0])
        if (args.count('-o') != 1 or args[-1] == '-o'
                or args[args.index('-o')+1].replace('\\', '/') != output
                or any(arg.startswith('@') for arg in args)):
            raise ValueError('unexpected Ninja link arguments: ' + name)
        found[name] = dict(directory=edge['directory'], arguments=args)
    if names != found.keys():
        raise ValueError('missing Ninja links: ' + ', '.join(sorted(names - found.keys())))
    return [found[name] for name in sorted(found)]


def ninja_specification(directory, platform, build):
    directory = directory.resolve()
    if not (directory/'build.ninja').is_file():
        raise ValueError('missing build.ninja in --ninja-build')
    edges = json.loads(subprocess.check_output(['ninja', '-C', str(directory), '-t', 'compdb', '-x']))
    commands = ninja_commands(edges, platform)
    for command in commands:
        args = command['arguments']
        output = Path(command['directory']) / args[args.index('-o')+1]
        if output.parent.resolve() != build:
            raise ValueError('Ninja link output is outside --build-root: ' + output.name)
    # Keep the identity, never the compiler installation path.
    toolchain = {}
    for file in sorted((directory/'CMakeFiles').glob('*/CMakeCCompiler.cmake')):
        variables = dict(re.findall(r'^set\(CMAKE_C_COMPILER_(ID|VERSION) "([^"]+)"\)',
                                    file.read_text(errors='replace'), re.M))
        if {'ID', 'VERSION'} <= variables.keys():
            toolchain['compiler'] = variables['ID'] + ' ' + variables['VERSION']
    return dict(commands=commands, toolchain=toolchain)


def expand_responses(arguments, directory, paths, depth=0):
    if depth > 4:
        raise ValueError('recursive response files')
    result = []
    for argument in arguments:
        if argument.startswith('@'):
            path = paths.resolve(argument[1:], directory)
            if path.stat().st_size > 16 * 1024 * 1024:
                raise ValueError('oversized response file')
            result.extend(expand_responses(split_response(path.read_text()), directory, paths, depth+1))
        else:
            result.append(argument)
    return result


def copy_source(source, destination):
    """Copy only already-curated public source, never follow symlinks."""
    for path in sorted(source.rglob('*')):
        relative = path.relative_to(source)
        # Licensed controller artwork is the only assets subtree admitted.
        licensed_art = relative.parts[:3] == ('native-linux', 'assets', 'controller-prompts-xelu')
        # The SDK settings module is needed for relinking. Never exempt a
        # whole settings directory, which could include player preferences.
        runtime_settings = (relative.parts[:-1] == ('vendor', 'xboxrecomp', 'src', 'settings')
                            and relative.name in ('CMakeLists.txt', 'recomp_settings.c', 'recomp_settings.h'))
        excluded = (relative.parts[:3] == ('native-linux', 'src', 'recomp') or
                    (len(relative.parts) >= 3 and relative.parts[0].casefold() == 'characters'
                     and relative.parts[1].isdigit() and path.name != '.gitkeep') or
                    relative.name.casefold() in ('portable-install.json', 'release_manifest.json') or
                    any(part.casefold() in SOURCE_EXCLUDE or part.casefold() in PRIVATE_DIRECTORY_NAMES
                        or part.startswith('build-') for part in relative.parts))
        if excluded and not (licensed_art or runtime_settings):
            continue
        if path.is_symlink():
            raise ValueError('symlink in source allowlist: ' + str(relative))
        if (not path.is_file() or path.suffix.lower() in FORBIDDEN_SUFFIXES
                or path.name.casefold() in BUILD_METADATA_NAMES):
            continue
        with path.open('rb') as stream:
            magic = stream.read(4)
        if magic == b'\x7fELF' or magic[:2] == b'MZ':
            raise ValueError('unexpected binary in corresponding source: ' + str(relative))
        if path.suffix.lower() == '.md' and HOME_FOLDER.search(path.read_text(encoding='utf-8', errors='replace')):
            raise ValueError('personal absolute path in packaged document: ' + relative.as_posix())
        output = destination / relative
        output.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, output)


RELINK_RUNNER = '''#!/usr/bin/env python3
"""Relink the selected Max Spin module with optional rebuilt runtime libraries."""
import argparse,json,subprocess
from pathlib import Path
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('target')
parser.add_argument('--compiler',help='matching native C compiler; default recorded compiler basename')
parser.add_argument('--runtime-build',type=Path,help='CMake build containing replacement runtime archives')
args=parser.parse_args()
root=Path(__file__).resolve().parent
manifest=json.loads((root/'targets.json').read_text())
record=manifest['targets'].get(args.target)
if record is None:parser.error('unknown target; choices: '+', '.join(manifest['targets']))
command=[args.compiler or record['compiler']]+record['arguments']
if args.runtime_build:
 for index,value in enumerate(command):
  artifact=manifest['artifacts'].get(value)
  if artifact and artifact['runtime_archive']:
   matches=[p for p in args.runtime_build.rglob(artifact['name'])if p.is_file()]
   if len(matches)!=1:parser.error('expected exactly one rebuilt '+artifact['name'])
   command[index]=str(matches[0].resolve())
(root/record['output']).parent.mkdir(parents=True,exist_ok=True)
subprocess.run(command,cwd=root,check=True)
'''


class Relink:
    def __init__(self, root, paths, prefixes, strip_tool=None):
        self.root, self.paths, self.prefixes, self.strip_tool = root, paths, prefixes, strip_tool
        self.artifacts = {}

    def artifact(self, value, directory):
        path = self.paths.resolve(value, directory)
        if not path.is_file():
            raise ValueError('missing relink input: ' + str(path))
        name = path.name
        if not name.lower().endswith(ARTIFACT_SUFFIXES):
            raise ValueError('unsupported relink input: ' + name)
        identity = sha(path)
        relative = 'artifacts/' + identity[:20] + '/' + name
        if relative not in self.artifacts:
            output = self.root / relative
            output.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(path, output)
            if self.strip_tool and name.lower().endswith(('.o', '.obj', '.a', '.lib')):
                subprocess.run([self.strip_tool, '--strip-debug', str(output)], check=True)
            ensure_no_private_paths(output, self.prefixes)
            self.artifacts[relative] = dict(name=name, sha256=sha(output),
                runtime_archive=bool(re.fullmatch(r'(?:lib)?(?:xbox_[A-Za-z0-9_]+|platform)\.(?:a|lib)', name)),
                debug_stripped=bool(self.strip_tool))
        return relative

    def command(self, record, platform):
        directory = record.get('directory', '.')
        original = record['arguments']
        if not original or not isinstance(original, list) or any(not isinstance(a, str) for a in original):
            raise ValueError('link commands require argument arrays')
        arguments = expand_responses(original, directory, self.paths)
        compiler = basename(arguments.pop(0))
        if not re.fullmatch(r'[A-Za-z0-9_.+-]+', compiler):
            raise ValueError('invalid compiler name')
        output, result, index = None, [], 0
        while index < len(arguments):
            value = arguments[index]
            if value in ('-o', '/OUT:'):
                index += 1
                if index >= len(arguments):
                    raise ValueError('missing linker output')
                output = basename(arguments[index])
                result += ['-o', '../' + ('' if platform == 'windows' else 'bin/') + output]
            elif value.startswith('/OUT:'):
                output = basename(value[5:]); result.append('/OUT:../' + output)
            elif value in ('-L', '-F'):
                index += 1  # Installed toolchain must supply external search paths.
                if index >= len(arguments):
                    raise ValueError('missing library search path')
            elif value.startswith(('-L', '-F')):
                pass
            elif value.startswith(('-Wl,--dependency-file=', '-Wl,--dependency-file,')):
                pass  # CMake link dependency output is build metadata, not a relink input.
            elif value.startswith(('-ffile-prefix-map=', '-fdebug-prefix-map=')):
                pass  # Compile-time flags add no relinking behavior.
            elif value.startswith('-Wl,--out-implib,'):
                result.append('-Wl,--out-implib,outputs/' + basename(value.split(',', 2)[2]))
            elif value.startswith('-Wl,-rpath,') or value.startswith('-Wl,-rpath='):
                result.append('-Wl,-rpath,$ORIGIN')
            elif value.lower().endswith(ARTIFACT_SUFFIXES) and not value.startswith('-'):
                result.append(self.artifact(value, directory))
            elif re.search(r'\.so(?:\.[0-9]+)*$', value) and not value.startswith('-'):
                result.append('-l:' + basename(value))
            elif absolute(value):
                raise ValueError('unhandled absolute linker argument: ' + value)
            else:
                result.append(value)
            index += 1
        if output is None:
            raise ValueError('link command has no output')
        for value in result:
            ensure_public_text(value, self.prefixes)
        return output, dict(compiler=compiler, arguments=result,
                           output='../' + ('' if platform == 'windows' else 'bin/') + output)


def ensure_public_text(text, prefixes):
    clean = normalized(text).casefold()
    for prefix in prefixes:
        if prefix and normalized(prefix).casefold() in clean:
            raise ValueError('private build/source prefix remains in packaged material')
    if re.search(r'(?:/home/|/var/home/|[A-Za-z]:[/\\]Users[/\\])', text, re.I):
        raise ValueError('personal absolute path remains in packaged material')


def ensure_no_private_paths(path, prefixes):
    data = path.read_bytes()
    for prefix in prefixes:
        for text in {str(prefix), normalized(prefix), str(prefix).replace('/', '\\')}:
            if text and (text.encode() in data or text.encode('utf-16le') in data):
                raise ValueError('private path embedded in ' + path.name + '; rebuild with file/debug prefix maps or use --strip-tool for debug records')


def windows_library_notices(matches, destination):
    """Use the license files from the same MSYS2 prefix as the chosen DLL."""
    known = {
        'sdl3.dll': ('SDL3/LICENSE.txt',),
        'libshaderc_shared.dll': ('shaderc/LICENSE', 'spirv-tools/LICENSE', 'glslang/LICENSE.txt'),
        'vulkan-1.dll': ('vulkan-loader/LICENSE',),
        'libwinpthread-1.dll': ('libwinpthread/COPYING',),
        'libiconv-2.dll': ('libiconv/COPYING.LIB', 'libiconv/README', 'libiconv/libcharset/COPYING.LIB'),
        'libgcc_s_seh-1.dll': ('libgcc/COPYING3', 'libgcc/COPYING.RUNTIME'),
    }
    copied = set()
    # A DLL may already have been copied into the build directory. collect_dlls
    # verifies byte equality before including other matches here. For non-MSYS2
    # installations --extra-license is still available.
    for binary in matches:
        if binary.parent.name.casefold() != 'bin':
            continue
        prefix = binary.parent.parent
        for name in known.get(binary.name.casefold(), ()):
            path = prefix/'share/licenses'/name
            if not path.is_file():
                continue
            if path.is_symlink() or not path.resolve().is_relative_to(prefix.resolve()):
                raise ValueError('unexpected library notice location: ' + name)
            relative = 'licenses/windows-libraries/' + name
            target = destination/relative
            if target.exists():
                if sha(path) != sha(target):
                    raise ValueError('conflicting Windows library notices: ' + name)
            else:
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(path, target)
            copied.add(relative)
    return sorted(copied)


def collect_dlls(executables, search, destination, additional_system=()):
    index = {}
    for directory in search:
        for path in directory.rglob('*'):
            if path.is_file() and path.suffix.lower() == '.dll':
                index.setdefault(path.name.casefold(), []).append(path)
    system = SYSTEM_DLLS | frozenset(name.casefold() for name in additional_system)
    queue, seen, copied = deque(executables), set(), {}
    while queue:
        path = queue.popleft()
        for name in pe_imports(path):
            key = name.casefold()
            if key in system or key.startswith(('api-ms-win-', 'ext-ms-win-')) or key in seen:
                continue
            seen.add(key)
            matches = index.get(key, [])
            if not matches:
                raise ValueError('missing non-system DLL: ' + name)
            if len({sha(item) for item in matches}) != 1:
                raise ValueError('ambiguous DLL versions: ' + name)
            source = matches[0]
            target = destination / source.name
            shutil.copy2(source, target)
            copied[source.name] = dict(sha256=sha(target), imports=pe_imports(target),
                                       notices=windows_library_notices(matches, destination))
            queue.append(target)
    return copied


def load_feature_parity(source):
    """Refuse releases whose declared user features differ by platform."""
    def unique(pairs):
        result = {}
        for key, value in pairs:
            if key in result:
                raise ValueError('duplicate feature declaration')
            result[key] = value
        return result
    try:
        with (Path(source) / 'FEATURES.json').open('rb') as stream:
            data = stream.read(65537)
        if len(data) > 65536:
            raise ValueError('oversized declaration')
        declaration = json.loads(data, object_pairs_hook=unique)
        if (not isinstance(declaration, dict)
                or set(declaration) != {'schema', 'platforms'}
                or declaration['schema'] != 'maxspin-feature-parity-v1'):
            raise ValueError('unsupported declaration')
        platforms = declaration['platforms']
        if not isinstance(platforms, dict) or set(platforms) != {'linux', 'windows'}:
            raise ValueError('both supported platforms required')
        for features in platforms.values():
            if not isinstance(features, dict) or not features or len(features) > 128:
                raise ValueError('nonempty feature set required')
            for name, revision in features.items():
                if (not re.fullmatch(r'[a-z][a-z0-9-]{0,63}', name)
                        or type(revision) is not int or not 1 <= revision <= 2147483647):
                    raise ValueError('invalid feature or revision')
        if platforms['linux'] != platforms['windows']:
            raise ValueError('Linux and Windows features/revisions must match')
        return dict(platforms['linux'])
    except (OSError, ValueError, RecursionError) as error:
        raise ValueError('feature parity: ' + str(error)) from error


def check_graphics_backend(exe):
    # Reject stale graphics code in both the linked image and the release copy.
    data = exe.read_bytes()
    if b"[PC-GPU] %s adapter=" not in data:
        raise ValueError(f"{exe.name}: missing physical GPU check")
    for obsolete in (b"RECOMP_PB_SOFT_RASTER", b"RECOMP_FB_WINDOW", b"RECOMP_PB_D3D11",
                     b"RECOMP_VSH_GPU", b"RECOMP_NO_VSH", b"xbox_FramebufferWindowStart",
                     b"nv2a_rc_eval", b"raster_batch", b"nv2a_ws_configure", b"[WS] 2D placement:"):
        if obsolete in data:
            raise ValueError(f"{exe.name}: obsolete graphics path {obsolete.decode()}")


def check_glibc(root, declared):
    """Reject a frontend, bundled library or game requiring newer glibc."""
    if not isinstance(declared, str) or not re.fullmatch(r'[0-9]+\.[0-9]+', declared):
        raise ValueError('Missing or invalid minimum glibc in RecompLauncher profile')
    limit = tuple(map(int, declared.split('.')))
    for folder in ('bin', 'portable-runtime'):
        for path in sorted((root/folder).rglob('*')):
            if not path.is_file():
                continue
            with path.open('rb') as stream:
                if stream.read(4) != b'\x7fELF':
                    continue
            result = subprocess.run(['readelf', '-WV', str(path)], capture_output=True,
                                    env={**os.environ, 'LC_ALL': 'C'})
            if result.returncode:
                raise ValueError(f'Cannot inspect ELF versions in {path.relative_to(root)}')
            needs = re.findall(rb'\bName: GLIBC_([0-9]+)\.([0-9]+)\b', result.stdout)
            required = max(((int(a), int(b)) for a, b in needs), default=(0, 0))
            if required > limit:
                raise ValueError(f'{path.relative_to(root)} requires glibc {required[0]}.{required[1]}'
                                 f' but RecompLauncher declares {declared}')


def check_launcher(root, platform):
    """Check the public profile against the actual staged program and switches."""
    try:
        profile = json.loads((root/'recomplauncher.json').read_bytes())
        if (profile['format'] != 1 or profile['repo'] != 'djultra64/Max-Spin'
                or profile['$schema'] != 'https://recomplauncher.com/schema/recomplauncher.json'):
            raise ValueError('unexpected profile identity')
        for part, args in [('start', ['--play']), ('prepare', ['--prepare', '--game={input:game}'])]:
            section = profile[part]
            if section['program'] != ['MaxSpin.exe', 'MaxSpin.sh'] or section['args'] != args:
                raise ValueError(f'{part} must match both platform entry points')
        if profile['start'].get('opens') != 'game':
            raise ValueError('start.opens must be "game" for Straight to Game')
        name = 'MaxSpin.exe' if platform == 'windows' else 'MaxSpin.sh'
        if not (root/name).is_file() or (platform == 'linux' and not os.access(root/name, os.X_OK)):
            raise ValueError(f'missing or non-executable {name}')
        # Catch old native launchers before --prepare opens a modal dialog.
        program = (root/name).read_bytes()
        if platform == 'windows':
            if not all(arg.encode('utf-16-le') in program for arg in ('--prepare', '--play', '--game=')):
                raise ValueError('rebuild MaxSpin.exe with the launcher argument bridge')
        elif b'portable-runtime/MaxSpin-Setup" "$@"' not in program:
            raise ValueError('MaxSpin.sh must forward arguments to the portable setup program')
        if (root/'recompdata').exists():
            raise ValueError('never ship managed user data')
        return profile
    except (OSError, TypeError, KeyError, ValueError) as exc:
        raise ValueError('RecompLauncher: ' + str(exc)) from exc


def package(args):
    source, build = args.source_root.resolve(), args.build_root.resolve()
    output = args.output.absolute()
    if output.exists() or output.is_symlink():
        raise ValueError('package output must be new')
    if output == source or source in output.parents:
        raise ValueError('package output must be outside the source tree')
    features = load_feature_parity(source)
    if 'recomplauncher' not in features:
        raise ValueError('RecompLauncher support missing from the feature contract')
    specification = (ninja_specification(args.ninja_build, args.platform, build)
                     if getattr(args, 'ninja_build', None) else json.loads(args.link_commands.read_text()))
    commands = specification.get('commands') if isinstance(specification, dict) else specification
    if not isinstance(commands, list):
        raise ValueError('expected a commands array')
    paths = Paths(args.path_map)
    prefixes = [str(source), str(build), *(prefix for prefix, _ in args.path_map), *args.private_prefix]
    binaries = []
    extension = '.exe' if args.platform == 'windows' else ''
    required = ['topspin_' + name + extension for name in IMAGES]
    images = set(required)
    required.append('MaxSpin.exe' if args.platform == 'windows' else 'topspin_window_host')
    # The independent, source-included CPU setup tool uses only shaderc.
    # The ten title/host link recipes below remain separately replaceable.
    for name in [*required, 'MaxSpin-ShaderPrep' + extension]:
        path = build / name
        if not path.is_file() or path.is_symlink():
            raise ValueError('missing native executable: ' + name)
        magic = path.read_bytes()[:4]
        if (args.platform == 'windows' and magic[:2] != b'MZ') or (args.platform == 'linux' and magic != b'\x7fELF'):
            raise ValueError('native executable format mismatch: ' + name)
        binaries.append(path)
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = Path(tempfile.mkdtemp(prefix='.max-spin-package-', dir=output.parent))
    try:
        copy_source(source, temporary)
        for required_file in ('LICENSE', 'THIRD_PARTY.md', 'AI_DISCLOSURE.md',
                              'vendor/xboxrecomp/NOTICE', 'vendor/xboxrecomp/LICENSE',
                              'vendor/xboxrecomp/LICENSES/LGPL-2.1.txt'):
            if not (temporary / required_file).is_file():
                raise ValueError('missing source/license file: ' + required_file)
        bin_dir = temporary if args.platform == 'windows' else temporary / 'bin'
        bin_dir.mkdir(parents=True, exist_ok=True)
        for path in binaries:
            target = bin_dir / path.name
            shutil.copy2(path, target)
            if args.strip_tool:
                subprocess.run([args.strip_tool, '--strip-debug', str(target)], check=True)
            ensure_no_private_paths(target, prefixes)
            if features.get("vulkan-screen-drawing", 0) >= 6 and path.name in images:
                check_graphics_backend(target)
        dlls = collect_dlls(binaries, [build, *args.dll_dir], bin_dir, args.system_dll) if args.platform == 'windows' else {}
        linux_libraries = collect_linux_libraries(binaries, bin_dir) if args.platform == 'linux' else {}
        copy_portable_runtime(args.portable_runtime, temporary, args.platform)
        profile = check_launcher(temporary, args.platform)
        if args.platform == 'linux':
            check_glibc(temporary, profile.get('system', {}).get('linux', {}).get('glibc'))
        for name in dlls:
            ensure_no_private_paths(bin_dir / name, prefixes)
        relink = temporary / 'relink'
        relink.mkdir()
        (relink / 'outputs').mkdir()
        collector = Relink(relink, paths, prefixes, args.strip_tool)
        targets = {}
        for record in commands:
            name, prepared = collector.command(record, args.platform)
            if name in required:
                if name in targets:
                    raise ValueError('duplicate relink command for ' + name)
                targets[name] = prepared
        if set(targets) != set(required):
            raise ValueError('missing relink commands: ' + ', '.join(sorted(set(required) - set(targets))))
        toolchain = specification.get('toolchain', {}) if isinstance(specification, dict) else {}
        # Clang --version reports an installation directory that is not part
        # of the toolchain identity or portable reproduction instructions.
        if isinstance(toolchain, dict):
            toolchain = {key: re.sub(r'(?m)^InstalledDir:.*(?:\n|$)', '', value).strip()
                         if isinstance(value, str) else value for key, value in toolchain.items()}
        ensure_public_text(json.dumps(toolchain), prefixes)
        (relink / 'targets.json').write_text(json.dumps(dict(version=1, platform=args.platform,
            toolchain=toolchain, targets=targets, artifacts=collector.artifacts), indent=2) + '\n')
        (relink / 'relink.py').write_text(RELINK_RUNNER)
        licenses = temporary / 'licenses/runtime-dependencies'
        for path in args.extra_license:
            if not path.is_file() or path.is_symlink():
                raise ValueError('extra license must be a plain file')
            licenses.mkdir(parents=True, exist_ok=True)
            target = licenses / sha(path)[:20] / path.name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(path, target)
        for bundle in args.dependency_bundle:
            if not bundle.is_dir() or bundle.is_symlink():
                raise ValueError('dependency bundle must be a plain directory')
            destination = temporary / 'third-party-sources' / bundle.name
            if destination.exists():
                raise ValueError('duplicate dependency bundle name')
            destination.mkdir(parents=True)
            for path in sorted(bundle.rglob('*')):
                relative = path.relative_to(bundle)
                if path.is_symlink() or '.git' in relative.parts:
                    raise ValueError('symlink or history in dependency bundle')
                if not path.is_file():
                    continue
                if path.suffix.lower() in ('.xbe', '.iso', '.xpr', '.abc', '.rui', '.ruirr', '.pml', '.exe', '.dll', '.rsp', '.pdb'):
                    raise ValueError('unexpected payload in dependency source bundle')
                with path.open('rb') as stream:
                    magic = stream.read(4)
                if magic == b'\x7fELF' or magic[:2] == b'MZ':
                    raise ValueError('native binary in dependency source bundle')
                ensure_no_private_paths(path, prefixes)
                target = destination / relative
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(path, target)
        (temporary / 'RELINKING.md').write_text(relink_instructions(args.platform))
        files = {p.relative_to(temporary).as_posix(): sha(p) for p in sorted(temporary.rglob('*')) if p.is_file()}
        # Read the staged runtime's version without importing code from the source tree.
        init = temporary / 'portable/__init__.py'
        release = re.search(r"^VERSION = '([^']+)'$", init.read_text(encoding='utf-8'), re.M) if init.is_file() else None
        (temporary / 'RELEASE_MANIFEST.json').write_text(json.dumps(dict(
            version=1, project='Max Spin', author='djultra64', platform=args.platform,
            **({'release': release[1]} if release else {}),
            files=files, runtime_dlls=dlls, runtime_libraries=linux_libraries,
            portable_installer=True, source_included=True, features=features,
            limits=['Requires a player-supplied Top Spin USA Xbox disc image or extracted USA folder.',
                    'Native game workers contain locally generated translations; project MIT does not license original game rights.',
                    'Packaging is not gameplay or platform validation.']), indent=2) + '\n')
        # Reserve output exclusively; a concurrent existing directory is never replaced.
        output.mkdir()
        try:
            shutil.copytree(temporary, output, dirs_exist_ok=True)
        except BaseException:
            shutil.rmtree(output)
            raise
    finally:
        shutil.rmtree(temporary)
    return len(files)


def relink_instructions(platform):
    configure = ('cmake -S windows/native -B rebuilt-runtime -G Ninja -DCMAKE_C_COMPILER=clang '
                 '-DCMAKE_CXX_COMPILER=clang++ -DCMAKE_C_FLAGS_RELEASE="-O2 -DNDEBUG" '
                 '-DTOPSPIN_RUNTIME_ONLY=ON' if platform == 'windows' else
                 'cmake -S native-linux -B rebuilt-runtime -DCMAKE_BUILD_TYPE=RelWithDebInfo '
                 '-DTOPSPIN_RUNTIME_ONLY=ON')
    example = 'topspin_game.exe' if platform == 'windows' else 'topspin_game'
    return '''# Rebuilding and relinking the runtime

This package includes the corresponding project/runtime source, full retained
license notices, native module objects, runtime archives, and portable linker
arguments. The original game and its raw files are not included. The Max Spin
MIT license does not grant rights to the underlying game code in native workers.

Use the matching native compiler, linker, architecture, and dependency versions
recorded in `relink/targets.json`. Install the required SDL3, Vulkan, shaderc,
and compiler development packages. All system search paths come from your local
toolchain; no private build paths or raw build response files are included.

From the package root, edit the LGPL/runtime sources under `vendor/xboxrecomp`
then rebuild their archives:

```text
''' + configure + '''
cmake --build rebuilt-runtime --parallel
python relink/relink.py ''' + example + ''' --runtime-build rebuilt-runtime
```

Repeat the relink command for each target you use. The helper replaces every
recorded runtime archive with its matching rebuilt basename, while retaining the
module objects and original link ordering. `--compiler` selects an equivalent
native compiler when its executable name differs. Run the command without
`--runtime-build` to reproduce the included archive link. Outputs replace the
package's native executable for that target; back up your package first.

The retained objects allow runtime relinking without distributing generated game
C. To regenerate or modify the game translation, supply your original files and
follow `docs/build.md` or `docs/windows.md`. Preserve the complete save folder
when testing runtime changes. Packaging and relinking materials do not establish
gameplay, save, controller, graphics, or timing compatibility.
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-root', type=Path, required=True, help='curated public source only')
    parser.add_argument('--build-root', type=Path, required=True, help='folder with all ten native executables')
    parser.add_argument('--platform', choices=('linux', 'windows'), required=True)
    parser.add_argument('--portable-runtime', type=Path, required=True,
                        help='verified onedir frontend built with tools/build_portable.py on the target platform')
    links = parser.add_mutually_exclusive_group(required=True)
    links.add_argument('--link-commands', type=Path, help='private JSON commands with directory and argument arrays')
    links.add_argument('--ninja-build', type=Path, help='matching CMake/Ninja build directory to read link commands from')
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--path-map', action='append', default=[], type=lambda value: value.split('=', 1), metavar='ORIGINAL=LOCAL')
    parser.add_argument('--dll-dir', action='append', default=[], type=Path)
    parser.add_argument('--system-dll', action='append', default=[], help='explicit extra OS-provided DLL name')
    parser.add_argument('--extra-license', action='append', default=[], type=Path)
    parser.add_argument('--dependency-bundle', action='append', default=[], type=Path,
                        help='reviewed corresponding-source/recipe directory, included with file hashes')
    parser.add_argument('--private-prefix', action='append', default=[])
    parser.add_argument('--strip-tool', help='optional native llvm-strip/strip for copied executable/object debug records')
    args = parser.parse_args()
    if any(len(pair) != 2 or not pair[0] or not pair[1] for pair in args.path_map):
        parser.error('--path-map requires ORIGINAL=LOCAL')
    try:
        count = package(args)
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        parser.exit(2, 'Max Spin packaging failed: ' + str(error) + '\n')
    print('Prepared Max Spin package with', count, 'hashed files. Upload and platform acceptance are separate steps.')


if __name__ == '__main__':
    main()
