"""Build private selector textures from verified local models. djultra64."""
import argparse
import io
import re
import struct
import subprocess
import sys
from pathlib import Path
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from character_formats import parse_model, parse_texpak, payloads, unpack_zlb
from character_packages import SLOTS, collect_replacements
from poses import POSES, Rig, skin, stream_data


def get(wad, member):
    return unpack_zlb(next(v for k, v in wad.items() if k.endswith(member.lower())))


def texture_atlas(raw, opaque):
    rows = parse_texpak(raw, original_source=True)
    atlas = Image.new('RGBA', (2048, 2048))
    rects = {}
    x = y = height = 0
    for r in sorted(rows, key=lambda r: (-r['height'], -r['width'])):
        w, h = r['width'], r['height']
        if x+w > atlas.width:
            x, y, height = 0, y+height, 0
        if w > atlas.width or y+h > atlas.height:
            raise ValueError('texture atlas full')
        b = raw[r['offset']:r['offset']+r['bytes']]
        if r['format'] == 0:
            im = Image.frombytes('RGBA', (w,h), b, 'raw', 'BGRA')
        else:
            im = Image.frombytes('RGBA', (w, h), b, 'bcn', 3 if r["format"] == 8 else 1)
        if r['id'] in opaque:
            im.putalpha(255)
        atlas.paste(im, (x,y))
        rects[r['id']] = (x,y,w,h)
        x += w
        height = max(h, height)
    return atlas, rects


def diffuse(model, node):
    # The parser has validated program bounds, texture indices and draw ranges.
    at = model.index(bytes.fromhex('8e563412'), node['start'], node['end'])
    n = struct.unpack_from('<I', model, at+8)[0] // 4
    ops = struct.unpack_from('<%dI' % n, model, at+12)
    i, index = 0, 0
    while i < n:
        op = ops[i]
        if op == 26:
            index = ops[i+2] & 0xffff
        elif op == 17:
            yield node['resources'][index] if index != 65535 and node['resources'] else None
        i += {3: 2, 4: 2, 21: 2, 22: 2, 26: 4, 11: 2, 17: 3}[op]


def prepare_mesh(archive):
    wad = payloads(archive)
    binary = get(wad, 'playerlod00.ooo')
    model = parse_model(binary, original_source=True)
    opaque = {t for n in model['nodes'] if n['name'].startswith('M_')
              and 'CIL' not in n['name'] for t in diffuse(binary,n)}
    atlas, rects = texture_atlas(get(wad, 'textures/tex.pak'), opaque)
    draws = []
    for n in model['nodes']:
        # The second eyeball shell samples a reflection map additively in
        # the match renderer. A diffuse pass would occlude the iris.
        if n['name'].startswith('M_HUM_OEI_') and '_001_' in n['name']:
            continue
        streams = {f: stream_data(binary, n, f) for f in n['streams']}
        for draw, resource in zip(n['draw_ranges'], diffuse(binary,n), strict=True):
            stream = streams[draw['format']]
            if resource not in rects or stream[0][:,1].max() < 92:
                continue
            racket = n['id']=='509114f6' or 'raquette' in n['name'].lower()
            rect = rects[resource]
            if racket and len(draw['indices']) == 4:
                rect = (*rect[:2], -rect[2], rect[3])
            draws.append((stream, draw['indices'], rect, racket))
    return atlas, draws


def write_pose(pipe, rig, draws, pose):
    matrices = rig.pose(pose)
    # Keep the camera centered on the spine and leave space over the head.
    top = rig.bind['B_tête_01'][1] + 7
    draws = [draw for draw in draws if pose.racket or not draw[3]]
    pipe.write(struct.pack('<4fI', 0, top-43, 43, 43, len(draws)))
    transformed = {}
    for stream, indices, rect, _ in draws:
        if id(stream) not in transformed:
            transformed[id(stream)] = skin(stream, matrices)
        pipe.write(struct.pack('<I4f',len(indices),*rect))
        pipe.write(transformed[id(stream)][indices].astype('<f4', copy=False).tobytes())


def roster(assets, packages):
    extra, _ = collect_replacements(assets, packages)
    ini = 'Media/Wads/GameIni.wad'
    for custom in (False, True):
        if custom and ini not in extra:
            continue
        definitions = payloads(extra[ini] if custom else (assets/ini).read_bytes())
        for i, (target, _) in enumerate(SLOTS[:16]):
            path = 'Media/Wads/Players/'+target+'00.wad'
            if custom and path not in extra:
                continue
            config = get(definitions, '/'+target+'00/player.ini').decode('cp1252')
            name = re.search(r'(?im)^LongName\s*=\s*(.+)$', config).group(1).strip()
            if custom and i==8:
                path = path.replace('00.wad','01.wad')
            yield i+16*custom, name, extra[path] if custom else (assets/path).read_bytes()


def build(args):
    output = args.output
    output.mkdir(exist_ok=True, parents=True)
    rig = Rig(get(payloads((args.assets/'Media/Wads/GamePart.wad').read_bytes()), '/default.fig'))
    players = [(i,n,b) for i,n,b in roster(args.assets,args.packages)
               if not args.only or i in args.only]
    with subprocess.Popen([args.renderer, args.vert, args.frag], stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as gpu:
        try:
            gpu.stdin.write(struct.pack('<I',len(players)))
            for i,name,archive in players:
                print(i, name, flush=True)
                atlas, draws = prepare_mesh(archive)
                gpu.stdin.write(atlas.tobytes())
                gpu.stdin.write(struct.pack('<I',len(POSES)))
                for j,pose in enumerate(POSES):
                    write_pose(gpu.stdin, rig, draws, pose)
                    gpu.stdin.flush()
                    pixels = gpu.stdout.read(1024*1024*4)
                    im = Image.frombytes('RGBA', (1024,1024), pixels)
                    if not im.getbbox():
                        raise RuntimeError('empty pose')
                    # Supersampled alpha stays premultiplied during reduction.
                    im = im.resize((512,512),Image.Resampling.LANCZOS)
                    im.save(output/f'{i:02}-{j:02}.png',compress_level=1)
            gpu.stdin.close()
            if gpu.wait():
                raise RuntimeError('Vulkan portrait generation failed')
        finally:
            if gpu.poll() is None:
                gpu.kill()
    (output/'roster.txt').write_text(''.join(f'{i} {n}\n' for i,n,_ in players))


if __name__ == '__main__':
    options = argparse.ArgumentParser()
    for arg in ('assets','packages','renderer','vert','frag','output'):
        options.add_argument('--'+arg,type=Path,required=True)
    options.add_argument('--only',type=int,nargs='+')
    build(options.parse_args())
