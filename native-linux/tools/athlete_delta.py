"""Bounded member patches for the additive roster. Own work by djultra64.

Each delta operates on one decompressed member of an authenticated local
archive. It can neither name a file on disk nor change the member inventory.
"""
from hashlib import sha256
import struct
import zlib

from character_formats import pack_zlb, payloads, rebuild_pam, unpack_zlb

SCHEMA = 'maxspin-athlete-delta-v2'
MAGIC = b'MSD2'
HEADER = struct.Struct('<BII32s')
SPAN = struct.Struct('<iI')
LIMIT = 16 * 1024 * 1024
MEMBERS = ('player.ini', 'scorename.dds', 'playerlod00.ooo', 'playerlod01.ooo',
           'textures/tex.pak')


def apply(before, patch, expected, textures=None, *, meshes=None):
    if not 0 < expected <= LIMIT or not 0 < len(patch) <= LIMIT:
        raise ValueError('Invalid athlete delta size')
    decoder = zlib.decompressobj()
    try:
        data = decoder.decompress(patch, expected+65536*(SPAN.size+36)+1)
    except zlib.error as error:
        raise ValueError('Damaged athlete delta') from error
    if not decoder.eof or decoder.unused_data or decoder.unconsumed_tail:
        raise ValueError('Invalid athlete delta stream')
    out = bytearray()
    pos = 0
    for _ in range(65536):
        if pos == len(data):
            break
        if pos+SPAN.size > len(data):
            raise ValueError('Truncated athlete span')
        offset, size = SPAN.unpack_from(data, pos)
        pos += SPAN.size
        if offset == -4:
            if meshes is None or pos+36+size > len(data) or not size or len(out)+size > expected:
                raise ValueError('Invalid creator mesh span')
            mesh = meshes.get(data[pos:pos+32].hex())
            start, = struct.unpack_from('<I', data, pos+32)
            pos += 36
            if mesh is None or start+size > len(mesh):
                raise ValueError('Creator mesh span outside its source')
            base = mesh[start:start+size]
            edits = data[pos:pos+size]
            if edits.count(0) == size:
                out.extend(base)
            else:
                out.extend((a+b)&255 for a,b in zip(base, edits))
            pos += size
            continue
        if offset in (-2, -3):
            if textures is None or pos+32 > len(data) or not size or len(out)+size > expected:
                raise ValueError('Invalid local texture reference')
            texture = textures.get(data[pos:pos+32].hex())
            if len(texture) != size:
                raise ValueError('Local texture length mismatch')
            pos += 32
            if offset == -3:
                if pos+size > len(data):
                    raise ValueError('Truncated texture difference')
                out.extend((a+b)&255 for a,b in zip(texture, data[pos:pos+size]))
                pos += size
            else:
                out.extend(texture)
            continue
        if not size or pos+size > len(data) or len(out)+size > expected:
            raise ValueError('Invalid athlete span length')
        span = data[pos:pos+size]
        pos += size
        if offset == -1:
            out.extend(span)
        elif 0 <= offset <= len(before)-size:
            if span.count(0) == size:
                out.extend(before[offset:offset+size])
            else:
                out.extend((u+v)&255 for u,v in zip(before[offset:offset+size], span))
        else:
            raise ValueError('Invalid athlete source range')
    if pos != len(data) or len(out) != expected:
        raise ValueError('Incomplete athlete delta')
    return bytes(out)


def restore(archive, patch, prefix, *, shared=False, textures=None, meshes=None):
    """Rebuild only the two outfit archives and their validated INI overrides."""
    if patch[:4] != MAGIC or len(patch) > LIMIT:
        raise ValueError('Unknown athlete patch')
    source = payloads(archive)
    changes = {}
    pos, total = 4, 0
    while pos < len(patch):
        if pos+HEADER.size > len(patch):
            raise ValueError('Incomplete athlete record')
        member, size, stored, check = HEADER.unpack_from(patch, pos)
        pos += HEADER.size
        total += size
        if member >= (1 if shared else len(MEMBERS)) or total > LIMIT or pos+stored > len(patch):
            raise ValueError('Invalid athlete delta record')
        key = prefix+MEMBERS[member]
        if key not in source or key in changes:
            raise ValueError('Unknown or repeated athlete member')
        before = unpack_zlb(source[key])
        after = apply(before, patch[pos:pos+stored], size, textures if member == 4 else None,
                      meshes=meshes if member in (2, 3) else None)
        pos += stored
        if sha256(after).digest() != check:
            raise ValueError('Reconstructed athlete member hash mismatch')
        changes[key] = pack_zlb(after, source[key], level=1)
    if not changes:
        raise ValueError('Empty athlete patch')
    return changes[prefix+'player.ini'] if shared else rebuild_pam(archive, changes)
