"""Transient panel lifetime in a locally prepared Menu. Own work: djultra64."""
import copy
import os
from pathlib import Path
import struct
import sys
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'native-linux/tools'))
try:
    import menu_graphics_scene as graphics
    from rui_scene_inventory import decode
finally:
    sys.path.pop(0)

ENTRIES = ('Init', 'InitFromSubMenu', 'Init_FromLive', 'Init_FromPC')
HIDE_LIST = 'OnShowLoadSaveCareer, reverse, instant'


def commands(phases):
    return [cmd for i in sorted(phases) for _, cmd in sorted(phases[i].items())]


class MenuPanelLifetime(unittest.TestCase):
    def test_each_entry_clears_only_the_two_transient_panels_before_focus(self):
        phases = {1: {1: 'InputDelayOn()', 2: "CheckRemovedControllers('enable')"},
                  2: {1: 'career_on', 2: 'optionsrules_off'},
                  3: {1: "SetActiveControl('CareerMode')"}}
        actions = {k: copy.deepcopy(phases) for k in ENTRIES}
        actions['LaunchContinueCareer'] = {1: {1: 'this.ContinueCareer()'}}
        expected = commands(phases)
        graphics.reset_menu_panels(actions)
        for key in ENTRIES:
            with self.subTest(key=key):
                row = commands(actions[key])
                self.assertEqual(row.count(HIDE_LIST), 1)
                self.assertEqual(row.count('graphicsrules_off'), 1)
                self.assertLess(row.index(HIDE_LIST), row.index(expected[-1]))
                self.assertEqual([s for s in row if s not in (HIDE_LIST, 'graphicsrules_off')], expected)
        self.assertEqual(commands(actions['LaunchContinueCareer']), ['this.ContinueCareer()'])

    def test_missing_reset_boundary_is_rejected(self):
        actions = {name: {1: {1: 'InputDelayOn()'}} for name in ENTRIES}
        with self.assertRaises(ValueError):
            graphics.reset_menu_panels(actions)

    @unittest.skipUnless(os.getenv('TOPSPIN_INPUT_ASSETS'), 'requires a private USA disc')
    def test_career_list_and_return_from_all_four_entry_points(self):
        package = Path(os.environ['TOPSPIN_INPUT_ASSETS']) / 'Media/MenuPart/Rui/MainMenu.rui'
        if not package.is_file():
            self.skipTest('requires the private USA menu package')
        with zipfile.ZipFile(package) as archive:
            original = tuple(archive.read(path) for path in (
                'Scenes/newmain.sceneData', 'Scenes/newmain.scene',
                'Templates/main_optionrules.sceneData'))
        prepared = graphics.patch(*original)
        old = decode(original[0])['SceneData']
        menu = decode(prepared[0])['SceneData']
        self.assertEqual(menu['Graph']['Children'][2]['Children'][19]['Name'], 'LoadSaveCareer')
        self.assertEqual(menu['Graph']['Children'][2]['Children'][20],
                         old['Graph']['Children'][2]['Children'][20])
        for key in ('LaunchContinueCareer', 'HideCareerList', 'LoadSelectedCareer',
                    'SaveOptions(save)', 'AskSaveOptions', 'ShowCareersList(selected)'):
            self.assertEqual(old['Actions'][key], menu['Actions'][key])
        animation = menu['AnimationData']
        clips = graphics.animation_records(animation['ClipsKeyframeData'].encode('latin1'))
        writers = [v for v in animation['ClipsInfo'].values()
                   if any(animation['OrderedNames'][node+1] == 'LoadSaveCareer'
                          for _, node in clips[int(v['SourceClip'])][1])]
        self.assertEqual([v['Name'] for v in writers], ['OnShowLoadSaveCareer'])
        clip, ((offset, _),) = clips[int(writers[0]['SourceClip'])]
        # Resolve both endpoints from the actual visibility and opacity curves.
        channels = {}
        at = offset + 12
        for _ in range(struct.unpack_from('<I', clip, offset+8)[0]):
            kind, size = struct.unpack_from('<II', clip, at)
            at += 8
            channels[kind] = [v for _, v in struct.iter_unpack('<ff', clip[at:at+8*size])]
            at += 8*size
        self.assertEqual(channels, {9: [0.0, 1.0], 10: [0.0, 1.0]})
        for entry in ENTRIES:
            with self.subTest(entry=entry):
                row = commands(menu['Actions'][entry])
                # Entering with a previously opened list must reset to frame zero,
                # independent of any pending release or reverse animation.
                self.assertEqual(row.count(HIDE_LIST), 1)
                self.assertIn('graphicsrules_off', row)
                self.assertIn(HIDE_LIST, menu['Actions'][entry][1].values())
        self.assertEqual(graphics.resource_header(prepared),
                         (ROOT/'native-linux/src/menu_graphics_resources.h').read_bytes())


if __name__ == '__main__':
    unittest.main()
