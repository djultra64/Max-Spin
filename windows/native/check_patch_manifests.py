"""Check the Windows patch series against the shared source. Own work: djultra64."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import tempfile

from prepare_sdk import HERE, PATCHES, apply_patch


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def expected():
    """Replay the inputs in build order. Later patches may touch the same file."""
    paths = [HERE / name for name in ('vulkan-backend/manifest.json', 'runtime/manifest.json',
                                      'native-host-manifest.json')]
    manifests = [json.loads(path.read_bytes()) for path in paths]
    vulkan, runtime, host = manifests
    entries = {paths[0].parent/'windows-vulkan.patch': vulkan, HERE/'native-host.patch': host}
    for entry in runtime['patches']:
        entries[paths[1].parent/entry['path']] = entry
    if set(entries) != set(PATCHES):
        raise ValueError('Update the manifest inventory for the new SDK patch series')
    with tempfile.TemporaryDirectory(prefix='maxspin-patches-') as tmp:
        work = Path(tmp)
        for patch in PATCHES:
            entry = entries[patch]
            entry['sha256' if 'path' in entry else 'patch_sha256'] = digest(patch)
            files = entry['files']
            if isinstance(files, list):
                files = {item['path']: item for item in files}
            targets = re.findall(r'^--- a/(.+)$', patch.read_text(encoding='utf-8'), re.M)
            if set(targets) != set(files):
                raise ValueError(f'Incorrect file inventory for {patch.name}')
            for name, record in files.items():
                if Path(name).is_absolute() or '..' in Path(name).parts:
                    raise ValueError(f'Invalid SDK path {name}')
                path = work/name
                if not path.exists():
                    path.parent.mkdir(parents=True, exist_ok=True)
                    path.write_bytes((HERE.parents[1] / 'vendor/xboxrecomp' / name).read_bytes())
                record['baseline_sha256'] = digest(path)
            apply_patch(work, patch)
            for name, record in files.items():
                record['result_sha256'] = digest(work/name)
    for item in runtime['runtime_sources']:
        item['sha256'] = digest(paths[1].parent / item['path'])
    return zip(paths, manifests)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--refresh', action='store_true', help='rewrite the three local manifests')
    args = parser.parse_args()
    stale = []
    for path, manifest in expected():
        if json.loads(path.read_bytes()) == manifest:
            continue
        if args.refresh:
            path.write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + '\n',
                            encoding='utf-8', newline='\n')
            print(f'Updated {path.relative_to(HERE)}')
        else:
            stale.append(str(path.relative_to(HERE)))
    if stale:
        raise SystemExit('Stale SDK patch manifests: ' + ', '.join(stale))
    print(f'Checked {len(PATCHES)} Windows patches in build order.')


if __name__ == '__main__':
    main()
