#!/usr/bin/env python3
"""Prepare an isolated native Windows SDK without modifying the Linux SDK.
Own work: djultra64. Applies exact context only; no downloads or original assets.
"""
import argparse
import hashlib
import json
import re
import shutil
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
PATCHES = [HERE / 'vulkan-backend/windows-vulkan.patch',
           HERE / 'runtime/windows-runtime.patch',
           HERE / 'runtime/windows-save-runtime.patch',
           HERE / 'native-host.patch']


def apply_patch(root, patch):
    lines = patch.read_text(encoding="utf-8").splitlines(keepends=True)
    index = 0
    while index < len(lines):
        if not lines[index].startswith('--- a/'):
            index += 1
            continue
        name = lines[index][6:].strip()
        index += 1
        if index >= len(lines) or lines[index] != '+++ b/' + name + '\n':
            raise ValueError(f'Unsupported patch path in {patch.name}')
        path = root / name
        if Path(name).is_absolute() or '..' in Path(name).parts:
            raise ValueError('Unsafe patch path')
        original = path.read_text(encoding="utf-8").splitlines(keepends=True)
        output, cursor = [], 0
        index += 1
        while index < len(lines) and not lines[index].startswith('--- a/'):
            if not lines[index].startswith('@@ '):
                index += 1
                continue
            match = re.match(r'@@ -(\d+)(?:,\d+)? \+\d+(?:,\d+)? @@', lines[index])
            if not match:
                raise ValueError('Invalid hunk')
            begin = int(match[1]) - 1
            if begin < cursor:
                raise ValueError('Overlapping hunks')
            output.extend(original[cursor:begin])
            cursor = begin
            index += 1
            while index < len(lines) and lines[index][:1] in (' ', '+', '-') and not lines[index].startswith('--- a/'):
                kind, text = lines[index][0], lines[index][1:]
                if kind in (' ', '-'):
                    if cursor >= len(original) or original[cursor] != text:
                        raise ValueError(f'SDK differs at {name}:{cursor + 1}')
                    cursor += 1
                if kind in (' ', '+'):
                    output.append(text)
                index += 1
        output.extend(original[cursor:])
        path.write_text(''.join(output), encoding='utf-8', newline='\n')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--destination', type=Path, required=True)
    parser.add_argument('--managed', action='store_true',
                        help='Print the selected SDK path. Keep previous build inputs alongside it.')
    args = parser.parse_args()
    source, destination = args.source.resolve(), args.destination.resolve()
    if destination == source or source in destination.parents:
        parser.error('Destination must be outside the original SDK')
    files = sorted(p for p in source.rglob('*') if p.is_file()
                   and '__pycache__' not in p.parts and p.suffix != '.pyc')
    digest = hashlib.sha256(Path(__file__).read_bytes())
    for path in files:
        digest.update(path.relative_to(source).as_posix().encode() + b'\0')
        digest.update(hashlib.sha256(path.read_bytes()).digest())
    for patch in PATCHES:
        digest.update(hashlib.sha256(patch.read_bytes()).digest())
    identity = digest.hexdigest()
    def matches(directory):
        stamp = directory / '.max-spin-native-sdk.json'
        try:
            record = json.loads(stamp.read_bytes())
        except (OSError, ValueError):
            return False
        return isinstance(record, dict) and record.get('source_and_patches_sha256') == identity
    if args.managed and destination.exists() and not matches(destination):
        destination = destination.with_name(destination.name + '-' + identity[:16])
    if matches(destination):
        print(destination.as_posix() if args.managed else 'Native SDK already prepared')
        return
    if destination.exists():
        parser.error('Destination exists with a different SDK; choose a fresh build directory')
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.max-spin-sdk-', dir=destination.parent) as temporary:
        stage = Path(temporary) / 'sdk'
        shutil.copytree(source, stage, ignore=shutil.ignore_patterns('__pycache__', '*.pyc'))
        for patch in PATCHES:
            apply_patch(stage, patch)
        (stage / '.max-spin-native-sdk.json').write_text(json.dumps(
            {'author': 'djultra64', 'source_and_patches_sha256': identity}, indent=2) + '\n')
        stage.rename(destination)
    print(destination.as_posix() if args.managed else 'Native Windows SDK prepared')


if __name__ == '__main__':
    main()
