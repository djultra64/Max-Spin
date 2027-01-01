"""Menu edge placement. No rendering is performed. Own work by djultra64."""
from io import BytesIO
import os
from pathlib import Path
import struct
import sys
import unittest
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from menu_edges import INTRO, INTRO_MESH, intro_bar, ARCHIVE, BACKGROUNDS, LAYOUT, VENUE, extend_mesh, menu_overlay
from rui_scene_inventory import decode


class EdgePlacement(unittest.TestCase):
    def place(self, scene, name, width):
        mesh = bytearray().join(struct.pack('<8f', x, y, 0, 0, 0, 1, u, v)
            for x, y, u, v in ((-width, -32, 0, 1), (width, -32, 1, 1),
                                (width, 32, 1, 0), (-width, 32, 0, 0)))
        original = bytes(mesh)
        edited = extend_mesh(mesh, 0, scene, name)
        for i in range(0, len(mesh), 32):
            self.assertEqual(mesh[i+4:i+32], original[i+4:i+32])
        self.assertEqual(edited, mesh != original)
        return [v[0] for v in struct.iter_unpack('<8f', mesh)]

    @unittest.skipUnless(os.environ.get('MAXSPIN_TEST_ASSETS'), 'requires local disc')
    def test_intro_strip_keeps_bevel_and_crosses_left_edge(self):
        assets = Path(os.environ['MAXSPIN_TEST_ASSETS'])
        original = (assets/INTRO).read_bytes()
        with ZipFile(BytesIO(original)) as src, ZipFile(BytesIO(intro_bar(assets))) as dst:
            self.assertEqual(src.namelist(),dst.namelist())
            self.assertIsNone(dst.testzip())
            self.assertEqual([k for k in src.namelist() if src.read(k)!=dst.read(k)], [INTRO_MESH])
            a,b = src.read(INTRO_MESH),dst.read(INTRO_MESH)
            start = a.index(b'hud_introbarre_B')+len(b'hud_introbarre_B')+12
            self.assertEqual(a[:start-4],b[:start-4])
            self.assertEqual(a[start+144:],b[start+220:])
            self.assertEqual(a[start+32:start+96],b[start+32:start+96])
            rows = list(struct.iter_unpack('<8f',b[start:start+192]))
            self.assertEqual(struct.unpack_from('<I12H',b,start+192),(24,3,0,1,1,2,3,5,4,0,0,3,5))
            for inside,outside in ((0,4),(3,5)):
                self.assertEqual(rows[inside][1:],rows[outside][1:])
                self.assertLess(3.613+.923*(rows[outside][0]-19.196),-320)
                self.assertAlmostEqual(rows[inside][6],rows[inside][0]/640)
        self.assertEqual(original,(assets/INTRO).read_bytes())

    def test_stripe_mirroring_preserves_inner_edge(self):
        for name in ('Generic_title_underl', 'Generic_title_underl1'):
            self.assertEqual(self.place('title_exhib_sideselect', name, 128),
                             [-160, 128, 128, -160])
        self.assertEqual(self.place('title_custom_roster', 'title_underl', 128),
                         [-128, 168, 168, -128])

    def test_static_venue_and_controller_background_cover_edges(self):
        self.assertEqual(self.place('environmentselect', 'ph_dds', 320), [-325,325,325,-325])
        self.assertEqual(self.place('sideselect', 'bg_assign_pad', 320), [-322,322,322,-322])

    def test_only_recognized_quads_are_changed(self):
        for scene, name in [('stats', 'Generic_title_underl'), ('environmentselect', 'ph_video'),
                            ('title_exhib_settings', 'bg_bottom'), ('newmain', 'clay')]:
            self.assertEqual(self.place(scene, name, 128), [-128,128,128,-128])
        with self.assertRaises(ValueError):
            self.place('sideselect', 'bg_assign_pad', 318)

    @unittest.skipUnless(os.environ.get('MAXSPIN_TEST_ASSETS'), 'requires local disc')
    def test_main_and_settings_movie_preserves_left_edge(self):
        from menu_graphics_scene import find, patch, resource_header
        with ZipFile(Path(os.environ['MAXSPIN_TEST_ASSETS']) / LAYOUT) as z:
            source = [z.read(k) for k in ('Scenes/newmain.sceneData', 'Scenes/newmain.scene',
                                         'Templates/main_optionrules.sceneData')]
        chunks = patch(*source)
        header = Path(__file__).resolve().parents[1] / 'src/menu_graphics_resources.h'
        self.assertEqual(resource_header(chunks), header.read_bytes())
        def edges(raw):
            graph = decode(raw)['SceneData']['Graph']
            parent = find(graph, 'dummy_videopreview2')
            x, = struct.unpack_from('<f', parent['LPM'].encode('latin1'))
            video = find(parent, 'ph_video')
            dx, _, _, width = struct.unpack_from('<4f', video['LPM'].encode('latin1'))
            return x+dx-width/2, x+dx+width/2
        left, right = edges(chunks[0])
        self.assertAlmostEqual(left, edges(source[0])[0])
        self.assertGreater(right, 320)

    @unittest.skipUnless(os.environ.get('MAXSPIN_TEST_ASSETS'), 'requires local disc')
    def test_private_archive_only_changes_known_meshes_and_venue(self):
        assets = Path(os.environ['MAXSPIN_TEST_ASSETS'])
        before = {p: (assets/p).read_bytes() for p in (ARCHIVE, LAYOUT, INTRO)}
        view = menu_overlay(assets)
        for p, blob in view.items():
            self.assertEqual((assets/p).read_bytes(), before[p])
            with ZipFile(BytesIO(before[p])) as src, ZipFile(BytesIO(blob)) as dst:
                self.assertIsNone(dst.testzip())
                self.assertEqual(src.namelist(), dst.namelist())
                changed = {k for k in src.namelist() if src.read(k) != dst.read(k)}
                if p == INTRO:
                    self.assertEqual(changed,{INTRO_MESH})
                elif p == ARCHIVE:
                    self.assertEqual({Path(k).stem for k in changed if k.startswith('Scenes/')},
                                     set(BACKGROUNDS))
                    self.assertTrue(all(k.endswith('.geom') for k in changed))
                else:
                    self.assertEqual(changed, {VENUE})
                    def camera(z):
                        scene = decode(z.read(VENUE))['SceneData']
                        node = scene['Graph']['Children'][2]['Children'][2]['Children'][2]
                        return scene, node.pop('PositioningInfo').encode('latin1')
                    old, a = camera(src)
                    new, b = camera(dst)
                    self.assertEqual(old, new)
                    self.assertEqual(a[4:], b[4:])
                    self.assertEqual(struct.unpack_from('<f', b)[0], 0)
                    self.assertEqual(struct.unpack_from('<2f', b, 12), (640, 350))
