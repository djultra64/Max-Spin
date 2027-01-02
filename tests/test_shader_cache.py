"""Installation-time vertex programs. Synthetic data unless explicitly supplied."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from portable import shader_cache as cache

PLATFORM = 'windows' if os.name == 'nt' else 'linux'
SYNTHETIC = struct.pack('<8I', 0, 1 << 21 | 27, 2 << 26, 0xf800,
                         0, 1 << 21 | 3 << 9 | 27, 2 << 26, 0xf819)
BLOCK = struct.pack('<HH', 0x2078, 2) + SYNTHETIC
# The same program reading another input register in its second instruction.
OTHER = SYNTHETIC[:20] + struct.pack('<I', 1 << 21 | 5 << 9 | 27) + SYNTHETIC[24:]


def xbe(sections):
    """A minimal synthetic XBE: only the header fields used to find sections."""
    base, table = 0x10000, 0x180
    names = table + 0x38 * len(sections)
    header, body = bytearray(0x1000), bytearray()
    header[:4] = b'XBEH'
    struct.pack_into('<I', header, 0x104, base)
    struct.pack_into('<II', header, 0x11C, len(sections), base + table)
    for i, (name, data) in enumerate(sections.items()):
        raw = len(header) + len(body)
        struct.pack_into('<6I', header, table + 0x38 * i, 4, base + raw, len(data), raw, len(data), base + names)
        header[names:names + len(name) + 1] = name.encode() + b'\0'
        names += len(name) + 1
        body += data + bytes(-len(data) % 16)
    return bytes(header + body)


def builder(program=SYNTHETIC, skip=None, before_header=b'', header=None):
    """Synthetic x86 shaped like a function that assembles a program on its stack."""
    words = struct.unpack('<%dI' % (len(program) // 4), program)
    code = bytearray(b'\x81\xec\x00\x02\0\0'               # sub esp, 0x200
                     b'\x56\x57\x33\xf6\x8b\xfe'            # push esi, edi; xor esi, esi; mov edi, esi
                     b'\x68\x01\0\0\0\xe8\0\0\0\0'          # unrelated call with one argument
                     b'\x83\x3d\0\0\0\0\0\x0f\x85\0\0\0\0'  # cmp dword [0], 0; jne
                     b'\x89\x47\x08')                       # mov [edi+8], eax: not the stack
    shift = 0
    for i, word in enumerate(words):
        if i == 4:
            code += b'\x68\x05\0\0\0'                      # push 5: later offsets move by 4
            shift = 4
        if i == 6:
            code += b'\x83\xec\x04'                        # sub esp, 4: and by 4 more
            shift = 8
        if i == skip:
            continue
        offset = 0x20 + 4 * i + shift
        if i == 1:                                         # mov eax, imm32; mov [esp+d8], eax
            code += b'\xb8' + struct.pack('<I', word) + b'\x89\x44\x24' + bytes([offset])
        elif i == 3:                                       # mov dword [esp+d32], imm32
            code += b'\xc7\x84\x24' + struct.pack('<II', offset, word)
        elif word:                                         # mov dword [esp+d8], imm32
            code += b'\xc7\x44\x24' + bytes([offset]) + struct.pack('<I', word)
        elif i:                                            # mov [esp+d32], esi
            code += b'\x89\xb4\x24' + struct.pack('<I', offset)
        else:                                              # mov [esp+d8], esi
            code += b'\x89\x74\x24' + bytes([offset])
    code += before_header
    code += header or b'\xc7\x44\x24' + bytes([0x1c + shift]) + struct.pack('<HH', 0x2078, len(program) // 16)
    code += b'\x8d\x44\x24' + bytes([0x1c + shift]) + b'\x50\xe8\0\0\0\0\xc2\x04\0'  # lea; push; call; ret 4
    return b'\xcc' * 16 + bytes(code)


class ShaderSetup(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name) / 'Test instalación \u6771\u4eac\U0001f3be'
        self.assets = self.root / 'assets'
        self.shaders = self.root / 'Cache/Shaders'
        self.helper = self.root / cache.helper_name(PLATFORM)
        for folder in (self.assets, self.shaders, self.helper.parent, self.root/'native-linux/config'):
            folder.mkdir(exist_ok=True, parents=True)
        self.fake = b'synthetic'
        self.helper.write_bytes(self.fake)
        self.files = {cache.helper_name(PLATFORM): hashlib.sha256(self.fake).hexdigest()}
        self.game = self.assets / 'TOPSPIN(GAME).XBE'
        self.set_image(BLOCK)

    def set_image(self, image):
        self.game.write_bytes(image)
        config = {'TopSpin(Game).xbe': hashlib.sha256(image).hexdigest()}
        (self.root/'native-linux/config/original-images.json').write_text(json.dumps(config))

    def prepare(self, *args):
        return cache.prepare(self.root, PLATFORM, self.files, self.assets, self.shaders, *args)

    @patch.dict(os.environ, MAXSPIN_VK_MATCH='1')
    @patch('subprocess.run')
    def test_match_index_published_only_after_complete_preparation(self, run):
        index = self.shaders / 'match-programs.bin'
        run.return_value = subprocess.CompletedProcess([], 0, stdout=b'compiled=0 reused=0 skipped=1')
        self.assertEqual(self.prepare(), (0, 0, 1))
        self.assertFalse(index.exists())
        run.return_value = subprocess.CompletedProcess([], 0, stdout=b'compiled=1 reused=0 skipped=0')
        self.assertEqual(self.prepare(), (1, 0, 0))
        expected = struct.pack('<8sII', b'MSPROG01', 1, 2) + SYNTHETIC
        self.assertEqual(index.read_bytes(), expected)
        self.assertEqual(run.call_args.args[0], [str(self.helper), '--prepare-match'])
        self.set_image(BLOCK * 2)
        run.return_value = subprocess.CompletedProcess([], 1, stdout=b'')
        self.assertIsNone(self.prepare())
        self.assertEqual(index.read_bytes(), expected)

    def test_filters_and_deduplicates_by_exact_instructions(self):
        self.assertEqual(cache.programs(BLOCK * 3), [SYNTHETIC])
        for bad in (b'X'+BLOCK, BLOCK[:-1], BLOCK[:2]+b'\x89\x00'+BLOCK[4:],
                    BLOCK[:2]+b'\x00\x00'+BLOCK[4:], b'\x79'+BLOCK[1:],
                    BLOCK[:4]+b'\1'+BLOCK[5:], BLOCK[:16]+b'\1'+BLOCK[17:],
                    BLOCK[:32]+b'\x18'+BLOCK[33:]):
            with self.subTest(case=bad):
                self.assertEqual(cache.programs(bad), [])

    def test_header_less_library_arrays_are_read_from_the_d3d_section(self):
        arrays = bytes(48) + SYNTHETIC + OTHER + b'\xff' * 16
        self.assertEqual(cache.programs(xbe({'D3D': arrays})), [SYNTHETIC, OTHER])
        self.assertEqual(cache.programs(xbe({'.rdata': arrays})), [])
        self.assertEqual(cache.programs(xbe({'.data': BLOCK, 'D3D': arrays})), [SYNTHETIC, OTHER])

    def test_library_arrays_must_decode_as_position_writing_programs(self):
        def word(index, value, program=SYNTHETIC):
            return program[:4 * index] + struct.pack('<I', value) + program[4 * index + 4:]
        cases = {
            'no FINAL': word(7, 0xf818),
            'word zero used': word(0, 1),
            'unknown MAC opcode': word(1, 14 << 21 | 27),
            'operand without source': word(2, 0),
            'constant operand out of range': word(2, 3 << 26, word(1, 1 << 21 | 192 << 13 | 27)),
            'output register out of range': word(7, 0xf801 | 13 << 3),
            'constant write out of range': word(7, 0xf001 | 200 << 3),
            'position never written': word(3, 0xf818),
            'single instruction': struct.pack('<4I', 0, 1 << 21 | 27, 2 << 26, 0xf801),
        }
        for label, case in cases.items():
            with self.subTest(label):
                self.assertEqual(cache.programs(xbe({'D3D': bytes(48) + case + b'\xff' * 16})), [])

    def test_programs_assembled_from_immediates_are_recovered_from_code(self):
        self.assertEqual(cache.programs(xbe({'.text': builder()})), [SYNTHETIC])
        self.assertEqual(cache.programs(xbe({'.data': BLOCK, '.text': builder(OTHER)})), [SYNTHETIC, OTHER])
        self.assertEqual(cache.programs(xbe({'.rdata': builder()})), [])

    def test_library_rejects_incomplete_or_ambiguous_sections(self):
        for field, value in ((0x11c, 0xffffffff), (0x120, 0xffff),
                             (0x180+0x10, len(SYNTHETIC)+1), (0x180+0x14, 0xffff)):
            image = bytearray(xbe({'D3D': SYNTHETIC}))
            struct.pack_into('<I', image, field, value)
            with self.subTest(field=field):
                self.assertEqual(cache.programs(bytes(image)), [])
        duplicate = xbe({'ZZZ': bytes(32), 'D3D': SYNTHETIC}).replace(b'ZZZ', b'D3D')
        self.assertEqual(cache.programs(duplicate), [])

    def test_assembly_must_finish_within_the_setup_scan_window(self):
        code = builder().replace(b'\x50\xe8', b'\x50' * 8192 + b'\xe8')
        self.assertEqual(cache.programs(xbe({'.text': code})), [])

    def test_code_that_cannot_be_followed_exactly_yields_nothing(self):
        cases = {
            'a word never stored': builder(skip=5),
            'unknown instruction': builder(before_header=b'\x0f\xaf\xc0'),        # imul eax, eax
            'call before the header': builder(before_header=b'\xe8\0\0\0\0'),
            'indexed stack store': builder(before_header=b'\x89\x44\x84\x20'),    # mov [esp+eax*4+32], eax
            'stack realigned': builder(before_header=b'\x83\xe4\xf0'),            # and esp, -16
            'xor of two registers': builder(before_header=b'\x33\xc6'),           # xor eax, esi
            'header not stored on the stack': builder(header=b'\xb8' + struct.pack('<HH', 0x2078, 2)),
            'no call receives it': builder().replace(b'\x50\xe8\0\0\0\0\xc2', b'\x50\xc2'),
            'not a usable program': builder(SYNTHETIC[:-4] + struct.pack('<I', 0xf818)),  # no FINAL
            'register lost across a call': builder().replace(b'\x33\xf6', b'\x33\xf6\x33\xd2')  # xor edx, edx
                                                    .replace(b'\x89\xb4\x24', b'\x89\x94\x24'),  # store edx
        }
        for label, code in cases.items():
            with self.subTest(label):
                self.assertEqual(cache.programs(xbe({'.text': code})), [])

    def test_damaged_section_table_still_allows_header_programs(self):
        self.assertEqual(cache.programs(b'XBEH' + BLOCK), [SYNTHETIC])

    @patch('subprocess.run')
    def test_unlisted_helper_changed_helper_and_changed_image_are_never_executed(self, run):
        self.helper.write_bytes(b'changed')
        self.assertIsNone(self.prepare())
        self.helper.write_bytes(self.fake)
        self.game.write_bytes(BLOCK * 2)
        self.assertIsNone(self.prepare())
        self.game.write_bytes(BLOCK)
        self.files.clear()
        self.assertIsNone(self.prepare())
        run.assert_not_called()

    @patch('subprocess.run')
    def test_cancellation_stops_before_work(self, run):
        with self.assertRaises(InterruptedError):
            self.prepare(None, lambda: True)
        run.assert_not_called()

    @patch('subprocess.run')
    def test_failure_can_fall_back_to_runtime_translation(self, run):
        for error in (PermissionError(), subprocess.TimeoutExpired('synthetic', 1)):
            run.side_effect = error
            self.assertIsNone(self.prepare())
        run.side_effect = None
        run.return_value = subprocess.CompletedProcess([], 3, stdout=b'', stderr=b'')
        self.assertIsNone(self.prepare())

    @patch('subprocess.run')
    def test_binary_input_progress_and_private_working_directory(self, run):
        run.return_value = subprocess.CompletedProcess([], 0, stdout=b'compiled=1 reused=0 skipped=0\n')
        updates = []
        self.assertEqual(self.prepare(lambda *args: updates.append(args)), (1, 0, 0))
        self.assertEqual(updates[-1], (1, 1))
        self.assertEqual(run.call_args.kwargs['input'], struct.pack('<8sII',b'MSVSH001',1,2)+SYNTHETIC)
        self.assertEqual(run.call_args.kwargs['cwd'], self.shaders)
        self.assertEqual(run.call_args.args[0], [str(self.helper), '--prepare-match'])
        self.assertTrue((self.shaders/'match-programs.bin').is_file())
        self.assertEqual(list(self.assets.iterdir()), [self.game])

    @patch.dict(os.environ, MAXSPIN_VK_MATCH='0')
    @patch('subprocess.run')
    def test_compatibility_mode_does_not_seed_match_cache(self, run):
        run.return_value = subprocess.CompletedProcess([], 0, stdout=b'compiled=1 reused=0 skipped=0')
        self.assertEqual(self.prepare(), (1, 0, 0))
        self.assertEqual(run.call_args.args[0][-1], '--prepare-vertices')
        self.assertFalse((self.shaders/'match-programs.bin').exists())

    @patch.dict(os.environ, MAXSPIN_VK_MATCH='auto', MAXSPIN_VK_PREWARM='1')
    @patch.object(cache, 'programs', return_value=[SYNTHETIC]*517)
    @patch('subprocess.run')
    def test_full_catalogue_precedes_court_preparation(self, run, programs):
        def compile_batch(args, **kwargs):
            count = struct.unpack_from('<I', kwargs['input'], 8)[0]
            if args[-1] == '--prepare-court':
                self.assertEqual(count, 517)
                self.assertTrue((self.shaders/'match-programs.bin').exists())
                stdout = b'materials=25 compiled=25 pipelines=77'
            else:
                self.assertEqual(args[-1], '--prepare-match')
                stdout = f'compiled={count} reused=0 skipped=0'.encode()
            return subprocess.CompletedProcess(args, 0, stdout=stdout)
        run.side_effect = compile_batch
        self.assertEqual(self.prepare(), (517, 0, 0))
        self.assertEqual(run.call_args.args[0][-1], '--prepare-court')
        self.assertEqual(sum(c.args[0][-1] == '--prepare-court' for c in run.call_args_list), 1)

    @patch.dict(os.environ, MAXSPIN_VK_MATCH='auto', MAXSPIN_VK_PREWARM='1')
    @patch.object(cache, 'prepare', return_value=(0, 517, 0))
    @patch('subprocess.run')
    def test_install_warms_only_verified_game_without_opening_a_session(self, run, prepare):
        def install(cancelled=None):
            return cache.prepare_install(self.root, PLATFORM, self.files, self.assets, self.shaders,
                                         cancelled=cancelled)
        relative = 'topspin_game.exe' if PLATFORM == 'windows' else 'bin/topspin_game'
        game = self.root/relative
        game.write_bytes(self.fake)
        (self.shaders/'match-pipelines.bin').write_bytes(b'local')
        install()
        self.files[relative] = '0'*64
        install()
        self.files[relative] = hashlib.sha256(self.fake).hexdigest()
        with self.assertRaises(InterruptedError):
            install(lambda: True)
        run.assert_not_called()
        run.return_value = subprocess.CompletedProcess([], 0, stderr=b'')
        self.assertEqual(install(), (0, 517, 0))
        self.assertEqual(run.call_args.args[0], [str(game), '--prewarm-court'])
        self.assertEqual(run.call_args.kwargs['cwd'], self.shaders)
        self.assertEqual(run.call_args.kwargs['env']['RECOMP_SHADER_CACHE'], str(self.shaders))
        run.side_effect = subprocess.TimeoutExpired('synthetic', 1)
        self.assertEqual(install(), (0, 517, 0))

    @unittest.skipUnless(os.getenv('MAXSPIN_SHADER_HELPER'), 'requires CPU-only native setup tool')
    def test_native_roundtrip_and_corruption(self):
        source = Path(os.environ['MAXSPIN_SHADER_HELPER']).resolve()
        shutil.copy2(source, self.helper)
        # Keep the packaged helper's private libraries next to the fixture.
        libraries = (('libshaderc_shared.dll', 'libwinpthread-1.dll') if PLATFORM == 'windows'
                     else ('libshaderc_shared.so*',))
        for pattern in libraries:
            for library in source.parent.glob(pattern):
                shutil.copy2(library, self.helper.parent/library.name)
        self.files[cache.helper_name(PLATFORM)] = hashlib.sha256(self.helper.read_bytes()).hexdigest()
        self.assertEqual(self.prepare(), (1, 0, 0))
        self.assertEqual(self.prepare(), (0, 1, 0))
        path, = (self.shaders/'spirv').glob('*.vs.spv')
        good = path.read_bytes()
        path.write_bytes(good[:-1])
        self.assertEqual(self.prepare(), (1, 0, 0))
        self.assertEqual(path.read_bytes(), good)

    @unittest.skipUnless(os.getenv('TOPSPIN_GAME_XBE'), 'requires verified local Game image')
    def test_supported_edition(self):
        binary = Path(os.environ['TOPSPIN_GAME_XBE']).read_bytes()
        config = Path(__file__).parents[1]/'native-linux/config/original-images.json'
        self.assertEqual(hashlib.sha256(binary).hexdigest(), json.loads(config.read_text())['TopSpin(Game).xbe'])
        programs = cache.programs(binary)
        self.assertEqual(len(programs), 517)
        # Compare with slot-zero shader identities seen in renderer logs.
        def slot_zero(program):
            value = 2166136261
            for _, *words in struct.iter_unpack('<4I', program):
                for word in words:
                    value = (value ^ word) * 16777619 & 0xffffffff
            return value
        self.assertFalse({0xde9a2cbf, 0x744dcf08, 0x58cdcdb9} - set(map(slot_zero, programs)))

    @unittest.skipUnless(os.getenv('MAXSPIN_COMMAND_PROBE') and os.getenv('MAXSPIN_SHADER_HELPER'),
                         'requires native setup and the synthetic Vulkan command fixture')
    def test_programs_on_gpu_in_unicode_directory(self):
        sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'native-linux/tests'))
        try:
            from gpu_evidence import hardware
        finally:
            sys.path.pop(0)
        probe = Path(os.environ['MAXSPIN_COMMAND_PROBE']).resolve()
        helper = Path(os.environ['MAXSPIN_SHADER_HELPER']).resolve()
        self.assertEqual(probe.stem, 'topspin_vulkan_pc_commands')
        self.assertEqual(helper.stem, 'MaxSpin-ShaderPrep')
        payload = struct.pack('<8sII', b'MSVSH001', 1, 2) + SYNTHETIC
        subprocess.run([helper, '--prepare-vertices'], cwd=self.shaders, input=payload, check=True)
        entry, = (self.shaders/'spirv').glob('*.vs.spv')
        previous = entry.read_bytes()
        def draw(mode, expected, match=False):
            result = subprocess.run([probe, mode], cwd=self.root, capture_output=True, timeout=60,
                                    env=dict(os.environ, MAXSPIN_VK_MATCH=str(int(match)),
                                             RECOMP_SHADER_CACHE=str(self.shaders), RECOMP_HEADLESS='1'))
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            print(hardware(mode, (result.stdout + result.stderr).decode(errors='replace'))[0])
            self.assertIn(f'Vertex translations={expected} meshes=2'.encode(), result.stdout)
            self.assertEqual(result.stdout.count(b'covered=344'), 3)
        draw('--prepared', 0)
        entry.write_bytes(previous[:-1] + bytes([previous[-1] ^ 1]))
        draw('--dynamic', 2)
        subprocess.run([helper, '--prepare-vertices'], cwd=self.shaders, input=payload, check=True)
        self.assertEqual(previous, entry.read_bytes())
        draw('--prepared', 0)
        # A prepared reference entry must not bypass the match frontend.
        draw('--dynamic', 2, True)
        env = dict(os.environ, MAXSPIN_VK_MATCH='1')
        self.assertEqual(cache._compile(helper, self.shaders, [SYNTHETIC], env), (1, 0, 0))
        self.assertEqual(cache._compile(helper, self.shaders, [SYNTHETIC], env), (0, 1, 0))
        draw('--prepared', 0, True)
        self.assertEqual(previous, entry.read_bytes())
        draw('--prepared', 0)


if __name__ == '__main__':
    unittest.main()
