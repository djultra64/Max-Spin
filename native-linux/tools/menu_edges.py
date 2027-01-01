"""Extend original Menu artwork in a private asset view. Own work by djultra64."""
from hashlib import sha256
from io import BytesIO
from pathlib import Path
import re
import struct
from zipfile import ZipFile

ARCHIVE = 'Media/MenuPart/Rui/MainMenu.ruirr'
LAYOUT = 'Media/MenuPart/Rui/MainMenu.rui'
VENUE = 'Scenes/environmentselect.sceneData'
VENUE_SHA = '11b8cdb6092b7cdebf36853ab43ce1aac60ceec8ae81959b399dfbffe9b31c84'
SOURCE = 'eff0e9e3ec035f33e7137ba31c46d0fa1fd304c2efce79275e94bc5e5b9949c3'
# Original 640 x 480 canvas. Keep the border out of the linear sampling
# footprint. The arena photo also has a -1.91 unit horizontal translation.
BACKGROUNDS = {
    'newmain': {'mask'},
    'sideselect': {'bg_assign_pad'},
    'newfacetoface': {'bg_assign_pad'},
    'newplayerselect': {'PselectBg', 'PselectBg1', 'BgNoir'},
    'ct_newplayerselect': {'CTPlayerSelectBg'},
    'ct_roster': {'RosterBg', 'bg_light', 'bg_light1', 'bg_light2', 'bg_light3'},
    'environmentselect': {'bg', 'scroller', 'ph_dds'},
    'trainingschool': {'Menu_Bg_Bg'},
    'start': {'Menu_startscreen_full_startscreen_full'},
}
STRIPE = re.compile(r'(?:(?:Generic|pc)_)?title_underl[12]?')


def extend_mesh(data, offset, scene, name):
    """Move just the outside edge of a stripe, or both edges of a background."""
    stripe = (scene.startswith('title_') or scene == 'trainingschool') and STRIPE.fullmatch(name)
    if not stripe and name not in BACKGROUNDS.get(scene, ()):
        return False
    positions = range(offset, offset + 128, 32)
    xs = [struct.unpack_from('<f', data, p)[0] for p in positions]
    extent = 128 if stripe else 320
    if sorted(xs) != [-extent, -extent, extent, extent]:
        raise ValueError('Unexpected menu quad: ' + name)
    # The upper and lower copies are mirrored. Roster uses the inverse art.
    outer = 128 if scene == 'title_custom_roster' else -128
    for p, x in zip(positions, xs):
        if stripe:
            if x != outer:
                continue
            x = 168 if outer > 0 else -160
        else:
            margin = 5 if name == 'ph_dds' else 2
            x += margin if x > 0 else -margin
        struct.pack_into('<f', data, p, x)
    return True


def geometry(raw, scene):
    """Walk the known uncompressed RUI geometry, leaving UVs and materials alone."""
    data = bytearray(raw)
    pos = 4
    changed = []
    for _ in range(struct.unpack_from('<I', data)[0]):
        name = data[pos+1:pos+1+data[pos]].decode('latin1')
        pos += 1 + data[pos]
        parts, = struct.unpack_from('<I', data, pos)
        pos += 4
        for _ in range(parts):
            fmt, size = struct.unpack_from('<II', data, pos)
            pos += 8
            if fmt == 0x112 and size == 128 and extend_mesh(data, pos, scene, name):
                changed.append(name)
            pos += size
            pos += 4 + struct.unpack_from('<I', data, pos)[0]
            # Shader class, material name, flags.
            pos += 1 + data[pos]
            pos += 1 + data[pos]
            pos += 1
    if pos != len(data):
        raise ValueError('Unexpected menu geometry: ' + scene)
    return bytes(data), changed


def venue_layout(raw):
    # The video has its own PositioningInfo, independent of the static photo.
    # Locate the complete transform through its node. Preserve the existing
    # bytecode, including the other clips and the animation of the parent.
    if sha256(raw).hexdigest() != VENUE_SHA:
        raise ValueError('Unexpected venue scene')
    from rui_scene_inventory import decode
    graph = decode(raw)['SceneData']['Graph']
    video = graph['Children'][2]['Children'][2]['Children'][2]
    transform = video['PositioningInfo'].encode('latin1')
    if video['Name'] != 'ph_video' or len(transform) != 48 or raw.count(transform) != 1:
        raise ValueError('Unexpected venue video')
    adjusted = bytearray(transform)
    struct.pack_into('<f', adjusted, 0, 0.0)
    # Keep the 640 x 350 basis for native menu_movie_layout UV cropping.
    return raw.replace(transform, adjusted)



INTRO = 'Media/Rui/MatchIntro.ruirr'
INTRO_MESH = 'Scenes/InGameIntro.geom'
INTRO_SHA = 'a48b5d2560006e53d0f615eff0763a7a8ee02e1875b6331f813beb7c2f239f66'


def intro_bar(assets):
    """Continue the straight end to the viewport, leaving the bevel in place."""
    source = (Path(assets)/INTRO).read_bytes()
    if sha256(source).hexdigest() != INTRO_SHA:
        raise ValueError('Unknown match introduction')
    out = BytesIO()
    with ZipFile(BytesIO(source)) as src, ZipFile(out, 'w') as dst:
        for entry in src.infolist():
            mesh = src.read(entry)
            if entry.filename == INTRO_MESH:
                # The first four texels have a transparent outside edge. Extend
                # from texel 4, keeping the original slope and all other artwork.
                tag = b'\x10hud_introbarre_B'
                pos = mesh.index(tag)+len(tag)
                if struct.unpack_from('<III',mesh,pos) != (1,0x112,128):
                    raise ValueError('Unexpected match intro strip')
                start = pos+12
                vertices = list(struct.iter_unpack('<8f',mesh[start:start+128]))
                end = start+128
                if struct.unpack_from('<I6H',mesh,end) != (12,3,0,1,1,2,3):
                    raise ValueError('Unexpected match intro indices')
                end += 16
                # The parent scales by .923 and translates by 3.61. The
                # original edge lands about 11 units inside the 640-wide frame.
                for j in (0,3):
                    row = list(vertices[j])
                    row[0],row[6] = -315., -.5+4/512
                    vertices[j] = tuple(row)
                    row[0] = -342.
                    vertices.append(tuple(row))
                data = b''.join(struct.pack('<8f',*v) for v in vertices)
                indices = struct.pack('<I12H',24,3,0,1,1,2,3,5,4,0,0,3,5)
                mesh = mesh[:start-4]+struct.pack('<I',len(data))+data+indices+mesh[end:]
            dst.writestr(entry,mesh)
    return out.getvalue()


def menu_overlay(assets, layout_root=None):
    """Produce the replacement in memory, never reopen original files for writing."""
    raw = (Path(assets) / ARCHIVE).read_bytes()
    if sha256(raw).hexdigest() != SOURCE:
        raise ValueError('Unrecognized Menu resource archive')
    out = BytesIO()
    changes = {}
    with ZipFile(BytesIO(raw)) as source, ZipFile(out, 'w') as target:
        for item in source.infolist():
            data = source.read(item)
            if item.filename.endswith('.geom'):
                scene = Path(item.filename).stem
                if scene.startswith('title_') or scene in BACKGROUNDS:
                    data, names = geometry(data, scene)
                    if names:
                        changes[scene] = set(names)
            target.writestr(item, data)
    if any(not names <= changes.get(scene, set()) for scene, names in BACKGROUNDS.items()):
        raise ValueError('Missing menu background')
    if sum(bool(STRIPE.fullmatch(n)) for names in changes.values() for n in names) != 34:
        raise ValueError('Missing menu stripe')
    # Keep the verified session layout, including the active footer patches.
    layout = BytesIO()
    with ZipFile(Path(layout_root or assets) / LAYOUT) as source, ZipFile(layout, 'w') as target:
        if source.namelist().count(VENUE) != 1:
            raise ValueError('Missing venue scene')
        for item in source.infolist():
            data = source.read(item)
            target.writestr(item, venue_layout(data) if item.filename == VENUE else data)
    return {ARCHIVE: out.getvalue(), LAYOUT: layout.getvalue(), INTRO: intro_bar(assets)}

