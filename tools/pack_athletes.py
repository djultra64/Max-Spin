#!/usr/bin/env python3
"""Create reproducible, private review ZIPs for Open Mods Folder. djultra64."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import re
import sys
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'native-linux/tools'))
from character_packages import _compose, _load, _read_package, MAX_MANIFEST, slot_info


def archive(path, files):
    with ZipFile(path, 'x') as output:
        for name, data in sorted(files.items()):
            entry = ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
            entry.create_system = 3
            entry.external_attr = 0o100644 << 16
            output.writestr(entry, data, compress_type=ZIP_DEFLATED, compresslevel=9)
    with ZipFile(path) as check:
        if sorted(files) != check.namelist() or any(check.read(k) != v for k,v in files.items()):
            raise ValueError('ZIP round-trip mismatch')
    return sha256(path.read_bytes()).hexdigest()


def package_files(folder, manifest, payloads):
    if manifest.get('schema') == 'maxspin-athlete-delta-v2':
        raise ValueError('Use pack_deltas.py for additive athletes')
    # Read only the inputs from the verified snapshot. In particular never
    # copy the whole directory, working models, symlinks or hidden files.
    name = manifest['name']
    slug = re.sub('[^a-z0-9]+', '-', name.lower()).strip('-')[:60] or 'athlete'
    files = {}
    seen = {'manifest.json', 'compatibility-report.json'}
    for relative, data in payloads.items():
        if relative.casefold() in seen or Path(relative).suffix.lower() not in {'.wad','.dds','.ini'}:
            raise ValueError('Unexpected or duplicate athlete payload')
        seen.add(relative.casefold())
        files[relative] = data
    evidence = 'compatibility-report.json'
    if (folder/evidence).exists():
        raw = _read_package(folder, evidence, MAX_MANIFEST)
        if not isinstance(json.loads(raw), dict):
            raise ValueError('Expected a compatibility report')
        files[evidence] = raw
    files['manifest.json'] = (json.dumps(manifest, sort_keys=True, ensure_ascii=False, indent=2)+'\n').encode()
    return slug, {f"{manifest['slot']}/{key}":value for key,value in files.items()}


def pack(assets, characters, slots, destination):
    """Require explicit slots. Invalid packages must stop authoring, never silently disappear."""
    if not slots or len(slots) != len(set(slots)):
        raise ValueError('Supply unique slots')
    if destination.exists() or destination.is_symlink():
        raise FileExistsError(destination)
    destination.parent.mkdir(parents=True, exist_ok=True)
    checks, combined, current, claims = {}, {}, {}, set()
    bindings = {}
    with tempfile.TemporaryDirectory(dir=destination.parent) as private:
        stage = Path(private)/'output'
        stage.mkdir()
        for slot in sorted(slots):
            info = slot_info(slot)
            folder = characters/str(slot)
            loaded = _load(folder, assets)
            manifest, originals, _, payloads, _ = loaded
            for key, data in originals.items():
                digest = sha256(data).digest()
                if bindings.setdefault(key, digest) != digest:
                    raise ValueError('Original resources changed while packaging')
            current, claims = _compose(loaded, current, claims)
            slug, files = package_files(folder, manifest, payloads)
            filename = f"MaxSpin-{slot:02}-{slug}.zip"
            checks[filename] = archive(stage/filename, files)
            combined.update(files)
            print(f"{slot} {info['target']} -> {manifest['name']}", flush=True)
        if len(slots) > 1:
            filename = 'MaxSpin-Athletes.zip'
            checks[filename] = archive(stage/filename, combined)
        (stage/'SHA256SUMS').write_bytes(''.join(f'{h}  {n}\n' for n,h in sorted(checks.items())).encode())
        stage.rename(destination)
    return checks


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('assets','characters','output'):
        parser.add_argument('--'+key, type=Path, required=True)
    parser.add_argument('--slots', type=int, nargs='+', required=True)
    args = parser.parse_args()
    pack(args.assets, args.characters, args.slots, args.output)
