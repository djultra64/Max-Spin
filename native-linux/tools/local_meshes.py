"""Resolve creator parts from the player's authenticated disc. djultra64."""
from hashlib import sha256
import json
from pathlib import Path

from character_formats import payloads, unpack_zlb

CONFIG = Path(__file__).resolve().parents[1]/'config/athlete-meshes.json'


def catalog():
    return json.loads(CONFIG.read_bytes())


class LocalMeshes:
    """Only hashes can come from a patch. The installation determines all paths."""
    def __init__(self, assets):
        self.assets = assets
        self.files = catalog()
        self.paths = {digest: name for name, info in self.files.items()
                      for digest in info['models']}
        self.values = {}

    def get(self, digest):
        from character_packages import _read_package, MAX_FILE
        if digest not in self.paths:
            raise ValueError('Unknown creator mesh')
        if digest not in self.values:
            name = self.paths[digest]
            info = self.files[name]
            raw = _read_package(self.assets, 'Media/'+name, MAX_FILE)
            if sha256(raw).hexdigest() != info['sha256']:
                raise ValueError('Creator archive differs from supported disc')
            members = payloads(raw)
            checked = {}
            for key, member in info['models'].items():
                body = unpack_zlb(members[member])
                if sha256(body).hexdigest() != key:
                    raise ValueError('Incorrect creator mesh')
                checked[key] = body
            self.values.update(checked)
        return self.values[digest]
