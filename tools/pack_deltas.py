#!/usr/bin/env python3
"""Author additive exhibition patches. Own work by djultra64.

Requires bsdiff4 for authoring only. Verify the provenance of all changed
meshes and art before distribution. A binary delta is not a license.
"""
import argparse
from copy import deepcopy
from hashlib import sha256
import json
from pathlib import Path
import struct
import tempfile
import zlib

from pack_athletes import archive, _load, _compose
from character_formats import payloads, unpack_zlb, parse_texpak
from local_textures import LocalTextures
from athlete_delta import SCHEMA, MAGIC, MEMBERS, SPAN, HEADER, apply


def difference(before, after, textures=None):
    if textures is not None:
        # Never encode a copy of a recognized disc texture as an insertion.
        refs = {r['offset']:r for r in parse_texpak(after) if r['payload_sha256'] in textures.paths or r['payload_sha256'] in textures.bases}
        spans = bytearray()
        start = 0
        for offset, row in sorted(refs.items()):
            if start < offset:
                spans.extend(SPAN.pack(-1,offset-start))
                spans.extend(after[start:offset])
            key = row['payload_sha256']
            start = offset+row['bytes']
            if key in textures.bases:
                digest = textures.bases[key]
                spans.extend(SPAN.pack(-3,row['bytes']))
                spans.extend(bytes.fromhex(digest))
                spans.extend((a-b)&255 for a,b in zip(after[offset:start], textures.get(digest)))
            else:
                spans.extend(SPAN.pack(-2,row['bytes']))
                spans.extend(bytes.fromhex(key))
        if start < len(after):
            spans.extend(SPAN.pack(-1,len(after)-start))
            spans.extend(after[start:])
        packed = zlib.compress(spans, 9)
        if apply(before, packed, len(after), textures) != after:
            raise ValueError('Local texture round trip failed')
        return packed
    from bsdiff4 import core
    controls, diffs, literals = core.diff(before, after)
    src = d = l = 0
    spans = bytearray()
    for size, extra, seek in struct.iter_unpack('<QQQ', controls):
        if size:
            if src < 0 or src+size > len(before):
                raise ValueError('Authoring source span outside member')
            spans.extend(SPAN.pack(src, size))
            spans.extend(diffs[d:d+size])
            d += size
        if extra:
            spans.extend(SPAN.pack(-1, extra))
            spans.extend(literals[l:l+extra])
            l += extra
        src += size + (seek if seek < 2**63 else -(seek-2**63))
    patch = zlib.compress(spans, 9)
    if apply(before, patch, len(after)) != after:
        raise ValueError('Authoring round trip failed')
    return patch


def encode(original, revised, prefix, shared=False, textures=None, *, creator=None, slot=None):
    patch = bytearray(MAGIC)
    for i, name in enumerate(MEMBERS[:1] if shared else MEMBERS):
        key = prefix+name
        before, after = unpack_zlb(original[key]), unpack_zlb(revised[key])
        if after == before:
            continue
        if i in (2,3) and creator is not None:
            packed = creator.encode(after, slot, i-2)
        else:
            packed = difference(before, after, textures if i == 4 else None)
        patch.extend(HEADER.pack(i, len(after), len(packed), sha256(after).digest()))
        patch.extend(packed)
    return bytes(patch)


def convert(assets, source, target, creator=None):
    manifest, bases, outfits, files, _ = _load(source, assets)
    if manifest['schema'] != 'maxspin-character-v1' or manifest['slot'] > 16:
        raise ValueError('Expected a validated male v1 input')
    target.mkdir()
    meta = deepcopy(manifest)
    meta['schema'] = SCHEMA
    meta['compatibility'].update(evidence='validation.json',
                                 scope='Two outfits, both detail levels, verified local reconstruction')
    output = {}
    def store(name, data):
        output[name] = data
        return dict(path=name, sha256=sha256(data).hexdigest())
    textures = LocalTextures(assets)
    for key, data in outfits.items():
        outfit = key[-6:-4]
        prefix = 'media/gamepart/players/'+meta['target'].lower()+outfit+'/'
        patch = encode(payloads(bases[key]), payloads(data), prefix, textures=textures,
                       creator=creator, slot=meta['slot'])
        meta['files'][key] = store(f'outfit-{outfit}.msd', patch)
    # No legacy headshots, gallery thumbnails, audio or bundled UI resources.
    meta['member_updates'] = []
    for row in manifest.get('member_updates', []):
        member = row['member']
        if member.endswith('/player.ini'):
            prefix = member[:-len('player.ini')]
            patch = encode(payloads(bases[row['archive']]), {member:files[row['path']]}, prefix, True)
            if patch != MAGIC:
                meta['member_updates'].append({'archive':row['archive'], 'member':member,
                    **store(f'profile-{prefix[-3:-1]}.msd', patch)})
    def document(name, obj):
        output[name] = (json.dumps(obj, sort_keys=True, ensure_ascii=False, indent=2)+'\n').encode()
    document('manifest.json', meta)
    document('validation.json', dict(slot=meta['slot'], author=meta['author'],
                                     outfits=2, levels=2, format=SCHEMA))
    for name, data in output.items():
        (target/name).write_bytes(data)
    verified = _load(target, assets)
    for key, data in verified[2].items():
        before, after = payloads(outfits[key]), payloads(data)
        if before.keys() != after.keys() or any(unpack_zlb(before[k]) != unpack_zlb(after[k]) for k in after):
            raise ValueError('Reconstructed outfit differs from the validated input')
    return verified, output


def pack(assets, characters, slots, destination, creator_head=None):
    if not slots or len(slots) != len(set(slots)) or any(not 1 <= s <= 16 for s in slots):
        raise ValueError('Supply unique male slots')
    if destination.exists() or destination.is_symlink():
        raise FileExistsError(destination)
    creator = None
    if creator_head is not None:
        from creator_parts import CreatorParts
        creator = CreatorParts(assets, creator_head)
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as tmp:
        stage = Path(tmp)/'output'
        stage.mkdir()
        current, claims, combined, checks = {}, set(), {}, {}
        for i in sorted(slots):
            loaded, output = convert(assets, characters/str(i), Path(tmp)/str(i), creator)
            current, claims = _compose(loaded, current, claims)
            items = {f'{i}/{k}':v for k,v in output.items()}
            name = f'MaxSpin-Player-{i:02d}.zip'
            checks[name] = archive(stage/name, items)
            combined.update(items)
            print(i, loaded[0]['name'], checks[name], flush=True)
        if len(slots) > 1:
            name = 'MaxSpin-Athletes.zip'
            checks[name] = archive(stage/name, combined)
        (stage/'SHA256SUMS').write_bytes(''.join(f'{h}  {n}\n' for n,h in sorted(checks.items())).encode())
        if creator is not None:
            print(json.dumps(creator.stats, sort_keys=True), flush=True)
        stage.rename(destination)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('assets','characters','output'):
        parser.add_argument('--'+key, type=Path, required=True)
    parser.add_argument('--slots', type=int, nargs='+', required=True)
    parser.add_argument('--creator-head', type=Path,
                        help='Neutral compressed creator model for UV correspondence. Authoring only.')
    args = parser.parse_args()
    pack(args.assets, args.characters, args.slots, args.output, args.creator_head)
