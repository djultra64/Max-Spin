#!/usr/bin/env python3
"""Compile the actual USA loading path with CPU-only leaf doubles. djultra64."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
NATIVE = HERE.parent
# Independent expectations for the original call sites and device global.
ROUTES = {
    # loader, JPG front end, writer, Lock, fan, device
    'career':   ('000D18B0', '000E7A90', '000EC2B0', '0014C980', '00152E50', '157638'),
    'training': ('000740A0', '00081E70', '00085BC0', '001B7750', '001B7F00', '1C5548'),
    'shop':     ('0009F6B0', '000E2150', '000E53F0', '00148E40', '0014F310', '153B08'),
    'online':   ('0005CA00', '00040E40', '000499A0', '00264D40', '0026B210', '26FA18'),
    'boot':     ('0002C430', '0002F550', '0001D130', '0005CA80', '00062D80', '674D8'),
}
CALL = re.compile(r'PUSH32\(esp, 0x([0-9A-F]+)u\); RECOMP_ABI_CALL\(0x[0-9A-F]+u, sub_([0-9A-F]+)\)')


def functions(source, *symbols):
    pattern = re.compile(
        rf'^void sub_({"|".join(symbols)})\(void\)\n\{{.*?^\}}', re.MULTILINE | re.DOTALL
    )
    found = {}
    for chunk in sorted(source.glob('recomp_[0-9]*.c')):
        for match in pattern.finditer(chunk.read_text(encoding='utf-8')):
            assert match[1] not in found, match[1]
            found[match[1]] = (chunk.name, match[0])
        if len(found) == len(symbols):
            break
    assert len(found) == len(symbols), (source.name, set(symbols) - found.keys())
    return found


def capture(mode, source, work, cc, baseline):
    loader, front, writer, lock, draw, device = ROUTES[mode]
    found = functions(source, loader, front, writer, lock)
    loader_body, front_body, writer_body, lock_body = (found[symbol][1] for symbol in (loader, front, writer, lock))
    loader_calls, front_calls, writer_calls, lock_calls = (
        CALL.findall(body) for body in (loader_body, front_body, writer_body, lock_body)
    )
    region = re.search(r'ecx = MEM32\(0x([0-9A-F]+)\);\n    eax = MEM32\(ecx \+ 0x20\);', loader_body)[1]
    english = re.search(r'edi = 0x([0-9A-F]+);', loader_body)[1]
    unit = re.search(r'xmm0 = XMM_SCALAR\(MEMF\(0x([0-9A-F]+)\)\)', writer_body)[1]
    assert f'MEM32(0x{device})' in lock_body
    assert len(loader_calls) == 13 and len(front_calls) == 6 and len(writer_calls) == 7
    assert len(lock_calls) == 2 and loader_calls[9][1] == front
    assert front_calls[3][1] == writer and writer_calls[1][1] == lock and writer_calls[5][1] == draw
    assert loader_calls[3][1] == loader_calls[5][1] and loader_calls[10][1] == writer_calls[2][1]
    wrapped_entry = writer if mode == 'boot' else front
    entry_caller = front if mode == 'boot' else loader
    assert found[wrapped_entry][0] != found[entry_caller][0] and found[lock][0] != found[writer][0]
    if mode == 'boot':
        assert found[loader][0] == found[front][0]

    # Keep original translation-unit boundaries, particularly Boot's same-unit call.
    paths = []
    for chunk in sorted({item[0] for item in found.values()}):
        path = work / chunk
        body = '\n'.join(body for filename, body in found.values() if filename == chunk)
        path.write_text('#include "recomp_funcs.h"\n' + body + '\n',
                        encoding='utf-8')
        paths.append(path)

    stub_calls = {
        'LANGUAGE': loader_calls[0], 'COPY': loader_calls[1], 'RANDOM': loader_calls[2],
        'FORMAT': loader_calls[3], 'EXISTS': loader_calls[4], 'INIT': loader_calls[6],
        'LOAD': loader_calls[7], 'CLEAR': loader_calls[8], 'BIND_TEXTURE': loader_calls[10],
        'PRESENT': loader_calls[11], 'RELEASE': loader_calls[12],
        'INIT_VB': front_calls[0], 'ALLOC_VB': front_calls[1], 'PREP_VB': front_calls[2],
        'FINISH_VB': front_calls[4], 'FREE_VB': front_calls[5],
        'BIND_STREAM': writer_calls[3], 'SET_FVF': writer_calls[4], 'DRAW': writer_calls[5],
        'RESTORE': writer_calls[6], 'RESERVE': lock_calls[0], 'FENCE': lock_calls[1],
    }
    assert front_calls[2][1] == writer_calls[0][1]
    assert len(set(symbol for _, symbol in stub_calls.values())) == len(stub_calls)
    getter = 'selector' if mode in ('training', 'online') else 'native'
    defines = {
        **{role: f'sub_{symbol}' for role, (_, symbol) in stub_calls.items()},
        'LOADER': f'sub_{loader}', 'IMAGE': f'"{mode.upper()}"',
        'DEVICE_GLOBAL': f'0x{device}', 'FRAMEWORK_GLOBAL': f'0x{region}', 'UNIT_FLOAT': f'0x{unit}',
        'DRAW_RETURN': f'0x{writer_calls[5][0]}', 'ENGLISH': f'0x{english}',
        'PRESENT_RETURN': f'0x{loader_calls[11][0]}', 'BASELINE': int(baseline),
        'GETTER': f'topspin_{getter}_video_selected_size',
    }
    binary = work / ('fixture.exe' if os.name == 'nt' else 'fixture')
    cmd = [
        cc, '-std=c11', '-O1', '-DRECOMP_GENERATED_CODE', '-D_POSIX_C_SOURCE=200809L',
        f'-I{source}', f'-I{NATIVE / "src"}', *(f'-D{key}={value}' for key, value in defines.items()),
        *map(str, paths), str(HERE / 'loading_guest_route.c'),
    ]
    if not baseline:
        cmd += [
            str(NATIVE / 'src/loading_layout.c'), str(NATIVE / f'src/{mode}_loading_hooks.c'),
            *(f'-Wl,--wrap=sub_{symbol}' for symbol in (wrapped_entry, lock, draw)),
        ]
    subprocess.run([*cmd, '-lm', '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--generated', type=Path, required=True, help='directory containing per-image recomp C')
    parser.add_argument('--cc', default='cc')
    parser.add_argument('--image', choices=tuple(ROUTES))
    parser.add_argument('--baseline', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='maxspin-loading-guest-') as directory:
        for mode in (args.image,) if args.image else ROUTES:
            work = Path(directory) / mode
            work.mkdir()
            capture(mode, (args.generated / mode).resolve(), work, args.cc, args.baseline)


if __name__ == '__main__':
    main()
