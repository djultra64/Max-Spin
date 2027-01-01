"""Pack a local GPU-authored exhibition library. Own work by djultra64."""
import argparse
import json
import struct
import sys
from pathlib import Path
from zipfile import ZipFile
from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from character_formats import sha
from character_packages import collect_replacements
from selector_roster import additive, inventory


def icon(archive, name):
    raw = archive.read('Textures/'+name+'.xpr')
    if raw[:4]!=b'XPR0' or raw[25]!=14:
        raise ValueError('unexpected original UI texture')
    size = (1<<(raw[26]>>4),1<<(raw[27]&15))
    return Image.frombytes('RGBA',size,raw[32:],'bcn',(2,'DXT3'))


def atlas(assets, players, font):
    sheet = Image.new('RGBA',(2048,1024))
    with ZipFile(assets/'Media/MenuPart/Rui/MainMenu.ruirr') as z:
        sheet.paste(icon(z,'PselectBg'),(0,0))
        sheet.paste(icon(z,'PselectXboxIcon').resize((128,128)),(512,0))
        sheet.paste(icon(z,'PselectQwikGenIcon').resize((128,128)),(640,0))
    def label(x,y,s,w=256,h=56,size=39):
        draw=ImageDraw.Draw(sheet)
        face = ImageFont.truetype(str(font),size)
        while draw.textlength(s,font=face)>w-14:
            size-=1
            if size<10: raise ValueError('label too wide')
            face = ImageFont.truetype(str(font),size)
        draw.text((x+w//2,y+h//2-2),s,font=face,anchor='mm',fill='white',
                  stroke_width=4,stroke_fill=(15,9,12,250))
    for i,text in {**players,32:'Custom',33:'Career',34:'Random',35:'1P',36:'COM',
                   37:'2P',38:'READY',39:'Import',40:'No players',41:'‹',42:'›'}.items():
        label(i%4*256+1024,i//4*60,text,size=48 if i>=35 else 39)
    pen=ImageDraw.Draw(sheet)
    for i in range(3):
        x=512+i*128
        pen.ellipse((x+32,161,x+88,227),fill='#0b0c12')
        pen.polygon([(x+42,210),(x+41,224),(x+11,244),(x+4,253),(x+115,253),
                     (x+107,244),(x+78,224),(x+77,210)], fill='#0b0c12')
    pen.text((594,215),'+',font=ImageFont.truetype(str(font),92),anchor='mm',
             fill='white',stroke_width=4,stroke_fill='black')
    sheet.alpha_composite(sheet.crop((512,0,640,128)).resize((93,93)),(675,161))
    sheet.alpha_composite(sheet.crop((640,0,768,128)).resize((106,106)),(802,154))
    return sheet


def store_library(assets, packages, output, png, font):
    output.mkdir(parents=True,exist_ok=True)
    identity = inventory(packages)
    accepted,_ = collect_replacements(assets,packages)
    data,mask = additive(assets,accepted)
    if inventory(packages)!=identity:
        raise ValueError('package changed during preparation')
    players = {int(k):name for k,name in (l.split(' ',1) for l in
               (png/'roster.txt').read_text().splitlines())}
    if set(players)!=set(range(16))|{i+16 for i in range(16) if mask & (1<<i)}:
        raise ValueError('pose library and roster disagree')
    for name,content in data.items():
        p=output/'private'/name
        p.parent.mkdir(parents=True,exist_ok=True)
        p.write_bytes(content)
    with (output/'cards.bin').open('wb') as out:
        out.write(struct.pack('<4I',0x3142534d,mask,12,512))
        out.write(atlas(assets,players,font).tobytes('raw','BGRA'))
        for i in sorted(players):
            for j in range(12):
                im=Image.open(png/f'{i:02}-{j:02}.png')
                if im.mode!='RGBA' or im.size!=(512,512):
                    raise ValueError('invalid rendered pose')
                out.write(im.tobytes('raw','BGRA'))
    (output/'library.json').write_text(json.dumps(dict(packages=identity,
        resources={k:sha(b) for k,b in data.items()},mask=mask),indent=2)+'\n')


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    for option in ('assets','packages','output','png','font'):
        parser.add_argument('--'+option,type=Path,required=True)
    args=parser.parse_args()
    store_library(**vars(args))
