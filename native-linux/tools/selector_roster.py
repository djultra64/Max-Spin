"""Exhibition roster in a private session view. Own work by djultra64.

The package validator and its composition rules remain authoritative. Copy the
validated records to independent paths before the title sees any of them.
"""
import copy
import struct
import zlib
from pathlib import Path
from character_formats import Pml, pack_zlb, payloads, rebuild_pam, unpack_zlb
from character_packages import SLOTS

INI = 'Media/Wads/GameIni.wad'
DATABASE = 'Media/Wads/Db.wad'
PLAYERS = 'Media/Wads/Players/'
PREFIX = 'media/gamepart/players/'


def checksum(path):
    return zlib.crc32(path.lower().replace('/', '\\').encode('cp1252'))


def _archive_with(raw, extra, *, rename=None):
    """Preserve existing indices, folder flags and payloads. Reindex by path CRC."""
    original = payloads(raw)
    count, strings, length, base = struct.unpack_from('<HHII', raw, 8)
    names = bytearray(raw[36+count*32:36+count*32+length])
    table, nodes, known = [], [], {}
    for i in range(count):
        key, index, at, flags, parent, pad = struct.unpack_from('<6I', raw, 36+8*count+i*24)
        known[key] = [index, at, flags, parent, pad]
    def path(key):
        _, at, _, parent, _ = known[key]
        name = names[at:names.index(0,at)].decode('cp1252')
        return path(parent)+'/'+name if parent else name
    paths = set()
    def add(name, index, at, flags, pad, data):
        parent = name.rpartition('/')[0]
        key = checksum(name)
        if key in paths:
            raise ValueError('duplicate selector path')
        paths.add(key)
        nodes.append((key, index, at, flags, checksum(parent) if parent else 0, pad))
        table.append(data)
    for key, (index, at, flags, _, pad) in sorted(known.items(), key=lambda item:item[1][0]&65535):
        name = path(key)
        data = original.get(name.lower())
        if rename:
            old, new = rename
            parts = name.split('/')
            if parts[-1].lower() == old.lower():
                at = len(names)
                names.extend(new.encode('ascii')+b'\0')
            name = '/'.join(new if p.lower()==old.lower() else p for p in parts)
        add(name,index,at,flags,pad,data)
    for name, data in extra.items():
        parts = name.split('/')
        for end in range(1,len(parts)+1):
            item = '/'.join(parts[:end])
            if checksum(item) in paths:
                if end == len(parts):
                    raise ValueError('selector would replace a player')
                continue
            at = len(names)
            names.extend(parts[end-1].encode('cp1252')+b'\0')
            leaf = end==len(parts)
            add(item,0xcdcd0000|len(table),at,0xcdcdcdce if leaf else 0xcdcdcdcf,
                0xcdcdcdcd,data if leaf else None)
    lookup = b''.join(struct.pack('<6I',*n) for n in sorted(nodes))
    base = (36+32*len(nodes)+len(names)+3)&~3
    arrays, contents = bytearray(), bytearray()
    for data in table:
        if data is None:
            arrays.extend(struct.pack('<II',0xc0000000,0xffffffff))
        else:
            contents.extend(bytes((-len(contents))%4))
            arrays.extend(struct.pack('<II',len(data),base+len(contents)))
            contents.extend(data)
    header = struct.pack('<8sHH5I',b'PAM_PAK\0',len(nodes),names.count(0),len(names),base,
                         zlib.crc32(arrays),zlib.crc32(lookup),zlib.crc32(names))
    result = header+struct.pack('<I',zlib.crc32(header))+arrays+lookup+names
    result = result.ljust(base,b'\0')+contents
    checked = payloads(result)
    expected = original if not rename else {
        k.replace('/'+rename[0].lower()+'/', '/'+rename[1].lower()+'/'):v
        for k,v in original.items()}
    if checked != {**expected, **{k.lower():v for k,v in extra.items()}}:
        raise ValueError('incomplete selector archive')
    return result


def _clone(dest, source, table, query, changes):
    record = copy.deepcopy(source.node(table+'/'+query))
    fields = {source.key(k): str(v) for k,v in changes.items()}
    if not fields.keys() <= dict(record.properties).keys():
        raise ValueError('missing selector property')
    record.properties[:] = [(k,fields.get(k,v)) for k,v in record.properties]
    dest.node(table).children.append(record)


def additive(assets, accepted, *, retained=None, slots=None):
    assets = Path(assets)
    if not accepted or slots == set():
        return {}, 0
    retained = retained or {}
    raw = retained.get(DATABASE) or (assets/DATABASE).read_bytes()
    db, revised = payloads(raw), payloads(accepted.get(DATABASE,raw))
    tables = ['media/db/playerlist.pml','media/db/players(m).pml']
    info, players = [Pml(unpack_zlb(db[k])) for k in tables]
    source, profiles = [Pml(unpack_zlb(revised[k])) for k in tables]
    ini = retained.get(INI) or (assets/INI).read_bytes()
    configs = payloads(accepted.get(INI,ini))
    result, extra, mask = {}, {}, 0
    for i,(target,ident) in enumerate(SLOTS[:16]):
        if slots is not None and i+1 not in slots:
            continue
        if PLAYERS+target+'00.wad' not in accepted:
            continue
        alias = f'MSPIN{i+1:02}'
        # Type 1 keeps these entries outside the legacy fixed 8+8 grid.
        _clone(players,profiles,'TRPlayer',f'Id={ident}',
               dict(CodeName=alias,Id=200+i,Type=1))
        for costume in ('00','01'):
            old,new = target+costume, alias+costume
            _clone(info,source,'TPLayerInfo','DirName='+old,dict(DirName=new,DBName=alias))
            for k,v in configs.items():
                if k.startswith(PREFIX+old.lower()+'/'):
                    extra['Media/GamePart/Players/'+new+'/'+k.split('/')[-1]] = v
            result[PLAYERS+new+'.wad'] = _archive_with(accepted[PLAYERS+old+'.wad'],{},
                                                       rename=(old,new))
        mask |= 1<<i
    if mask:
        result[INI] = _archive_with(ini,extra)
        result[DATABASE] = rebuild_pam(raw,{k:pack_zlb(tree.encode(),db[k])
                                            for k,tree in zip(tables,(info,players))})
    return result,mask

def inventory(packages):
    """Freeze an identity for the local selector index."""
    from character_formats import sha
    from character_packages import _read_package, MAX_FILE
    root = Path(packages)
    result = {}
    for i in range(1,17):
        folder = root / str(i)
        if not folder.is_dir() or not (folder/'manifest.json').is_file():
            continue
        for p in sorted(folder.rglob('*')):
            if p.is_file() and p.name!='.gitkeep':
                rel = p.relative_to(root).as_posix()
                result[rel] = sha(_read_package(root,rel,MAX_FILE))
    return result


def prepared_session(assets, packages, cache, directory):
    """Use only the frozen companion of these exact validated package bytes."""
    import json
    from character_formats import sha
    from character_packages import _overlay, _read_package, MAX_FILE
    meta = json.loads((cache/'library.json').read_bytes())
    if inventory(packages) != {k:v for k,v in meta['packages'].items() if not k.endswith('/.gitkeep')}:
        raise ValueError('The selector roster changed. Rebuild the player list.')
    if sha((cache/'lists.bin').read_bytes()) != meta['lists']:
        raise ValueError('Damaged player list')
    replacements = {}
    for name,digest in meta['resources'].items():
        if name not in (INI,DATABASE) and name not in {
            PLAYERS+f'MSPIN{i:02}{o:02}.wad' for i in range(1,17) for o in range(2)}:
            raise ValueError('unexpected roster path')
        data = _read_package(cache/'private',name,MAX_FILE)
        if sha(data) != digest:
            raise ValueError('damaged roster data')
        replacements[name] = data
    from menu_edges import menu_overlay
    replacements.update(menu_overlay(assets))
    _overlay(Path(assets),directory,replacements)
    for name,data in replacements.items():
        if name.startswith(PLAYERS):
            # These are new leaves. No original file or link is opened for writing.
            with (directory/name).open('xb') as out:
                out.write(data)
            (directory/name).chmod(0o400)

def library_for(cache, packages):
    """Content-address local builds so a running session never changes."""
    import json
    from character_formats import sha
    identity = inventory(packages)
    if not cache.exists():
        return cache
    manifest = json.loads((cache/'library.json').read_bytes())
    if identity == manifest['packages']:
        return cache
    key = sha(json.dumps(identity,sort_keys=True).encode())
    return cache/'rosters'/key
