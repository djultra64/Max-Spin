"""Prepare local SPIR-V from the player's verified Game image. djultra64."""
from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

# A normal vertex program has a header, a bounded array of 16-byte
# instructions and a single FINAL bit. No fixed file offsets or payloads.
_HEADER = re.compile(rb'\x78\x20([\x01-\x88])\x00')
# Source operands read by each NV2A MAC opcode: bit 0 is A, 1 is B, 2 is C.
_MAC_SOURCES = (0, 1, 3, 5, 7, 3, 3, 3, 3, 3, 3, 3, 3, 1)
_BATCH = 24


def _valid_instruction(word0, word1, word2, word3):
    """Whether four words are a well-formed NV2A vertex instruction."""
    mac, ilu = word1 >> 21 & 15, word1 >> 25 & 7
    if word0 or mac >= len(_MAC_SOURCES):
        return False
    sources = _MAC_SOURCES[mac] | (4 if ilu else 0)
    for bit, mux in enumerate((word2 >> 26 & 3, word2 >> 11 & 3, word3 >> 28 & 3)):
        # 1 temporary, 2 input attribute, 3 constant; 0 is no source.
        if sources >> bit & 1 and (not mux or mux == 3 and (word1 >> 13 & 255) >= 192):
            return False
    if word3 >> 12 & 15:  # Writes an output register or a constant.
        return (word3 >> 3 & 255) <= (12 if word3 >> 11 & 1 else 191)
    return True


def _usable(program):
    """Well formed, FINAL exactly at the end and writing the output position."""
    code = list(struct.iter_unpack('<4I', program))
    return (all(_valid_instruction(*ins) for ins in code)
            and [ins[3] & 1 for ins in code] == [0] * (len(code) - 1) + [1]
            and any(ins[3] >> 12 & 15 and ins[3] >> 11 & 1 and not ins[3] >> 3 & 255 for ins in code))


def _sections(image):
    """XBE section contents by name. Other or damaged files yield nothing."""
    if image[:4] != b'XBEH':
        return {}
    try:
        base, = struct.unpack_from('<I', image, 0x104)
        count, table = struct.unpack_from('<II', image, 0x11C)
        if table < base or table - base + count * 0x38 > len(image):
            return {}
        found = {}
        for i in range(count):
            raw, size, name = struct.unpack_from('<3I', image, table - base + 0x38 * i + 12)
            if name < base or raw + size > len(image):
                return {}
            end = image.index(b'\0', name - base, name - base + 256)
            section = image[name - base:end].decode('ascii', 'replace')
            if section in ('D3D', '.text'):
                if section in found:
                    return {}
                found[section] = image[raw:raw + size]
        return found
    except (struct.error, ValueError):
        return {}


def _library_programs(data):
    """Header-less arrays: the D3D library uploads its passthrough programs as raw words."""
    def record(offset):
        return struct.unpack_from('<4I', data, offset)

    found = []
    for last in range(0, len(data) - 15, 4):
        if not data[last + 12] & 1 or not _valid_instruction(*record(last)):
            continue
        first = last
        while (first >= 16 and last - first < 16 * 135 and not data[first - 4] & 1
               and _valid_instruction(*record(first - 16))):
            first -= 16
        # Zero padding before an array decodes as no-operations.
        while first < last and not record(first)[1] >> 21 & 127:
            first += 16
        program = data[first:last + 16]
        if len(program) >= 32 and _usable(program):
            found.append(program)
    return found


def _stack_program(code, ip, site, count):
    """Follow straight-line x86 from ip, tracking constants in registers and stack
    slots. Return the program headed by the immediate at site, as the next call
    receives it. Anything not modelled here abandons the attempt."""
    registers = [None] * 8  # eax ecx edx ebx esp ebp esi edi
    stack, sp, header = {}, 0, None
    # The USA builder is straight-line data setup ending in a single call.
    # Keep the look-ahead bounded even on truncated or malformed fixtures.
    stop = min(site + 4096, len(code))
    while ip < stop and (header is not None or ip <= site):
        op = code[ip]
        ip += 1
        if 0x50 <= op <= 0x57:  # push r32
            sp -= 4
            stack[sp] = registers[op - 0x50]
        elif op == 0x68:  # push imm32
            sp -= 4
            stack[sp], = struct.unpack_from('<I', code, ip)
            ip += 4
        elif 0xB8 <= op <= 0xBF:  # mov r32, imm32
            registers[op - 0xB8], = struct.unpack_from('<I', code, ip)
            ip += 4
        elif op == 0xE8 and ip + 4 <= stop:  # call rel32
            if header is not None:
                words = [stack.get(header + 4 + 4 * i) for i in range(4 * count)]
                if None in words:
                    return None
                program = struct.pack('<%dI' % len(words), *words)
                return program if _usable(program) else None
            stack.clear()
            registers[:3] = None, None, None  # A call does not preserve eax, ecx or edx.
            ip += 4
        elif op == 0x0F and code[ip] == 0x85 and header is None:  # conditional builder guard
            ip += 5
        elif op in (0x33, 0x81, 0x83, 0x89, 0x8B, 0x8D, 0xC7):
            modrm = code[ip]
            ip += 1
            mod, reg, rm = modrm >> 6, modrm >> 3 & 7, modrm & 7
            slot = None  # Set when the memory operand is [esp+offset].
            if mod != 3:
                sib = None
                if rm == 4:
                    sib = code[ip]
                    ip += 1
                    if sib & 7 == 4 and sib != 0x24:
                        return None  # Indexed stack access.
                offset = 0
                if mod == 1:
                    offset, = struct.unpack_from('<b', code, ip)
                    ip += 1
                elif mod == 2 or rm == 5 or (sib is not None and sib & 7 == 5):
                    offset, = struct.unpack_from('<i', code, ip)
                    ip += 4
                if sib == 0x24:
                    slot = sp + offset
            if op == 0x89:  # mov r/m32, r32
                if mod == 3:
                    registers[rm] = registers[reg]
                elif slot is not None:
                    stack[slot] = registers[reg]
            elif op == 0xC7 and reg == 0:  # mov r/m32, imm32
                value, = struct.unpack_from('<I', code, ip)
                if ip == site:
                    header = slot
                if mod == 3:
                    registers[rm] = value
                elif slot is not None:
                    stack[slot] = value
                ip += 4
            elif op == 0x8B and mod == 3:  # mov r32, r32
                registers[reg] = registers[rm]
            elif op == 0x8D and mod != 3:  # lea: an address, not a constant
                registers[reg] = None
            elif op == 0x33 and mod == 3 and reg == rm:  # xor r32, r32
                registers[reg] = 0
            elif op in (0x81, 0x83) and (reg == 7 or (reg == 5 and mod == 3 and rm == 4)):
                if reg == 5:  # sub esp, imm (reg 7 is cmp, which writes nothing)
                    sp -= struct.unpack_from('<b' if op == 0x83 else '<i', code, ip)[0]
                ip += 1 if op == 0x83 else 4
            else:
                return None
        else:
            return None
    return None


def _built_programs(code):
    """Programs a game function assembles on its stack from immediate values."""
    found = []
    for match in _HEADER.finditer(code):
        site = match.start()
        # Functions start 16-byte aligned: take the nearest start that works.
        for start in range(site & ~15, max(site - 4096, -1), -16):
            try:
                program = _stack_program(code, start, site, match[1][0])
            except (IndexError, struct.error):
                continue
            if program:
                found.append(program)
                break
    return found


def programs(image: bytes) -> list[bytes]:
    """Unique vertex programs of the verified Game image, headered arrays first."""
    found = {}
    for header in _HEADER.finditer(image):
        start = header.end()
        end = start + 16 * header[1][0]
        if start % 4 or end > len(image):
            continue
        for offset in range(start, end, 16):
            if image[offset:offset+4] != b'\0'*4 or (image[offset+12] & 1) != (offset+16 == end):
                break
        else:
            found[image[start:end]] = None
    sections = _sections(image)
    found.update(dict.fromkeys(_library_programs(sections.get('D3D', b''))))
    found.update(dict.fromkeys(_built_programs(sections.get('.text', b''))))
    return list(found)


def helper_name(platform):
    return 'MaxSpin-ShaderPrep.exe' if platform == 'windows' else 'bin/MaxSpin-ShaderPrep'


def _match_enabled(env):
    return env.get('MAXSPIN_VK_MATCH', 'auto') in ('auto', '1')


def _payload(entries):
    return struct.pack('<8sI', b'MSVSH001', len(entries)) + b''.join(
        struct.pack('<I', len(entry)//16) + entry for entry in entries)


def _prepare_court(helper, shaders, entries, env):
    # One full catalogue gives the helper stable ordinals for the programmes
    # in this edition. No game code or compiled cache ships in the package.
    result = subprocess.run([str(helper), '--prepare-court'], input=_payload(entries),
                            cwd=shaders, env=env, capture_output=True, timeout=60,
                            creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
    counts = re.fullmatch(rb'materials=(\d+) compiled=(\d+) pipelines=(\d+)', result.stdout.strip())
    if result.returncode or not counts:
        return False
    materials, compiled, pipelines = map(int, counts.groups())
    return 0 <= compiled <= materials and materials > 0 and 0 < pipelines <= 256


def _compile(helper, shaders, entries, env):
    payload = _payload(entries)
    mode = '--prepare-match' if _match_enabled(env) else '--prepare-vertices'
    result = subprocess.run([str(helper), mode], input=payload,
                            cwd=shaders, env=env, capture_output=True, timeout=60,
                            creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
    match = re.fullmatch(rb'compiled=(\d+) reused=(\d+) skipped=(\d+)', result.stdout.strip())
    if result.returncode or not match:
        return None
    counts = tuple(int(number) for number in match.groups())
    return counts if sum(counts) == len(entries) else None


def _write_match_index(shaders, entries):
    """Installation-local identity table. Never include it in a distribution."""
    target = shaders / 'match-programs.bin'
    # Keep exact source bytes only as a lookup key. The executable modules
    # are separately validated SPIR-V entries, shared across load positions.
    payload = struct.pack('<8sI', b'MSPROG01', len(entries)) + b''.join(
        struct.pack('<I', len(entry) // 16) + entry for entry in entries)
    with tempfile.NamedTemporaryFile(dir=shaders, delete=False) as staged:
        name = Path(staged.name)
        try:
            staged.write(payload)
            staged.close()
            os.replace(name, target)
        finally:
            staged.close()
            name.unlink(missing_ok=True)


def prepare_install(root, platform, files, assets, shaders, progress=None, cancelled=None):
    """Install-time preparation. Keep the lower-level prepare() CPU-only."""
    from portable.install import _cancel, _plain_parents
    totals = prepare(root, platform, files, assets, shaders, progress, cancelled)
    if (not totals or totals[2] or not _match_enabled(os.environ) or
            os.environ.get('MAXSPIN_VK_PREWARM') == '0'):
        return totals
    _cancel(cancelled)
    relative = 'topspin_game.exe' if platform == 'windows' else 'bin/topspin_game'
    exe = root/relative
    book = shaders/'match-pipelines.bin'
    if relative not in files or not book.is_file():
        return totals
    try:
        _plain_parents(exe)
        _plain_parents(book)
        _plain_parents(shaders/'pipelines.bin')
        if not exe.is_file() or hashlib.sha256(exe.read_bytes()).hexdigest() != files[relative]:
            return totals
        env = dict(os.environ, RECOMP_SHADER_CACHE=str(shaders),
                   MESA_SHADER_CACHE_DIR=str(shaders), __GL_SHADER_DISK_CACHE_PATH=str(shaders))
        env.setdefault('MAXSPIN_VK_MATCH', 'auto')
        if platform == 'linux':
            env['LD_LIBRARY_PATH'] = str(exe.parent)
        result = subprocess.run([str(exe), '--prewarm-court'], env=env, cwd=shaders,
                                stdin=subprocess.DEVNULL, capture_output=True, timeout=45,
                                creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
        for line in result.stderr.decode('utf-8', 'replace').splitlines():
            if '[PC-GPU]' in line or '[PC-WARM]' in line:
                print(line, file=sys.stderr)
        if result.returncode:
            print('Vulkan pipeline warm-up unavailable. Using runtime setup.', file=sys.stderr)
    except (OSError, subprocess.SubprocessError, ValueError) as exc:
        print(f'Vulkan warm-up unavailable ({exc}). Using runtime setup.', file=sys.stderr)
    _cancel(cancelled)
    return totals


def prepare(root, platform, files, assets, shaders, progress=None, cancelled=None):
    """Optional cache. Never run unlisted helpers or derive shaders from a changed copy."""
    from portable.install import _cancel, _plain_parents
    _cancel(cancelled)
    relative = helper_name(platform)
    if relative not in files:
        return None  # A package built without the setup tool uses dynamic compilation.
    helper = root/relative
    config = root/'native-linux/config/original-images.json'
    try:
        _plain_parents(helper)
        _plain_parents(config)
        _plain_parents(shaders/'spirv')
        if not helper.is_file() or hashlib.sha256(helper.read_bytes()).hexdigest() != files[relative]:
            return None
        name = 'TopSpin(Game).xbe'
        paths = [p for p in assets.iterdir() if p.name.casefold() == name.casefold()]
        if len(paths) != 1:
            return None
        game, = paths
        _plain_parents(game)
        if not game.is_file() or game.stat().st_size > 64*1024*1024:
            return None
        image = game.read_bytes()
        if hashlib.sha256(image).hexdigest() != json.loads(config.read_bytes()).get(name):
            return None
        entries = programs(image)
        if not entries or len(entries) > 1024:
            return None
        env = os.environ.copy()
        if platform == 'linux':
            # Use the shipped shaderc, outside the frozen Qt library directory.
            env['LD_LIBRARY_PATH'] = str(helper.parent)
        totals = [0, 0, 0]
        # Short batches keep progress and cancellation responsive. Prior
        # cache entries are useful even when an older install was interrupted.
        for first in range(0, len(entries), _BATCH):
            _cancel(cancelled)
            if progress:
                progress(first, len(entries))
            result = _compile(helper, shaders, entries[first:first+_BATCH], env)
            if result is None:
                print('Vertex cache unavailable. Compiling on demand.', file=sys.stderr)
                return None
            for i, number in enumerate(result):
                totals[i] += number
        _cancel(cancelled)
        if _match_enabled(env) and not totals[2]:
            _write_match_index(shaders, entries)
            if len(entries) == 517 and env.get('MAXSPIN_VK_PREWARM') != '0':
                _cancel(cancelled)
                _plain_parents(shaders/'match-pipelines.bin')
                if not _prepare_court(helper, shaders, entries, env):
                    print('Court cache unavailable. Preparing materials on demand.', file=sys.stderr)
        if progress:
            progress(len(entries), len(entries))
        return tuple(totals)
    except InterruptedError:
        raise
    except (OSError, subprocess.SubprocessError, ValueError) as exc:
        print(f'Vertex cache unavailable ({exc}). Compiling on demand.', file=sys.stderr)
        return None
