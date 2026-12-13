#!/usr/bin/env python3
"""Run overlay_guest.c against the boot image's own translated overlay code.

The three functions are copied from a local generated tree into a temporary
file that is deleted afterwards; no generated code is kept or printed.
  original: a bounded reproduction of the old device wait on the second movie.
  hooked:   direct surface adapter, both with and without picture composition.
Own work: djultra64.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

FUNCTIONS = ('sub_00056F40', 'sub_00064420', 'sub_000645A0')
HERE = Path(__file__).resolve().parent


def extract(generated):
    found = {}
    for source in sorted(generated.glob('recomp_*.c')):
        text = source.read_text(encoding='utf-8', errors='strict')
        for name in FUNCTIONS:
            match = re.search(r'^void %s\(void\)\n\{\n.*?^\}\n' % name, text, re.M | re.S)
            if match:
                if name in found:
                    raise SystemExit(f'{name} is defined twice')
                found[name] = match.group(0)
    missing = [name for name in FUNCTIONS if name not in found]
    if missing:
        raise SystemExit(f'Not found in {generated}: {", ".join(missing)}')
    header = ['#define RECOMP_GENERATED_CODE', '#include "recomp_types.h"']
    header += [f'void {name}(void);' for name in FUNCTIONS]
    return '\n'.join(header + [found[name] for name in FUNCTIONS])


def build(cc, output, sources, includes, extra=()):
    command = [cc, '-std=gnu11', '-O1', '-pthread', '-o', str(output)]
    command += [f'-I{path}' for path in includes] + [str(s) for s in sources] + list(extra)
    subprocess.run(command, check=True)


def run(binary, env_value):
    env = {k: v for k, v in os.environ.items() if k != 'TOPSPIN_PVIDEO'}
    if env_value is not None:
        env['TOPSPIN_PVIDEO'] = env_value
    result = subprocess.run([str(binary)], env=env, capture_output=True, text=True, timeout=60)
    print(result.stdout, end='')
    print(result.stderr, end='')
    print(f'exit={result.returncode}')
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--generated', type=Path, required=True,
                        help='generated boot tree (native-linux/src/recomp/boot)')
    parser.add_argument('--sdk', type=Path, default=HERE.parents[1] / 'vendor/xboxrecomp')
    parser.add_argument('--cc', default=shutil.which('clang') or 'cc')
    parser.add_argument('--renderer', type=Path,
                        help='a CMake build directory with libxbox_d3d8 built; repeats the '
                             'sequence on the real Vulkan canvas, off screen')
    args = parser.parse_args()
    native = HERE.parent
    sdk = args.sdk.resolve()
    includes = [native / 'src', sdk / 'src', sdk / 'src/d3d', sdk / 'src/kernel',
                args.generated.resolve()]
    hooks = [native / 'src/xdk_overlay.c', native / 'src/xdk_overlay_plane.c',
             sdk / 'src/kernel/nv2a_executor_service.c']
    wraps = ['-DOVERLAY_NATIVE', '-Wl,--wrap=sub_00064420', '-Wl,--wrap=sub_000645A0']
    service = sdk / 'src/kernel/nv2a_executor_service.c'
    with tempfile.TemporaryDirectory(prefix='topspin-overlay-') as temporary:
        out = Path(temporary)
        translated = out / 'overlay_translated.c'
        translated.write_text(extract(args.generated.resolve()), encoding='utf-8')
        obj = out / 'overlay_translated.o'
        subprocess.run([args.cc, '-std=gnu11', '-O1', '-w', '-c', f'-I{args.generated.resolve()}',
                        str(translated), '-o', str(obj)], check=True)
        exe = '.exe' if os.name == 'nt' else ''
        harness = [HERE / 'overlay_guest.c', obj]
        build(args.cc, out / f'original{exe}', harness + [service], includes)
        build(args.cc, out / f'hooked{exe}', harness + hooks, includes, wraps)
        print('== before: original translated code (overlay checks FAIL and it hangs) ==', flush=True)
        original = run(out / f'original{exe}', None)
        print('== native adapter, TOPSPIN_PVIDEO=0 ==', flush=True)
        disabled = run(out / f'hooked{exe}', '0')
        print('== native adapter, default settings ==', flush=True)
        enabled = run(out / f'hooked{exe}', None)
        canvas = []
        if args.renderer:
            sys.path.insert(0, str(HERE))
            try:
                from gpu_evidence import hardware
            finally:
                sys.path.pop(0)
            lib = list(args.renderer.resolve().rglob('libxbox_d3d8.a'))
            if len(lib) != 1:
                raise SystemExit(f'Expected one libxbox_d3d8.a under {args.renderer}')
            platform = list(args.renderer.resolve().rglob('libplatform.a'))
            libraries = [lib[0]] + platform[:1] + (
                ['-lSDL3', '-lvulkan-1', '-lshaderc_shared', '-lgdi32', '-luser32'] if os.name == 'nt'
                else ['-lSDL3', '-lvulkan', '-lshaderc_shared', '-lm', '-ldl'])
            flags = ['-DOVERLAY_REAL_RENDERER'] + [str(item) for item in libraries]
            provenance = sdk / 'src/kernel/resource_provenance.c'
            build(args.cc, out / f'canvas_original{exe}', harness + [service, provenance], includes, flags)
            build(args.cc, out / f'canvas_hooked{exe}', harness + hooks + [provenance], includes,
                  wraps + flags)
            print('== real canvas, before ==', flush=True)
            before = run(out / f'canvas_original{exe}', None)
            print('== real canvas, after (TOPSPIN_PVIDEO=1) ==', flush=True)
            after = run(out / f'canvas_hooked{exe}', '1')
            hardware('original canvas', before.stdout + before.stderr)
            hardware('native canvas', after.stdout + after.stderr)
            canvas = [('real canvas shows no movie with the original code',
                       before.returncode == 3 and 'canvas centre #123456' in before.stdout),
                      ('real canvas shows the movies and no residue', after.returncode == 0)]
    reproduced = lambda r: (r.returncode == 3 and 'still spinning after 1000 ms, PVIDEO_BUFFER=1'
                            in r.stderr and 'returned once PVIDEO_BUFFER was cleared' in r.stderr)
    verdicts = [('original hangs on the second movie', reproduced(original)),
                ('disabled composition still consumes video', disabled.returncode == 0),
                ('enabled adapter completes the sequence', enabled.returncode == 0)] + canvas
    for name, passed in verdicts:
        print(f'{"PASS" if passed else "FAIL"}: {name}')
    return 0 if all(passed for _, passed in verdicts) else 1


if __name__ == '__main__':
    raise SystemExit(main())
