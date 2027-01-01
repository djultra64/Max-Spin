"""Build one frozen exhibition roster and UI from local data. djultra64."""
from contextlib import contextmanager
from hashlib import sha256
from pathlib import Path
import tempfile

from character_packages import SLOTS, _overlay, collect_replacements, resource_path
from selector_roster import PLAYERS, additive
from selector.lists import build_index
from menu_edges import menu_overlay


def roster(assets, packages, cache):
    import roster_cache
    identity = None
    if cache is not None:
        try:
            identity = roster_cache.fingerprint(assets, packages)
            if identity:
                return roster_cache.read(cache, identity)
        except (ValueError, OSError, TypeError, KeyError, RecursionError, AttributeError):
            pass
    # Use the original disc for package validation, never the UI symlink tree.
    # Keep legacy replacements, then append only explicitly additive players.
    state = {'slots': set(), 'base': {}}
    accepted, hashes = collect_replacements(assets, packages, additions=state)
    changes, mask = additive(assets, accepted, retained=state['base'], slots=state['slots'])
    result = dict(state['base'])
    result.update(changes)
    sources = {}
    aliases = {PLAYERS+f'MSPIN{i:02}{o:02}.wad': PLAYERS+SLOTS[i-1][0]+f'{o:02}.wad'
               for i in state['slots'] for o in (0,1)}
    for name in result:
        original = aliases.get(name, name)
        resource_path(original)
        sources[name] = hashes[original]
    if identity and identity[2] == mask:
        try:
            if identity == roster_cache.fingerprint(assets, packages):
                roster_cache.store(cache, identity, result, sources, mask)
        except (ValueError, OSError, TypeError, KeyError, RecursionError, AttributeError):
            pass
    return result, sources, mask


def prepare(assets, packages, layout, cache=None):
    result, sources, mask = roster(assets, packages, cache)
    index = build_index(assets, result, mask)
    for name, data in menu_overlay(assets, layout).items():
        sources[name] = sha256((assets/name).read_bytes()).digest()
        result[name] = data
    return result, sources, index


@contextmanager
def linux_session(assets, packages, view, temporary_root):
    result, _, index = prepare(assets, packages, view, temporary_root.parent)
    temporary_root.mkdir(mode=0o700, parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='exhibition-', dir=temporary_root) as tmp:
        root = Path(tmp)
        (root/'lists.bin').write_bytes(index)
        target = root/'view'
        target.mkdir(mode=0o700)
        _overlay(view, target, result)
        for name, data in result.items():
            if name.startswith(PLAYERS+'MSPIN'):
                with (target/name).open('xb') as out:
                    out.write(data)
                (target/name).chmod(0o400)
        yield target, root
