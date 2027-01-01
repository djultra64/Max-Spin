"""Resolve texture fingerprints only against the installed USA disc. djultra64."""
from hashlib import sha256
import json
from pathlib import Path

from character_formats import payloads, unpack_zlb

CONFIG = Path(__file__).resolve().parents[1]/'config/athlete-textures.json'


def catalog():
    return json.loads(CONFIG.read_bytes())


class LocalTextures:
    def __init__(self, assets):
        self.assets = assets
        self.files = catalog()
        self.values = {}
        self.bases = {k:v for file in self.files.values() for k,v in file.get('bases',{}).items()}
        self.paths = {digest:name for name, item in self.files.items() for digest in item['textures']}

    def get(self, digest):
        from character_packages import _read_package, MAX_FILE
        if digest not in self.paths:
            raise ValueError('Unknown local texture')
        if digest not in self.values:
            name = self.paths[digest]
            item = self.files[name]
            data = _read_package(self.assets, 'Media/'+name, MAX_FILE)
            if sha256(data).hexdigest() != item['sha256']:
                raise ValueError('Local texture source differs from supported disc')
            members = payloads(data) if name.endswith('.wad') else {}
            decoded = {}
            for key, (member, offset, size) in item['textures'].items():
                if member not in decoded:
                    decoded[member] = unpack_zlb(members[member]) if member else data
                texture = decoded[member][offset:offset+size]
                if len(texture) != size or sha256(texture).hexdigest() != key:
                    raise ValueError('Bad local texture member')
                self.values[key] = texture
        return self.values[digest]
