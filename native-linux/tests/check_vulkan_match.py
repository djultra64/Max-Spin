"""Compare both Game renderers on a physical GPU without a game or window. djultra64."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile

from gpu_evidence import hardware


TARGETS = {
    'pipeline': ['helpers-match', 'precompiled'],
    'pc_draw': [''],
    'video_plane': [''],
    'pc_commands': ['', '--flow', '--vertex-order', '--dynamic', '--packets', '--packets-observed', '--packets-scalar',
                    '--materials', '--materials-observed', '--materials-scalar', '--bindings',
                    '--bindings-scalar', '--bindings-observed', '--display'],
    'rt_regression': [
        'match_layers', 'basic_surface_and_alias', 'growth_keeps_color_and_depth',
        'active_zeta_abgr_feedback_1x', 'active_zeta_abgr_feedback_2x',
        'feedback_reads_current_target', 'feedback_stage2_combiner', 'signed_scene_distortion',
        'ring_flush_keeps_queued_draws', 'many_texture_changes_keep_drawing',
        'second_picture', 'second_picture_surfaces', 'second_picture_shadow',
        'second_picture_copies', 'second_picture_unwritten', 'second_picture_parts',
        'second_picture_keeps_state', 'second_picture_gives_way', 'second_picture_small_ones',
        'second_picture_in_parts', 'second_picture_too_many',
    ],
    'replay_raster': ['guest720', 'ssaa720', 'guest1080', 'fractional-clip', 'native-canvas'],
}


def check_warm_start(exe, work, adapter):
    """Exercise the same scene with a new, populated and damaged local cache."""
    cache = Path(work) / 'private-cache'
    index = cache / 'match-pipelines.bin'
    for stage in ('new', 'populated', 'corrupt'):
        if stage == 'corrupt':
            raw = bytearray(index.read_bytes())
            raw[-1] ^= 1
            index.write_bytes(raw)
        env = dict(os.environ, MAXSPIN_VK_MATCH='1', MAXSPIN_VK_PREWARM='1',
                   MAXSPIN_TEST_PIPELINE_CACHE=str(cache))
        result = subprocess.run([str(exe), 'match_layers'], env=env, cwd=work, timeout=120,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                text=True, errors='replace')
        log = result.stdout
        label = 'match pipeline cache ' + stage
        gpu, = hardware(label, log)
        if result.returncode or gpu != adapter or 'Validation Error' in log:
            raise RuntimeError(f'{label} exit={result.returncode}\n{log[-1800:]}')
        loaded = re.search(r'\[PC-WARM\] pipelines=(\d+)/(\d+)', log)
        if stage == 'populated':
            if not loaded or int(loaded[1]) < 3 or loaded[1] != loaded[2]:
                raise RuntimeError(f'{label} incomplete\n{log[-1800:]}')
        elif loaded or (stage == 'corrupt' and 'discarded invalid' not in log):
            raise RuntimeError(f'{label} consumed invalid cache')
        if not index.is_file() or '[PC-WARM] saved=' not in log:
            raise RuntimeError(f'{label} missing cache')
        print('PASS', label, gpu, flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', type=Path, help='directory containing topspin_vulkan_*')
    args = parser.parse_args()
    suffix = '.exe' if os.name == 'nt' else ''
    adapter = None
    passed = 0
    with tempfile.TemporaryDirectory(prefix='maxspin-match-') as work:
        for target, cases in TARGETS.items():
            exe = args.build.resolve() / ('topspin_vulkan_' + target + suffix)
            for case in cases:
                reference = None
                for active in ('0', '1'):
                    env = dict(os.environ, MAXSPIN_VK_MATCH=active, RECOMP_SHADER_CACHE='0')
                    name = f'{target} {case} match={active}'
                    result = subprocess.run([str(exe), *([case] if case else [])], env=env, cwd=work,
                                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                            timeout=120, text=True, errors='replace')
                    log = result.stdout
                    enabled = '[MATCH-VK] Game renderer enabled' in log
                    if result.returncode or enabled != (active == '1'):
                        raise RuntimeError(f'{name} exit={result.returncode}\n{log[-3000:]}')
                    if target == 'pc_commands' and ('[MATCH-FIFO]' in log) != (active == '1'):
                        raise RuntimeError(f'Wrong command reader for {name}')
                    if target == 'pc_commands' and case == '--packets' and active == '1':
                        scene = re.search(r'PASS scene producers,.*', log)
                        if not scene:
                            raise RuntimeError(f'Missing native scene evidence for {name}')
                        if 'PASS full rig, attachment, remap, atomic palette and 6000 indices' not in log:
                            raise RuntimeError(f'Missing rig evidence for {name}')
                        if env.get('MAXSPIN_TEST_GAME_IMAGE') and log.count('PASS GPU weighted triangle') != 3:
                            raise RuntimeError(f'Missing skin readback for {name}')
                        if ('PASS PC material snapshots' not in log or log.count('PASS PC inline span') != 16
                                or log.count('PASS PC contiguous range') != 3):
                            raise RuntimeError(f'Missing native geometry or surface evidence for {name}')
                        if env.get('MAXSPIN_TEST_GAME_IMAGE') and '[PC-VERTICES] draws=3 bytes=540 fallback=0 full=0' not in log:
                            raise RuntimeError(f'Missing immutable stream evidence for {name}')
                        if 'stale=0 inline_full=0 pending=0 behind=0' not in log:
                            raise RuntimeError(f'Unconsumed native scene submissions for {name}')
                        if 'PASS detached command triangle' not in log:
                            raise RuntimeError(f'Missing detached command draw for {name}')
                        if ('PASS split native signals' not in log or
                                '[PC-SIGNALS] created=3 completed=3 changed=3 fallback=0 invalid=0' not in log):
                            raise RuntimeError(f'Missing native signal evidence for {name}')
                        print(scene[0])
                        print('PASS full rig and remap, weighted GPU triangles', log.count('PASS GPU weighted triangle'))
                    gpu, = hardware(name, log)
                    if adapter and gpu != adapter:
                        raise RuntimeError(f'Adapter changed from {adapter} to {gpu}')
                    adapter = gpu
                    if case == 'helpers-match':
                        evidence = re.search(r'variants=\d+ pipelines=\d+ painted=\d+ pixels=(\w+)', log)
                        if not evidence or (reference and evidence[1] != reference):
                            raise RuntimeError(f'Different material readback for {name}\n{log[-1000:]}')
                        reference = evidence[1]
                        print(evidence[0])
                    print('PASS', name, gpu, flush=True)
                passed += 1
        check_warm_start(args.build.resolve() / ('topspin_vulkan_rt_regression' + suffix), work, adapter)
    print(f'{passed} paired scenarios passed')


if __name__ == '__main__':
    main()
