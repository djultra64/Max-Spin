"""Session resources for the two-list exhibition selector. Own work by djultra64."""
import json
import re
import struct
import sys
from pathlib import Path
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from character_formats import Pml, payloads, sha, unpack_zlb
from character_packages import SLOTS, collect_replacements
from selector_roster import INI, DATABASE, additive, inventory

MENU = 'Media/MenuPart/Rui'
SHOTS = ('Serve', 'Forehand', 'Backhand', 'Volley')
CATEGORIES = ('', 'Power', 'Accuracy', 'Angle')
CODES = dict(zip(
    'Argentina Australia Austria Belgium Brazil Cameroon Canada Chile China Colombia CongoDRC '
    'Czech Denmark Ecuador Egypt Estonia Ethiopia Fiji Finland France Germany Greece HongKong '
    'India Indonesia Ireland Israel Italy Jamaica Japan Kazakhstan Kenya Korea Latvia Lebanon '
    'Lithuania Luxembourg Malaysia Mexico Morocco Nepal Netherlands NewZealand Nicaragua Nigeria '
    'Norway Peru Poland Portugal PuertoRico Romania Russia Samoa SaudiArabia Senegal Serbia '
    'Singapore Slovakia Slovenia SouthAfrica Spain Sweden Switzerland Taiwan Thailand Turkey '
    'Ukraine UnitedArabEmirates UnitedKingdom UnitedStates Venezuela Vietnam'.split(),
    'ARG AUS AUT BEL BRA CMR CAN CHI CHN COL COD CZE DEN ECU EGY EST ETH FIJ FIN FRA GER GRE '
    'HKG IND INA IRL ISR ITA JAM JPN KAZ KEN KOR LAT LBN LTU LUX MAS MEX MAR NEP NED NZL NCA NGR '
    'NOR PER POL POR PUR ROU RUS SAM KSA SEN SRB SGP SVK SLO RSA ESP SWE SUI TPE THA TUR UKR UAE '
    'GBR USA VEN VIE'.split(), strict=True))


def strings(blob):
    """Read localized strings, including names referenced by the roster database."""
    start = 1 + 44 * blob[0]
    count, = struct.unpack_from('<I', blob, start)
    if count > len(blob) // 4:
        raise ValueError('Invalid selector text table')
    offsets = struct.unpack_from(f'<{count+1}I', blob, start+4)
    data = blob[start+4*(count+2):]
    if offsets[0] or offsets[-1] != len(data):
        raise ValueError('Invalid selector text offsets')
    result = {}
    for first, end in zip(offsets, offsets[1:]):
        row = data[first:end]
        k = row[0] + 1
        length, = struct.unpack_from('<H', row, k+1)
        if k + 8 + length*2 != len(row):
            raise ValueError('Invalid selector text record')
        result[row[1:k].decode('latin1')] = row[k+3:-5].decode('utf-16le')
    return result


def text(value, size):
    data = ' '.join(value.split()).encode('latin1', 'replace')
    return data[:size-1].ljust(size, b'\0')


def labels(assets):
    keys = ('pselect_ready', 'Stats_mastery', 'Stats_power', 'Stats_precision',
            'Stats_angle', 'skill_serve', 'skill_forehand', 'Stats_backhand', 'skill_volley')
    with ZipFile(assets/MENU/'Base.rui') as archive:
        for locale, specials in [('eng', ('Custom', 'Career', 'Random', 'No imports')),
                                 ('fre', ('Perso', 'Carrière', 'Aléatoire', 'Aucun import')),
                                 ('ger', ('Eigene', 'Karriere', 'Zufall', 'Keine Importe'))]:
            table = strings(archive.read(f'StringTables/{locale}/StringTable.dat'))
            for label in (*specials, *(table[k] for k in keys)):
                yield text(label, 24)


# The first eight women's profiles in the supported database use empty or
# placeholder country fields. Match the original identity only, never a mod.
_COUNTRIES = {'Martina Hingis': 'Switzerland', 'Anna Kournikova': 'Russia',
              'Barbara Schett': 'Austria', 'Daniela Hantuchova': 'Slovakia',
              'Elena Dementieva': 'Russia', 'Amanda Coetzer': 'SouthAfrica',
              'Ashley Harkleroad': 'UnitedStates', 'Meghann Shaughnessy': 'UnitedStates'}


def players(assets, changes, mask):
    def read(path):
        return changes[path] if path in changes else (assets/path).read_bytes()

    database = payloads(read(DATABASE))
    configs = payloads(read(INI))
    for group in ('M', 'W'):
        with ZipFile(assets/MENU/f'ST_Profils_{group}.rui') as archive:
            names = strings(archive.read(f'StringTables/eng/ST_Profils({group}).dat'))
        table = Pml(unpack_zlb(database[f'media/db/players({group.lower()}).pml']))
        yield from profiles(table, names, configs, mask, group == 'W')


def profiles(table, names, configs, mask, women):
    def fields(node):
        return {table.names[k]: value for k, value in node.properties}

    for i in (range(32, 48) if women else range(32)):
        path, ident = SLOTS[i-16 if women else i % 16]
        if 16 <= i < 32:
            if not mask & (1 << (i-16)):
                continue
            path, ident = f'MSPIN{i-15:02}', 200+i-16
        node = table.node(f'TRPlayer/Id={ident}')
        row = fields(node)
        first, last, nation = (names.get(row[k], row[k]) for k in ('Firstname','Lastname','Country'))
        cfg = unpack_zlb(configs[f'media/gamepart/players/{path.lower()}00/player.ini'])
        short = re.search(r'(?im)^LongName\s*=\s*(.+)$', cfg.decode('cp1252'))
        short = short.group(1).strip() if short else f'{first[:1]}. {last}'
        stats = {f['Name']:f['Value'] for f in map(fields,node.children) if 'Value' in f}
        values = bytes(max(0, min(10, int(stats[shot+cat]))) for cat in CATEGORIES for shot in SHOTS)
        country = nation.replace(' ', '')
        full = (first+' '+last).strip()
        if women:
            country = _COUNTRIES.get(full, country)
        yield i, full, short, country, values


def blit(atlas, pixels, width, height, left, top):
    if left + width > 1024 or top + height > 1024 or len(pixels) != width*height*4:
        raise ValueError('Unexpected selector image size')
    for row in range(height):
        dest = (1024*(top+row)+left)*4
        atlas[dest:dest+width*4] = pixels[row*width*4:(row+1)*width*4]


def texture(archive, name, atlas, left, top):
    """Decode the first BC2 mip into the BGRA atlas using only bundled stdlib."""
    raw = archive.read('Textures/'+name+'.xpr')
    if raw[:4] != b'XPR0' or raw[25] != 14:
        raise ValueError('Unexpected selector texture ' + name)
    w, h = 1 << (raw[26] >> 4), 1 << (raw[27] & 15)
    if not 4 <= w <= 512 or not 4 <= h <= 512 or len(raw) < 32+w*h:
        raise ValueError('Bad BC2 dimensions')
    def color(v):
        b,g,r = v & 31, (v>>5)&63, v>>11
        return ((b<<3)|(b>>2), (g<<2)|(g>>4), (r<<3)|(r>>2))
    pixels = bytearray(w*h*4)
    for block, (alpha, c0, c1, bits) in enumerate(struct.iter_unpack('<QHHI', raw[32:32+w*h])):
        y, x = divmod(block,w//4)
        a, b = color(c0), color(c1)
        colors = tuple(bytes(c) for c in (a, b,
            [(2*u+v)//3 for u,v in zip(a,b)], [(u+2*v)//3 for u,v in zip(a,b)]))
        for i in range(16):
            offset = ((4*y+i//4)*w+4*x+i%4)*4
            pixels[offset:offset+3] = colors[(bits>>(i*2))&3]
            pixels[offset+3] = ((alpha>>(i*4))&15)*17
    blit(atlas, pixels, w, h, left, top)


def font(assets, atlas):
    """Keep NovaBlack's original glyph cells, bearings and advances."""
    with ZipFile(assets/MENU/'Base.rui') as archive:
        abc = archive.read('Fonts/NovaBlackSSK_36.abc')
    with ZipFile(assets/MENU/'Base.ruirr') as archive:
        raw = archive.read('Fonts/NovaBlackSSK_36.xpr')
    version, _, w, h, _, ranges = struct.unpack_from('<6I', abc)
    if (version,w,h,raw[25]) != (6,512,1024,6) or len(raw) != 32+4*w*h:
        raise ValueError('Unexpected selector font')
    # Undo the tiled address order of the two 512-square pages.
    spread = [sum(((v >> n) & 1) << (n*2) for n in range(9)) for v in range(w)]
    pixels = memoryview(raw)[32:].cast('I')
    out = bytearray(4*w*h)
    dest = memoryview(out).cast('I')
    for y in range(h):
        offset = (y//w)*w*w + spread[y%w]*2
        for x, u in enumerate(spread):
            dest[y*w+x] = pixels[offset+u]
    blit(atlas, out, w, h, 0, 0)
    glyphs = {}
    pos = 28 + ranges*4
    for i in range(ranges):
        lo, hi = struct.unpack_from('<HH', abc, 24+4*i)
        for c in range(lo,hi+1):
            x, y, right, bottom, bearing, _, advance = struct.unpack_from('<4fhhH',abc,pos)
            pos += 28
            if c < 256:
                glyphs[c] = struct.pack('<HHHhH',round(x*w),round(y*h),round((right-x)*w),bearing,advance)
    return b''.join(glyphs.get(i,glyphs[63]) for i in range(256))


def build_index(assets, changes, mask):
    atlas = bytearray(1024*1024*4)
    metrics = font(assets, atlas)
    with ZipFile(assets/MENU/'MainMenu.ruirr') as ui:
        texture(ui,'PselectBg',atlas,512,0)
        for i, key in enumerate(('Star','PselectXboxIcon','PselectQwikGenIcon')):
            texture(ui,key,atlas,512+i*64,768)
    records = [bytes(125) for _ in range(48)]
    with ZipFile(assets/'Media/PlayerCreatorMenuPart/Rui/Flags.ruirr') as flags:
        for i, full, short, nation, values in players(assets, changes, mask):
            code = CODES.get(nation, '')
            flag = 0
            if code and 'Textures/'+nation+'.xpr' in flags.namelist():
                texture(flags,nation,atlas,512+(i%8)*64,512+(i//8+(i>=32))*64)
                flag = 1
            elif nation == 'Serbia':
                # The original atlas predates the current Serbian tricolour.
                flag = 2
            records[i] = text(full,64)+text(short,40)+text(code,4)+values+bytes([flag])
    return (struct.pack('<II',0x3241534d,mask)+metrics+b''.join(records)+
            b''.join(labels(assets))+bytes(atlas))


def store_lists(assets, packages, output):
    output.mkdir(parents=True, exist_ok=False)
    identity = inventory(packages)
    accepted, _ = collect_replacements(assets, packages)
    changes, mask = additive(assets, accepted)
    data = build_index(assets, changes, mask)
    if identity != inventory(packages):
        raise ValueError('Character packages changed during preparation')
    for name, content in changes.items():
        target = output/'private'/name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(content)
    (output/'lists.bin').write_bytes(data)
    meta = dict(packages=identity, resources={k:sha(b) for k,b in changes.items()},
                mask=mask, lists=sha(data))
    (output/'library.json').write_text(json.dumps(meta, indent=2)+'\n')


def ensure_index(root):
    """Atomic per-roster cache. The launcher only reads a completed directory."""
    import tempfile
    from selector_roster import library_for
    packages = root/'characters'
    base = root/'native-linux/cache/selector-a-v2'
    target = library_for(base, packages)
    if (target/'lists.bin').is_file() and (target/'library.json').is_file():
        return
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=target.parent) as temp:
        prepared = Path(temp)/'prepared'
        store_lists(root/'assets', packages, prepared)
        if library_for(base, packages) != target:
            raise ValueError('Los paquetes cambiaron durante la preparación.')
        try:
            prepared.rename(target)
        except OSError:
            if not (target/'lists.bin').is_file():
                raise
