"""Author per-object edits against local creator models. Own work by djultra64.

Only the author needs a neutral head with the same vertex ordering as the
sculpt. No source vertices, reference save or input paths go in the catalog.
"""
from collections import Counter, defaultdict
import struct
import zlib

from athlete_delta import SPAN, apply
from character_formats import parse_model, unpack_zlb
from local_meshes import LocalMeshes


def rows(node):
    for stream in node['streams'].values():
        stride = stream['stride']
        for i in range(stream['count']):
            yield stream['offset']+i*stride, stride


def triangles(data, node):
    """Compare non-degenerate triangles across strip and skin batching changes."""
    faces = Counter()
    for draw in node['draw_ranges']:
        stream = node['streams'][draw['format']]
        def uv(i):
            p = stream['offset']+i*stream['stride']+24
            return data[p:p+8]
        uvs = [uv(i) for i in draw['indices']]
        for a, b, c in zip(uvs, uvs[1:], uvs[2:]):
            if a != b and a != c and b != c:
                faces[tuple(sorted((a, b, c)))] += 1
    return faces


def match_head(reference, node, local, original):
    if triangles(reference, node) != triangles(local, original):
        raise ValueError('The two heads do not cover the same UV triangles')
    # Batch order can change between creator builds. At UV seams prefer the
    # same weight count and the closest neutral position, never a painted UV.
    pool = defaultdict(list)
    for off, stride in rows(original):
        pool[local[off+24:off+32]].append((off, stride))
    mapping = []
    for pos, size in rows(node):
        point = struct.unpack_from('<3f', reference, pos)
        def distance(pair):
            off, stride = pair
            other = struct.unpack_from('<3f', local, off)
            return (sum((a-b)**2 for a,b in zip(point,other)), abs(size-stride), off)
        candidates = pool[reference[pos+24:pos+32]]
        if not candidates:
            raise ValueError('Unmatched neutral head vertex')
        mapping.append(min(candidates, key=distance))
    return mapping


def index_start(data, node):
    indices = [i for draw in node['draw_ranges'] for i in draw['indices']]
    signature = struct.pack('<II', 0x12345684, len(indices))
    signature += struct.pack('<'+'H'*len(indices), *indices)
    return data.index(signature, node['start'], node['end'])+8


class CreatorParts:
    def __init__(self, assets, neutral):
        self.local = LocalMeshes(assets)
        self.parts = []
        self.stats = Counter()
        for key in self.local.paths:
            data = self.local.get(key)
            name = self.local.files[self.local.paths[key]]['models'][key]
            for node in parse_model(data, original_source=True, creator_source=True)['nodes']:
                self.parts.append((name, node, data, bytes.fromhex(key)))
        baseline = unpack_zlb(neutral.read_bytes())
        self.head = next(n for n in parse_model(baseline)['nodes'] if n['id']=='e2dd996b')
        _, base, raw, _ = next(p for p in self.parts if p[1]['id']==self.head['id'])
        self.order = match_head(baseline, self.head, raw, base)
        self.stats['head_vertices'] = len(self.order)
        self.stats['head_uv_triangles'] = len(triangles(raw, base))

    def donor(self, target, slot, lod):
        if target['id'] in ('13d59455','75ed28ac','02ea183a'):
            if slot in (9, 10):
                return next(p for p in self.parts if p[0].endswith('haircut_10/haircut_lod01.ooo'))
            choices = [p for p in self.parts if '/haircut/' in p[0]]
        elif target['id']=='509114f6':
            choices = [p for p in self.parts if '/racket/' in p[0] and p[0].endswith(f'lod0{lod+1}.ooo')]
        else:
            choices = [p for p in self.parts if p[1]['id']==target['id']]
        if target['streams'] and target['id']!='e2dd996b':
            choices = [p for p in choices if p[1]['draw_ranges']==target['draw_ranges']]
        if len(choices)!=1:
            raise ValueError(f"Ambiguous or missing creator object {target['id']} for slot {slot}, LOD {lod}")
        return choices[0]

    def encode(self, data, slot, lod):
        model = parse_model(data)
        result = bytearray()
        def literal(chunk, kind='metadata'):
            if chunk:
                result.extend(SPAN.pack(-1,len(chunk)))
                result.extend(chunk)
                self.stats[kind] += len(chunk)

        literal(data[:model['nodes'][0]['start']])
        for node in model['nodes']:
            _, base, raw, key = self.donor(node,slot,lod)
            self.stats['objects'] += 1

            def edit(offset, chunk):
                if not chunk:
                    return
                src = raw[offset:offset+len(chunk)]
                if offset < base['start'] or offset+len(chunk) > base['end']:
                    raise ValueError('Mesh reference crosses an object')
                result.extend(SPAN.pack(-4,len(chunk)))
                result.extend(key)
                result.extend(struct.pack('<I',offset))
                if src == chunk:
                    result.extend(bytes(len(src)))
                else:
                    result.extend(bytes((a-b)&255 for a,b in zip(chunk,src)))
                self.stats['local_bytes'] += len(chunk)

            def structural(start, end, previous, limit):
                # Small fixed-format records and material bindings. Align tails
                # after optional name, vertex size or palette metadata.
                chunk = data[start:end]
                n = min(len(chunk),limit-previous)
                literal(chunk[:len(chunk)-n])
                edit(limit-n,chunk[len(chunk)-n:])

            if not node['streams']:
                # An invisible clothing layer keeps only the bone palette.
                split = node['end']-16-20*len(node['palette'])
                structural(node['start'],split,base['start'],base['start']+split-node['start'])
                structural(split,node['end'],base['start'],base['end'])
                continue
            face = node['id']=='e2dd996b'
            hair = node['id'] in ('13d59455','75ed28ac','02ea183a')
            sculpt = hair and slot==10
            band = hair and slot==9
            if face and self.head['draw_ranges']!=node['draw_ranges']:
                raise ValueError('Face batching differs from the supplied neutral head')
            pos, src = index_start(data,node), index_start(raw,base)
            structural(node['start'],pos,base['start'],src)
            count = 2*node['indices']
            old = 2*base['indices']
            if sculpt:
                literal(data[pos:pos+count],'authored_hair')
            elif band:
                if node['draw_ranges'][:-1]!=base['draw_ranges'] or count-old!=388:
                    raise ValueError('Expected the original 194-vertex ribbon')
                edit(src,data[pos:pos+old])
                literal(data[pos+old:pos+count],'authored_band')
            else:
                if count>old:
                    raise ValueError('Unexpected extra geometry')
                edit(src,data[pos:pos+count])
            pos += count
            src += old
            row = 0
            for fmt, stream in node['streams'].items():
                donor = base['streams'][fmt]
                start, original = stream['offset'], donor['offset']
                structural(pos,start,src,original)
                pos = start+stream['stride']*stream['count']
                src = original+donor['stride']*donor['count']
                if sculpt:
                    if stream['count'] != (4852,3048)[lod]:
                        raise ValueError('Unexpected authored locks')
                    literal(data[start:pos],'authored_hair')
                elif band:
                    if pos-start != src-original+194*32:
                        raise ValueError('Unexpected authored ribbon')
                    edit(original,data[start:pos-194*32])
                    literal(data[pos-194*32:pos],'authored_band')
                elif face:
                    for at in range(start,pos,stream['stride']):
                        offset,size = self.order[row]
                        used = min(size,stream['stride'])
                        edit(offset,data[at:at+used])
                        literal(data[at+used:at+stream['stride']],'extra_weight_bytes')
                        row += 1
                else:
                    if pos-start != src-original:
                        raise ValueError('Creator stream dimensions changed')
                    edit(original,data[start:pos])
            if face and row!=len(self.order):
                raise ValueError('Incomplete face mapping')
            structural(pos,node['end'],src,base['end'])
        literal(data[model['nodes'][-1]['end']:])
        encoded = zlib.compress(result,9)
        if apply(b'',encoded,len(data),meshes=self.local)!=data:
            raise ValueError('Local mesh round trip failed')
        return encoded
