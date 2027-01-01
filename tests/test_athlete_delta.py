"""CPU-only contract tests. No copyrighted fixtures. Own work by djultra64."""
from hashlib import sha256
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
import zlib

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'native-linux/tools'))
import athlete_delta as delta
import roster_cache
import local_meshes


class DeltaTests(unittest.TestCase):
    def test_span_copy_add_insert_and_disc_reference(self):
        donor = b'local-texture'
        spans = (delta.SPAN.pack(1,3)+b'\x00\x01\xff'+delta.SPAN.pack(-1,1)+b'!'+
                 delta.SPAN.pack(-2,len(donor))+sha256(donor).digest())
        result = b'bdc!'+donor
        self.assertEqual(delta.apply(b'abcde', zlib.compress(spans), len(result),
                                     {sha256(donor).hexdigest():donor}), result)
        difference = delta.SPAN.pack(-3,len(donor))+sha256(donor).digest()+bytes([1])*len(donor)
        self.assertEqual(delta.apply(b'', zlib.compress(difference), len(donor),
                                     {sha256(donor).hexdigest():donor}),bytes(v+1 for v in donor))
        with self.assertRaises(ValueError):
            delta.apply(b'abcde',zlib.compress(spans),len(result))

    def test_local_mesh_relocation_is_bounded_and_requires_a_known_donor(self):
        source = b'prefix-face-vertices'
        key = sha256(source).digest()
        def patch(at, edits):
            return zlib.compress(delta.SPAN.pack(-4, 4) + key + struct.pack('<I', at) + edits)
        blob = patch(7, bytes((1, 0, 0, 255)))
        known = {key.hex():source}
        self.assertEqual(delta.apply(b'', blob, 4, meshes=known), b'gacd')
        for raw, pool in ((blob, None), (blob, {}), (patch(len(source)-3, bytes(4)), known),
                          (patch(0, bytes(3)), known), (patch(0xffffffff, bytes(4)), known)):
            with self.assertRaises(ValueError):
                delta.apply(b'', raw, 4, meshes=pool)

    def test_catalog_verifies_archive_and_member_and_rejects_unknown_keys(self):
        archive, mesh = b'archive', b'local-geometry'
        digest = sha256(mesh).hexdigest()
        known = {'Wads/part.wad':dict(sha256=sha256(archive).hexdigest(), models={digest:'p.ooo'})}
        with patch.object(local_meshes, 'catalog', return_value=known), \
             patch('character_packages._read_package', return_value=archive) as read, \
             patch.object(local_meshes, 'payloads', return_value={'p.ooo':b'zlb'}), \
             patch.object(local_meshes, 'unpack_zlb', return_value=mesh) as decode:
            pool = local_meshes.LocalMeshes(Path('disc'))
            with self.assertRaises(ValueError):
                pool.get('not-a-member')
            read.assert_not_called()
            self.assertEqual(pool.get(digest), mesh)
            self.assertEqual(pool.get(digest), mesh)
            read.assert_called_once()
            decode.return_value = b'wrong-geometry'
            with self.assertRaisesRegex(ValueError, 'Incorrect creator'):
                local_meshes.LocalMeshes(Path('disc')).get(digest)
            read.return_value = b'wrong-disc'
            with self.assertRaisesRegex(ValueError, 'archive differs'):
                local_meshes.LocalMeshes(Path('disc')).get(digest)

    def test_invalid_deltas_fail_closed(self):
        valid = zlib.compress(delta.SPAN.pack(0,1)+b'\0')
        for patch, size in [(b'',1),(valid,0),(valid,delta.LIMIT+1),(valid+b'x',1),
                            (valid[:-1],1),(valid,2),(zlib.compress(b'x'),1)]:
            with self.assertRaises(ValueError):
                delta.apply(b'x',patch,size)
        for offset, size in [(1,1),(-3,1),(0,0),(-1,2),(0,2**32-1)]:
            with self.assertRaises(ValueError):
                delta.apply(b'x', zlib.compress(delta.SPAN.pack(offset,size)+b'x'),1)

    def test_snapshot_cannot_select_paths_and_detects_changes(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            key = sha256(b'my-roster').digest()
            sources = {'Media/Wads/Db.wad':sha256(b'original').digest()}
            result = {'Media/Wads/Db.wad':b'private'}
            identity = key, sources, 1
            roster_cache.store(root,identity,result,sources,1)
            self.assertEqual(roster_cache.read(root,identity),(result,sources,1))
            with self.assertRaises(ValueError):
                roster_cache.read(root,(sha256(b'other').digest(),sources,1))
            p = root/roster_cache.LEAF
            for content in (b'',p.read_bytes()[:-1],key+struct.pack('<I',2**32-1)):
                p.write_bytes(content)
                with self.assertRaises(ValueError):
                    roster_cache.read(root,identity)
            p.unlink()
            roster_cache.store(root,identity,result,sources,0)
            self.assertFalse(p.exists())


if __name__ == '__main__':
    unittest.main()
