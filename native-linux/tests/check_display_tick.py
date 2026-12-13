#!/usr/bin/env python3
"""Compare isolated USA display requests and interrupts with the PC clock. djultra64.

Only the reviewed functions run, with synthetic data and host services.
The translated functions live in a temporary directory on the build machine.
"""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

from check_frame_queue import ROOT, extract


def pulse_source(directory, profile):
    handler = int(profile['handler'], 16)
    roles = {'ISR': handler-0x120, 'DPC': handler+0x890, 'SUBMIT': handler+0x3e0,
             'TICK': handler+0xe0, 'TIME': handler-0x130}
    bodies = {}
    for path in sorted(directory.glob('recomp_0*.c')):
        source = path.read_text(encoding='utf-8')
        for key, address in roles.items():
            name = f'sub_{address:08X}'
            if 'void '+name+'(void)\n{' not in source:
                continue
            found = re.search(r'^void '+name+r'\(void\)\n\{\n.*?^}\n', source, re.M | re.S)
            if not found or key in bodies:
                raise ValueError('Unexpected definition of '+name)
            bodies[key] = found.group()
    if bodies.keys() != roles.keys():
        raise ValueError('Missing display routine')
    # All deferred branches except the vertical clock belong to other devices.
    # Refuse to execute them in this test.
    screen = bodies['DPC']
    calls = re.findall(r'RECOMP_ABI_CALL\(0x([0-9A-F]+)u, sub_\1\)', screen)
    if len(calls) != 4 or calls[2] != f'{roles["TICK"]:08X}':
        raise ValueError('Unrecognized DPC')
    for address in (calls[0], calls[1], calls[3]):
        screen = screen.replace(f'RECOMP_ABI_CALL(0x{address}u, sub_{address})', 'abort()')
    # Isolate the single frame request arm. Reject all callbacks, fixups,
    # memory notifications and debugger branches in this comparison.
    submit = bodies['SUBMIT']
    calls = re.findall(r'RECOMP_ABI_CALL\(0x([0-9A-F]+)u, sub_\1\)', submit)
    if calls[:2] != [f'{roles["TIME"]:08X}', profile['handler']]:
        raise ValueError('Unrecognized frame request')
    for address in calls[2:]:
        submit = submit.replace(f'RECOMP_ABI_CALL(0x{address}u, sub_{address})', 'abort()')
    table = re.search(r'_jt = MEM32\(edx \* 4 \+ (0x[0-9A-F]+)\)', submit)
    if not table or f'if (_jt == 0x{handler+0x408:08X}u)' not in submit:
        raise ValueError('Missing frame request switch')
    return '\n'.join([
        '#include <stdlib.h>',
        extract(directory, profile),
        'void fixture_import(uint32_t);',
        '#undef RECOMP_ICALL_SAFE_AT',
        '#undef RECOMP_ICALL_SAFE_AT_CC',
        '#define RECOMP_ICALL_SAFE_AT(target,sp,site) fixture_import(site)',
        '#define RECOMP_ICALL_SAFE_AT_CC(target,sp,site) abort()',
        bodies['TIME'], bodies['TICK'], bodies['ISR'], screen,
        f'void original_interrupt(void) {{ sub_{roles["ISR"]:08X}(); }}',
        f'void original_deferred(void) {{ sub_{roles["DPC"]:08X}(); }}',
        '#undef RECOMP_ICALL_SAFE_AT',
        '#define RECOMP_ICALL_SAFE_AT(...) abort()',
        '#undef RECOMP_ITAIL_AT',
        '#define RECOMP_ITAIL_AT(...) abort()',
        submit,
        f'void original_submit(void) {{ MEM32({table[1]}) = 0x{handler+0x408:X}u; '
        f'sub_{roles["SUBMIT"]:08X}(); }}',
    ])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--generated', type=Path, default=ROOT/'src/recomp')
    parser.add_argument('--cc', default='clang' if os.name == 'nt' else 'cc')
    parser.add_argument('--image')
    parser.add_argument('--reference-only', action='store_true')
    args = parser.parse_args()
    profiles = json.loads((ROOT/'config/frame-queues.json').read_bytes())
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        for name in ([args.image] if args.image else profiles):
            profile = profiles[name]
            source = work/'original.c'
            directory = args.generated/name
            source.write_text(pulse_source(directory, profile), encoding='utf-8')
            exe = work/(name+'-display'+('.exe' if os.name == 'nt' else ''))
            cmd = [args.cc, '-O2', '-pthread', '-std=gnu11', '-DORIGINAL_DISPLAY',
                   '-DTOPSPIN_DISPLAY_HANDLER=0x'+profile['handler']+'u',
                   '-DTOPSPIN_DISPLAY_ADDRESS=0x'+profile['current']+'u',
                   '-I'+str(ROOT/'src'), '-I'+str(ROOT.parent/'vendor/xboxrecomp/src'),
                   '-I'+str(directory), str(source), str(ROOT/'tests/display_tick.c')]
            if args.reference_only:
                cmd += ['-DREFERENCE_ONLY']
            else:
                cmd += [str(ROOT/'src/pc_frame_queue.c')]
            subprocess.run(cmd+['-o', str(exe)], check=True)
            print(name, end=' ', flush=True)
            subprocess.run([str(exe)], check=True, timeout=30,
                           env=dict(os.environ, TOPSPIN_NATIVE_SCANOUT='1', TOPSPIN_NATIVE_VBLANK='1',
                                    TOPSPIN_NATIVE_FRAME_REQUESTS='1'))


if __name__ == '__main__':
    main()
