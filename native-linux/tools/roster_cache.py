"""Local snapshot for an unchanged, fully validated additive roster. djultra64."""
from hashlib import sha256
import json
import os
from pathlib import Path
import struct
import tempfile

from character_packages import DELTA_SCHEMA, SLOTS, MAX_MANIFEST, MAX_FILE, _read_package
from selector_roster import DATABASE, INI, PLAYERS

LEAF = 'exhibition-roster-v2.bin'
LIMIT = 128 * 1024 * 1024


def fingerprint(assets, packages):
    """Cache only canonical additive packages. Unknown layouts use the full validator."""
    if not packages.is_dir():
        return None
    h = sha256(b'maxspin-validated-additions-v2\0')
    paths = {DATABASE:DATABASE, INI:INI}
    sources = {DATABASE, INI, 'Media/Wads/GamePart.wad', 'Media/Wads/PlayerCreatorMaleCloth.wad'}
    slots = set()
    def include(name, data):
        h.update(name.encode('ascii')+b'\0')
        digest = sha256(data).digest()
        h.update(digest)
        return digest
    for folder in sorted(packages.iterdir()):
        if not folder.name.isdecimal() or not folder.is_dir():
            continue
        if not any(p.name.casefold() == 'manifest.json' for p in folder.iterdir()):
            continue
        slot = int(folder.name)
        if not 1 <= slot <= 16 or str(slot) != folder.name:
            return None
        raw = _read_package(folder, 'manifest.json', MAX_MANIFEST)
        meta = json.loads(raw)
        if meta.get('schema') != DELTA_SCHEMA or meta.get('slot') != slot:
            return None
        include(folder.name+'/manifest.json', raw)
        rows = [*meta['files'].values(), *meta.get('member_updates', [])]
        if len(rows) > 4:
            return None
        slots.add(slot)
        for row in rows:
            name = row['path']
            include(folder.name+'/'+name, _read_package(folder, name, 16*1024*1024))
        for o in (0,1):
            original = PLAYERS+SLOTS[slot-1][0]+f'{o:02}.wad'
            sources.add(original)
            paths[PLAYERS+f'MSPIN{slot:02}{o:02}.wad'] = original
    if not slots:
        return None
    from local_textures import catalog, CONFIG
    from local_meshes import CONFIG as MESH_CONFIG, catalog as mesh_catalog
    include(MESH_CONFIG.name, MESH_CONFIG.read_bytes())
    sources.update('Media/'+name for name in mesh_catalog())
    include(CONFIG.name, CONFIG.read_bytes())
    sources.update('Media/'+name for name in catalog())
    for name in ('local_meshes.py','local_textures.py','athlete_delta.py','character_packages.py','character_formats.py','selector_roster.py','exhibition.py'):
        include(name, Path(__file__).with_name(name).read_bytes())
    digests = {name:include(name, _read_package(assets, name, MAX_FILE)) for name in sorted(sources)}
    return h.digest(), {k:digests[v] for k,v in paths.items()}, sum(1<<(i-1) for i in slots)


def read(root, identity):
    """No paths, code, or attacker-selected archive names come from the cache."""
    key, sources, mask = identity
    data = _read_package(root, LEAF, LIMIT)
    if len(data) < 64 or data[:32] != key or sha256(memoryview(data)[:-32]).digest() != data[-32:]:
        raise ValueError('Roster changed or damaged')
    pos, result = 32, {}
    for name in sorted(sources):
        if pos+4 > len(data)-32:
            raise ValueError('Missing cached outfit')
        size, = struct.unpack_from('<I',data,pos)
        pos += 4
        if not 0 < size <= MAX_FILE or pos+size > len(data)-32:
            raise ValueError('Invalid cached outfit length')
        result[name] = data[pos:pos+size]
        pos += size
    if pos != len(data)-32:
        raise ValueError('Unexpected roster data')
    return result, sources, mask


def store(root, identity, result, sources, mask):
    if identity[1] != sources or identity[2] != mask or result.keys() != sources.keys():
        return
    if sum(map(len,result.values()))+4*len(result)+64 > LIMIT:
        return
    # This directory belongs to the installation, outside the mod tree.
    # An interrupted write always leaves the last complete snapshot intact.
    with tempfile.TemporaryDirectory(dir=root, prefix='.roster-') as tmp:
        path = Path(tmp)/LEAF
        digest = sha256()
        with path.open('xb') as out:
            def write(data):
                digest.update(data)
                out.write(data)
            write(identity[0])
            for name in sorted(result):
                write(struct.pack('<I', len(result[name])))
                write(result[name])
            out.write(digest.digest())
        os.replace(path, root/LEAF)
