"""Frame-queue build routing and USA executable identity. djultra64."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import unittest

NATIVE = Path(__file__).resolve().parents[1]/'native-linux'
PROFILES = json.loads((NATIVE/'config/frame-queues.json').read_bytes())
IMAGES = json.loads((NATIVE/'config/images.json').read_bytes())


def section_bytes(image, address, length, *, code=True):
    base = struct.unpack_from('<I', image, 0x104)[0]
    count, table = struct.unpack_from('<II', image, 0x11c)
    for index in range(count):
        flags, start, _, offset, size = struct.unpack_from('<5I', image, table-base+index*56)
        if (not code or flags & 4) and start <= address and address+length <= start+size:
            return image[offset+address-start:offset+address-start+length]
    raise AssertionError(f'{address:#x} not in an eligible section')


class FrameQueue(unittest.TestCase):
    def test_complete_profiles(self):
        self.assertEqual(set(IMAGES), set(PROFILES))
        for profile in PROFILES.values():
            self.assertEqual(set(profile), {'handler','output','palette','sites','current','source_sha256'})
            self.assertEqual(len(set(profile['sites'])), 2)
            self.assertRegex(profile['source_sha256'], '^[0-9a-f]{64}$')
            for key in ('handler','output','palette','current'):
                self.assertRegex(profile[key], '^[0-9A-F]{8}$')
                self.assertGreaterEqual(int(profile[key], 16), 0x10000)

    @unittest.skipUnless(shutil.which('cmake'), 'needs CMake')
    def test_build_derives_only_the_known_body_in_a_separate_directory(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root/'cmake').mkdir()
            (root/'config').mkdir()
            shutil.copy2(NATIVE/'cmake/FrameQueue.cmake', root/'cmake')
            original = 'void sub_00010040(void)\n{\n    synthetic_call();\n}\n'
            sample = dict(handler='00010040', current='00102030',
                          source_sha256=hashlib.sha256(original.encode()).hexdigest())
            (root/'config/frame-queues.json').write_text(json.dumps({'probe': sample}))
            unit = root/'recomp_0005.c'
            unit.write_bytes(original.replace('\n','\r\n').encode())
            unrelated = root/'recomp_0006.c'
            unrelated.write_bytes(b'// Functions: 1 (0x00020000 - 0x00020100)\n')
            script = root/'drive.cmake'
            script.write_text('cmake_minimum_required(VERSION 3.25)\n'
                              'include(cmake/FrameQueue.cmake)\n'
                              'file(GLOB generated "recomp_*.c")\n'
                              'topspin_frame_queue(probe generated)\n'
                              'file(WRITE selected.txt "${generated}")\n')

            def run():
                return subprocess.run(['cmake', '-P', script], cwd=root, capture_output=True, text=True)

            ok = run()
            self.assertEqual(ok.returncode, 0, ok.stderr)
            derived = root/'queue/probe'/unit.name
            self.assertEqual([Path(s) for s in (root/'selected.txt').read_text().split(';')],
                             [derived, unrelated])
            self.assertEqual(unit.read_text(), original)
            self.assertIn('if (topspin_complete_frames(0x00102030u)) return;', derived.read_text())
            self.assertIn('synthetic_call();', derived.read_text())
            unit.write_text(original.replace('synthetic_call', 'changed'))
            changed = run()
            self.assertNotEqual(changed.returncode, 0)
            self.assertIn('Unreviewed display queue', changed.stderr)
            unit.unlink()
            self.assertNotEqual(run().returncode, 0)

    @unittest.skipUnless(os.getenv('TOPSPIN_INPUT_ASSETS'), 'requires a private USA copy')
    def test_display_service_identity_and_imports(self):
        hashes = json.loads((NATIVE/'config/original-images.json').read_bytes())
        for name, profile in PROFILES.items():
            with self.subTest(name=name):
                image = (Path(os.environ['TOPSPIN_INPUT_ASSETS'])/IMAGES[name]).read_bytes()
                self.assertEqual(hashlib.sha256(image).hexdigest(), hashes[IMAGES[name]])
                handler = int(profile['handler'], 16)
                setup = section_bytes(image, handler+0xf44, 354)
                irq = struct.unpack_from('<I', setup, 0x9a)[0]
                deferred = struct.unpack_from('<I', setup, 0x0c)[0]
                self.assertEqual((irq,deferred), (handler-0x120,handler+0x890))
                isr = section_bytes(image,irq,279)
                dpc = section_bytes(image,deferred,215)
                tick = section_bytes(image,handler+0xe0,266)
                # The display arm of the software request has one relocated
                # switch table. Verify both the table address and slot 1.
                submit = handler + 0x3e0
                request = section_bytes(image, submit, 0x13b)
                table = struct.unpack_from('<I', request, 0x24)[0]
                self.assertEqual(table, submit + 0x234)
                self.assertEqual(section_bytes(image, table, 4),
                                 struct.pack('<I', submit + 0x28))
                self.assertEqual(hashlib.sha256(request[:0x24]+request[0x28:]).hexdigest(),
                                 '27bbfa0c9e9af31bdd0a6cd950fc3b136cdffcd226b03cd5a7e9781576cfdd29')
                # Exclude only the two picture references, address setup helper
                # and imported function addresses. Verify them independently.
                body = isr[:0xdd]+isr[0xe1:0xe2]+isr[0xe6:0xea]+isr[0xee:0x105]+isr[0x109:]
                self.assertEqual(hashlib.sha256(body).hexdigest(),
                                 '79fdbc7f0cc51f85c173a59411476d85035d975354b9ad66e51aa8ac401e926e')
                self.assertEqual(hashlib.sha256(dpc).hexdigest(),
                                 '9f27f4ef29c5f4ec83acf3faac19b7bc86e10f820bea820adc119350786a6701')
                self.assertEqual(hashlib.sha256(tick[:0xca]+tick[0xce:]).hexdigest(),
                                 '7a600cfed37b259d395aa4de18a942267b768ae7bdf6eb14a478fe8bb47700ad')
                for pos in (0xdd,0xe2):
                    self.assertEqual(struct.unpack_from('<I',isr,pos)[0], int(profile['current'],16))
                self.assertEqual(irq+0xee+struct.unpack_from('<i',isr,0xea)[0],int(profile['output'],16))
                for code,offset,ordinal in ((isr,0x105,119),(tick,0xca,145)):
                    address = struct.unpack_from('<I',code,offset)[0]
                    self.assertEqual(section_bytes(image,address,4,code=False),
                                     struct.pack('<I',0x80000000|ordinal))

    @unittest.skipUnless(os.getenv('TOPSPIN_INPUT_ASSETS'), 'requires a private USA copy')
    def test_two_verified_calls_and_fields_per_image(self):
        hashes = json.loads((NATIVE/'config/original-images.json').read_bytes())
        for name, profile in PROFILES.items():
            with self.subTest(name=name):
                image = (Path(os.environ['TOPSPIN_INPUT_ASSETS'])/IMAGES[name]).read_bytes()
                self.assertEqual(hashlib.sha256(image).hexdigest(), hashes[IMAGES[name]])
                handler = int(profile['handler'], 16)
                body = section_bytes(image, handler, 210)
                # Only the output pointer and two relative displacements vary.
                normalized = body[:86] + body[90:91] + body[95:131] + body[135:]
                self.assertEqual(hashlib.sha256(normalized).hexdigest(),
                                 '540d5c39a5387e42abe636e76f1e1a985ebca60bc1eaf0174310ec6138a26ba3')
                self.assertEqual(struct.unpack_from('<I', body, 86)[0], int(profile['current'], 16))
                for key, offset, size, digest in (
                    ('output', 91, 130, '0850145ff55d247ea9abcd596e8707b32ece5bf0b496660d6d9e9fd37f180eff'),
                    ('palette', 131, 89, '5b0bfe2cc8a72d5b31db842e1501760f1882ccc6494c84cd275b07165f618835'),
                ):
                    address = handler + offset + 4 + struct.unpack_from('<i', body, offset)[0]
                    self.assertEqual(address, int(profile[key],16))
                    self.assertEqual(hashlib.sha256(section_bytes(image, address, size)).hexdigest(), digest)
                for site in profile['sites']:
                    ip = int(site, 16)
                    call = section_bytes(image, ip-5, 5)
                    self.assertEqual(call[0], 0xe8)
                    self.assertEqual(ip + struct.unpack_from('<i', call, 1)[0], handler)
