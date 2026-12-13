"""Test the shared Menu Career observer with synthetic guest state. djultra64."""
import csv
import os
from pathlib import Path
import shutil
import subprocess
import sys

import pytest


ROOT = Path(__file__).resolve().parents[1]
ABC_SHA256 = 'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad'


@pytest.fixture(scope='module')
def trace_runner(tmp_path_factory):
    windows = sys.platform == 'win32'
    compiler = shutil.which(os.environ.get('CC', 'clang' if windows else 'cc'))
    if compiler is None:
        pytest.skip('Native C compiler required for the Menu Career trace fixture')
    work = tmp_path_factory.mktemp('menu-career-trace')
    source = ROOT / 'native-linux/src'
    executable = work / ('menu-career-trace.exe' if windows else 'menu-career-trace')
    subprocess.run([
        compiler, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-I', str(source),
        '-DTOPSPIN_MENU_HOST=1', '-DTOPSPIN_MENU_XBE_SHA256="' + ABC_SHA256 + '"',
        str(ROOT / 'tests/menu_career_trace_cpu.c'), str(source / 'menu_career_save_hooks.c'),
        str(source / 'career_trace.c'), '-o', str(executable),
    ], check=True, timeout=45)
    return executable


def run_trace(executable, tmp_path, *, trace, args=()):
    path = tmp_path / 'career.csv'
    environment = dict(os.environ)
    environment.pop('TOPSPIN_CAREER_TRACE', None)
    if trace:
        environment['TOPSPIN_CAREER_TRACE'] = str(path)
    subprocess.run([str(executable), *args], cwd=tmp_path, env=environment, check=True, timeout=10)
    if path.exists():
        with path.open(newline='') as stream:
            return list(csv.DictReader(stream))
    return []


def test_trace_disabled(trace_runner, tmp_path):
    assert run_trace(trace_runner, tmp_path, trace=False) == []


def test_unreviewed_menu_uses_legacy_trace_only(trace_runner, tmp_path):
    rows = run_trace(trace_runner, tmp_path, trace=True, args=('unexpected-image',))
    assert [(row['stage'], row['phase'], row['al'], row['ui_valid']) for row in rows] == [
        ('validate', '0', '01', '0'), ('validate', '1', '00', '0'),
        ('validate', '0', '01', '0'), ('validate', '1', '01', '0'),
    ]


def test_menu_trace_records_warning_and_dismissal(trace_runner, tmp_path):
    rows = run_trace(trace_runner, tmp_path, trace=True)
    entries = [row for row in rows if row['phase'] == '0']
    exits = {row['event']: row for row in rows if row['phase'] == '1'}
    assert len(entries) == len(exits) == 17
    assert [row['stage'] for row in entries] == [
        'list_show', 'list_hide', 'career_select', 'space_check', 'validate', 'corrupt_show',
        'yes_no_result', 'career_select', 'space_check', 'validate', 'no_career_show',
        'info_back', 'info_ok', 'info_back', 'career_select', 'space_check', 'info_ok',
    ]

    def outcomes(stage):
        return [(row, exits[row['event']]) for row in entries if row['stage'] == stage]

    assert [after['al'] for _, after in outcomes('validate')] == ['00', '01']
    assert [after['al'] for _, after in outcomes('space_check')] == ['01', '01', '00']
    corrupt, closed = outcomes('corrupt_show')[0], outcomes('yes_no_result')[0]
    assert corrupt[0]['caller'] == '0005a98d'
    assert closed[0]['caller'] == '000abe17' and closed[0]['arg0'] == '00000000'
    assert [(before['menu_modal'], after['menu_modal']) for before, after in (corrupt, closed)] == [
        ('00', '01'), ('01', '00'),
    ]
    assert outcomes('no_career_show')[0][0]['caller'] == '0005a5f6'
    for stage, expected in {
        'no_career_show': [('00050000', '00060000')],
        'info_back': [('00060000', '00060000'), ('00060000', '00050000')],
        'info_ok': [('00060000', '00050000'), ('00000000', '00000000')],
    }.items():
        assert [(before['active_scene'], after['active_scene']) for before, after in outcomes(stage)] == expected
    assert [(before['info_mode'], before['ui_valid']) for before, _ in outcomes('info_back')] == [
        ('00', '7'), ('01', '7'),
    ]
    valid_ok, invalid_ok = outcomes('info_ok')
    assert valid_ok[1]['ecx'] == 'ffffffff'
    assert (valid_ok[0]['info_mode'], valid_ok[1]['ui_valid']) == ('00', '7')
    assert (invalid_ok[0]['ui_valid'], invalid_ok[1]['ui_valid']) == ('0', '0')
