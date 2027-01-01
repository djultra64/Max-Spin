"""Synthetic local packaging contracts. Own work: djultra64."""
import argparse
import importlib.util
import json
from pathlib import Path
import struct
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location('pack_release', Path(__file__).resolve().parents[1]/'tools/pack_release.py')
pack = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pack)


class Contracts(unittest.TestCase):
    def test_minimum_glibc_applies_to_game_and_nested_setup_libraries(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            for location in ('bin/topspin_game', 'portable-runtime/_internal/libpython.so'):
                elf = root/location
                elf.parent.mkdir(parents=True, exist_ok=True)
                elf.write_bytes(b'\x7fELFfixture')
                with patch.object(pack.subprocess, 'run') as readelf:
                    readelf.return_value = subprocess.CompletedProcess([], 0,
                        b'Name: GLIBC_2.9  Name: GLIBC_2.35  Name: GLIBCXX_3.4.30')
                    pack.check_glibc(root, '2.35')
                    with self.assertRaisesRegex(ValueError, 'requires glibc 2.35'):
                        pack.check_glibc(root, '2.34')
                    readelf.return_value = subprocess.CompletedProcess([], 1)
                    with self.assertRaisesRegex(ValueError, 'Cannot inspect'):
                        pack.check_glibc(root, '2.35')
                elf.unlink()
            with self.assertRaisesRegex(ValueError, 'minimum glibc'):
                pack.check_glibc(root, None)

    def test_gpu_backend_requires_hardware_selection_in_pe_and_elf(self):
        marker = b'[PC-GPU] %s adapter=%s vendor=%04x'
        with tempfile.TemporaryDirectory() as tmp:
            for name, magic in [('topspin_menu.exe', b'MZ'), ('topspin_menu', b'\x7fELF')]:
                binary = Path(tmp) / name
                binary.write_bytes(magic)
                with self.assertRaisesRegex(ValueError, 'physical GPU'):
                    pack.check_graphics_backend(binary)
                binary.write_bytes(magic + marker)
                pack.check_graphics_backend(binary)
                for tag in (b'RECOMP_PB_SOFT_RASTER', b'RECOMP_FB_WINDOW',
                            b'RECOMP_PB_D3D11', b'RECOMP_VSH_GPU', b'nv2a_rc_eval',
                            b'nv2a_ws_configure', b'[WS] 2D placement:'):
                    with self.subTest(name=name, legacy=tag):
                        binary.write_bytes(magic + marker + b'\0' + tag)
                        with self.assertRaisesRegex(ValueError, 'obsolete graphics'):
                            pack.check_graphics_backend(binary)

    def test_extract_ninja_commands_without_running_them(self):
        for platform, compiler in (('windows', r'C:\Program Files\clang.exe'), ('linux', '/usr/bin/gcc')):
            windows = platform == 'windows'
            entries = []
            names = [f'topspin_{image}' for image in pack.IMAGES]
            names.append('MaxSpin' if windows else 'topspin_window_host')
            for name in names:
                output = 'title/' + name + '.exe' if windows else name
                link = f'"{compiler}" "obj/first file.o" -o {output}'
                command = 'cmd.exe /C "cd . && ' + link + ' && cd ."' if windows else ': && ' + link + ' && :'
                entries.append(dict(output=output, directory='build', command=command))
            commands = pack.ninja_commands(entries + [dict(output=output, command='')], platform)
            self.assertEqual(len(commands), 10)
            self.assertTrue(all(x['arguments'][:3] == [compiler, 'obj/first file.o', '-o'] for x in commands))
            with self.assertRaisesRegex(ValueError, 'missing'):
                pack.ninja_commands(entries[:-1], platform)
            with self.assertRaisesRegex(ValueError, 'duplicate'):
                pack.ninja_commands(entries+[entries[0]], platform)
            for edit in (lambda s:s.replace(' -o ', ' -o elsewhere-'),
                         lambda s:s.replace(' -o ', ' @unexpanded.rsp -o ')):
                with self.assertRaisesRegex(ValueError, 'unexpected'):
                    pack.ninja_commands(entries[:-1]+[dict(entries[-1], command=edit(command))], platform)

    def test_source_excludes_game_state_but_retains_translator(self):
        with tempfile.TemporaryDirectory() as temporary:
            root=Path(temporary);source=root/'source';out=root/'out';source.mkdir();out.mkdir()
            files=('vendor/xboxrecomp/tools/recomp/translator.py',
                   '.github/workflows/build.yml', 'AGENTS.md',
                   'native-linux/src/recomp/menu/generated.c', 'assets/default.xbe',
                   'native-linux/cache/original.xpr', 'build/private.rsp',
                   'recompdata/game/123/player.ini', 'Settings/graphics.ini', 'Saves/slot',
                   'Cache/file', 'Logs/name.txt', '.pytest_cache/users', 'disc.xiso',
                   'characters/1/private.png', 'characters/8/manifest.json', 'extra/outfit-00.msd',
                   'native-linux/assets/controller-prompts-xelu/art.png')
            for name in files:
                path=source/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(b'fixture')
            pack.copy_source(source,out)
            self.assertEqual(sorted(p.relative_to(out).as_posix() for p in out.rglob('*') if p.is_file()),
                             ['native-linux/assets/controller-prompts-xelu/art.png','vendor/xboxrecomp/tools/recomp/translator.py'])

    def test_corresponding_source_includes_only_runtime_settings_code(self):
        with tempfile.TemporaryDirectory() as temp:
            source, dest = Path(temp)/'source', Path(temp)/'result'
            settings = 'vendor/xboxrecomp/src/settings/'
            required = {settings + name for name in
                        ('CMakeLists.txt', 'recomp_settings.c', 'recomp_settings.h')}
            private = {'Settings/graphics.ini', 'native-linux/settings/recomp_settings.c',
                       settings+'profile.ini', settings+'saved/recomp_settings.c',
                       settings+'recomp_settings.c.bak', 'orphan.vs.spv', 'test.ps.spv'}
            for name in required | private:
                path = source/name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(b'fixture')
            pack.copy_source(source, dest)
            self.assertEqual({p.relative_to(dest).as_posix() for p in dest.rglob('*')
                              if p.is_file()}, required)

    def test_both_platforms_require_a_matching_recomplauncher_entry(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            file = root/'recomplauncher.json'
            profile = json.loads((Path(pack.__file__).parents[1]/file.name).read_bytes())
            for platform, name in [('linux', 'MaxSpin.sh'), ('windows', 'MaxSpin.exe')]:
                with self.subTest(platform=platform):
                    file.write_text(json.dumps(profile))
                    with self.assertRaisesRegex(ValueError, 'RecompLauncher'):
                        pack.check_launcher(root, platform)
                    program = root/name
                    program.write_bytes(b'fixture')
                    program.chmod(0o755)
                    with self.assertRaisesRegex(ValueError, 'RecompLauncher'):
                        pack.check_launcher(root, platform)
                    program.write_bytes((' '.join(('--play', '--prepare', '--game='))).encode('utf-16-le')
                                        if platform == 'windows' else b'exec "$root/portable-runtime/MaxSpin-Setup" "$@"\n')
                    self.assertEqual(pack.check_launcher(root, platform), profile)
                    start = dict(profile['start'])
                    start.pop('opens', None)
                    for invalid in (start, {**start, 'opens': 'launcher'}):
                        file.write_text(json.dumps({**profile, 'start': invalid}))
                        with self.subTest(start=invalid), self.assertRaisesRegex(ValueError, r'start\.opens'):
                            pack.check_launcher(root, platform)
                    for part, replacement in [('start', ['--install']), ('prepare', ['--prepare'])]:
                        bad = {**profile, part: {**profile[part], 'args': replacement}}
                        file.write_text(json.dumps(bad))
                        with self.assertRaisesRegex(ValueError, 'RecompLauncher'):
                            pack.check_launcher(root, platform)
                    program.unlink()

    def test_windows_path_mapping_and_response_expansion(self):
        with tempfile.TemporaryDirectory() as temporary:
            root=Path(temporary);(root/'CMakeFiles').mkdir();(root/'CMakeFiles/a.obj').write_bytes(b'object')
            (root/'runtime').mkdir();(root/'runtime/libxbox_apu.a').write_bytes(b'archive')
            (root/'link.rsp').write_text('"C:\\private\\build\\CMakeFiles\\a.obj" runtime/libxbox_apu.a -lkernel32')
            paths=pack.Paths([('C:/private/build',root)])
            out=root/'relink';out.mkdir()
            collector=pack.Relink(out,paths,['C:/private/build'])
            name,record=collector.command(dict(directory='C:/private/build',arguments=[
                'C:/toolchain/clang.exe','@link.rsp','-o','title/topspin_game.exe',
                '-Wl,--out-implib,title/libtopspin_game.dll.a','-Wl,--dependency-file=CMakeFiles/private/link.d']), 'windows')
            self.assertEqual(name,'topspin_game.exe')
            self.assertNotIn('C:/private',json.dumps(record))
            self.assertFalse(any('dependency-file'in value for value in record['arguments']))
            self.assertEqual(len(collector.artifacts),2)
            self.assertTrue(any(v['runtime_archive']for v in collector.artifacts.values()))

    def test_private_debug_path_refused(self):
        with tempfile.TemporaryDirectory()as temporary:
            path=Path(temporary)/'object.o';path.write_bytes(b'fixture /home/private/build/source.c')
            with self.assertRaisesRegex(ValueError,'private path embedded'):
                pack.ensure_no_private_paths(path,['/home/private/build'])

    def test_documents_naming_a_home_folder_are_refused(self):
        for text in ('en `/home/alguien/Codex-Work/x`', '| /var/home/alguien/x |', 'C:\\Users\\alguien\\x'):
            with self.subTest(text=text), tempfile.TemporaryDirectory() as temporary:
                source=Path(temporary)/'source';(source/'docs').mkdir(parents=True)
                (source/'docs/NOTES.md').write_text(text)
                with self.assertRaisesRegex(ValueError,'personal absolute path in packaged document: docs/NOTES.md'):
                    pack.copy_source(source,Path(temporary)/'out')

    def test_documents_with_generic_paths_are_kept(self):
        text='~/Codex-Work/x $HOME/x /home/<usuario>/x C:\\Users\\<name> writes to AppData/home/system folders'
        with tempfile.TemporaryDirectory() as temporary:
            source=Path(temporary)/'source';source.mkdir();(source/'NOTES.md').write_text(text)
            pack.copy_source(source,Path(temporary)/'out')
            self.assertEqual((Path(temporary)/'out/NOTES.md').read_text(),text)

    def test_frontend_icu_license_is_pinned_by_major(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            bundle = root/'portable-runtime'
            libraries = bundle/'_internal/PySide6/Qt/lib'
            libraries.mkdir(parents=True)
            notices = bundle/'licenses/ICU'
            pack.ensure_icu_notices(bundle)
            self.assertFalse(notices.exists())
            for part in ('data', 'i18n', 'uc'):
                (libraries/('libicu'+part+'.so.73')).write_bytes(b'icu')
            pack.ensure_icu_notices(bundle)
            self.assertEqual([p.name for p in notices.iterdir()], ['ICU-73-LICENSE.txt'])
            self.assertEqual(pack.sha(notices/'ICU-73-LICENSE.txt'),
                             'f3005e195ff74d8812cc1f182a1c446fab678d70a10e3dada497585befee5416')
            pack.ensure_icu_notices(bundle)
            (libraries/'libicuuc.so.78.1').write_bytes(b'newer version')
            with self.assertRaisesRegex(ValueError, 'ICU 78'):
                pack.ensure_icu_notices(bundle)
            (notices/'ICU-78-LICENSE.txt').write_bytes(b'notice for a different wheel')
            (libraries/'icuuc79.dll').write_bytes(b'windows')
            with self.assertRaisesRegex(ValueError, 'ICU 79'):
                pack.ensure_icu_notices(bundle)

    def test_pe_normal_import(self):
        with tempfile.TemporaryDirectory()as temporary:
            data=bytearray(1024);data[:2]=b'MZ';struct.pack_into('<I',data,0x3c,0x80)
            data[0x80:0x84]=b'PE\0\0';struct.pack_into('<H',data,0x86,1);struct.pack_into('<H',data,0x94,240)
            optional=0x98;struct.pack_into('<H',data,optional,0x20b);struct.pack_into('<Q',data,optional+24,0x140000000)
            struct.pack_into('<I',data,optional+108,16);struct.pack_into('<2I',data,optional+112+8,0x1000,40)
            section=optional+240;struct.pack_into('<4I',data,section+8,512,0x1000,512,512)
            struct.pack_into('<5I',data,512,0,0,0,0x1080,0);data[640:653]=b'KERNEL32.dll\0'
            path=Path(temporary)/'synthetic.exe';path.write_bytes(data)
            self.assertEqual(pack.pe_imports(path),['KERNEL32.dll'])

    def test_dll_notices_use_the_matching_prefix_and_only_expected_files(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            out = root/'package'
            out.mkdir()
            binary = root/'ucrt64/bin/libshaderc_shared.dll'
            binary.parent.mkdir(parents=True)
            binary.write_bytes(b'compiled')
            staged = root/'build'/binary.name
            staged.parent.mkdir()
            staged.write_bytes(binary.read_bytes())
            notices = root/'ucrt64/share/licenses'
            for filename in ('shaderc/LICENSE', 'spirv-tools/LICENSE', 'glslang/LICENSE.txt',
                             'shaderc/local.log', 'unrelated/LICENSE'):
                path = notices/filename
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(filename)
            paths = pack.windows_library_notices([staged, binary], out)
            self.assertEqual(set(paths), {'licenses/windows-libraries/' + name for name in
                             ('shaderc/LICENSE', 'spirv-tools/LICENSE', 'glslang/LICENSE.txt')})
            for name in paths:
                self.assertEqual((out/name).read_text(), name.split('windows-libraries/')[1])
            self.assertEqual(len([p for p in out.rglob('*') if p.is_file()]), 3)
            self.assertEqual(pack.windows_library_notices([staged], out), [])
            # A second identical import is fine. A different notice is ambiguous.
            self.assertEqual(pack.windows_library_notices([binary], out), paths)
            (notices/'shaderc/LICENSE').write_text('different')
            with self.assertRaisesRegex(ValueError, 'conflicting'):
                pack.windows_library_notices([binary], out)

    def test_recursive_dll_closure_and_missing_dependency(self):
        def image(name):
            data=bytearray(1024);data[:2]=b'MZ';struct.pack_into('<I',data,0x3c,0x80)
            data[0x80:0x84]=b'PE\0\0';struct.pack_into('<H',data,0x86,1);struct.pack_into('<H',data,0x94,240)
            optional=0x98;struct.pack_into('<H',data,optional,0x20b);struct.pack_into('<Q',data,optional+24,0x140000000)
            struct.pack_into('<I',data,optional+108,16);struct.pack_into('<2I',data,optional+120,0x1000,40)
            struct.pack_into('<4I',data,optional+248,512,0x1000,512,512)
            struct.pack_into('<5I',data,512,0,0,0,0x1080,0)
            raw=name.encode()+b'\0';data[640:640+len(raw)]=raw
            return data
        with tempfile.TemporaryDirectory()as temporary:
            root=Path(temporary);search=root/'dlls';search.mkdir();out=root/'package';out.mkdir()
            executable=root/'owner.exe';executable.write_bytes(image('First.dll'))
            (search/'First.dll').write_bytes(image('Second.dll'))
            with self.assertRaisesRegex(ValueError,'missing non-system DLL: Second.dll'):
                pack.collect_dlls([executable],[search],out)
            (search/'Second.dll').write_bytes(image('KERNEL32.dll'))
            result=pack.collect_dlls([executable],[search],out)
            self.assertEqual(set(result),{'First.dll','Second.dll'})

    @unittest.skipUnless(shutil.which('cc') and shutil.which('ar'), 'requires native C/archive tools')
    def test_actual_native_runtime_archive_replacement(self):
        with tempfile.TemporaryDirectory()as temporary:
            root=Path(temporary);build=root/'build';build.mkdir();relink=root/'relink';relink.mkdir()
            (build/'module.c').write_text('#include <stdio.h>\nextern int value(void);int main(void){printf("%d\\n",value());return 0;}\n')
            (build/'runtime.c').write_text('int value(void){return 7;}\n')
            subprocess.run(['cc','-c','module.c','-o','module.o'],cwd=build,check=True)
            subprocess.run(['cc','-c','runtime.c','-o','runtime.o'],cwd=build,check=True)
            subprocess.run(['ar','rcs','libxbox_apu.a','runtime.o'],cwd=build,check=True)
            collector=pack.Relink(relink,pack.Paths([]),[str(build)])
            name,record=collector.command(dict(directory=str(build),arguments=['cc','module.o','libxbox_apu.a','-o','topspin_game']), 'linux')
            (relink/'targets.json').write_text(json.dumps(dict(targets={name:record},artifacts=collector.artifacts)))
            (relink/'relink.py').write_text(pack.RELINK_RUNNER)
            subprocess.run([sys.executable,str(relink/'relink.py'),name],check=True)
            self.assertEqual(subprocess.check_output([str(root/'bin/topspin_game')],text=True).strip(),'7')
            replacement=root/'rebuilt';replacement.mkdir();(replacement/'runtime.c').write_text('int value(void){return 42;}\n')
            subprocess.run(['cc','-c','runtime.c','-o','runtime.o'],cwd=replacement,check=True)
            subprocess.run(['ar','rcs','libxbox_apu.a','runtime.o'],cwd=replacement,check=True)
            subprocess.run([sys.executable,str(relink/'relink.py'),name,'--runtime-build',str(replacement)],check=True)
            self.assertEqual(subprocess.check_output([str(root/'bin/topspin_game')],text=True).strip(),'42')

    @unittest.skipUnless(sys.platform.startswith('linux'), 'Linux ELF and ldd fixture')
    def test_complete_linux_manifest_and_exclusive_output(self):
        with tempfile.TemporaryDirectory()as temporary:
            root=Path(temporary);source=root/'source';source.mkdir();build=root/'build';build.mkdir()
            for name in ('LICENSE','THIRD_PARTY.md','AI_DISCLOSURE.md','vendor/xboxrecomp/LICENSE',
                         'vendor/xboxrecomp/NOTICE','vendor/xboxrecomp/LICENSES/LGPL-2.1.txt'):
                path=source/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text('synthetic notice')
            (build/'module.o').write_bytes(b'synthetic object');(build/'libxbox_apu.a').write_bytes(b'synthetic archive')
            commands=[]
            for image in (*pack.IMAGES,'window_host'):
                name='topspin_'+image;shutil.copy2('/bin/true',build/name)
                commands.append(dict(directory=str(build),arguments=['cc','module.o','libxbox_apu.a','-o',name,'-lm']))
            shutil.copy2('/bin/true',build/'MaxSpin-ShaderPrep')
            link=root/'links.json';link.write_text(json.dumps(dict(commands=commands,toolchain={'compiler':'fixture cc'})))
            bundle=root/'third-party-sources';bundle.mkdir();(bundle/'SOURCE_MANIFEST.json').write_text('{"fixture":true}\n')
            runtime=root/'frontend';(runtime/'_internal').mkdir(parents=True)
            shutil.copy2('/bin/true',runtime/'MaxSpin-Setup')
            (runtime/'_internal/libpython.so').write_bytes(b'fixture')
            (source/'portable').mkdir()
            for module in ('app', 'recomplauncher'):
                (source/'portable'/f'{module}.py').write_text('# fixture')
            (runtime/'licenses/Qt').mkdir(parents=True)
            for license_name in ('GPL-3.0.txt', 'LGPL-3.0.txt', 'NOTICE.txt'):
                (runtime/'licenses/Qt'/license_name).write_text('test notice')
            (runtime/'PORTABLE_RUNTIME.json').write_text(json.dumps(pack.runtime_receipt(source, 'linux')))
            args=argparse.Namespace(source_root=source,build_root=build,output=root/'package',platform='linux',portable_runtime=runtime,
                link_commands=link,path_map=[],private_prefix=[],strip_tool=None,dll_dir=[],system_dll=[],extra_license=[],dependency_bundle=[bundle])
            features=source/'FEATURES.json'
            features.write_text(json.dumps({'schema':'maxspin-feature-parity-v1','platforms':{
                'linux':{'athlete-packages':1},'windows':{}}}))
            with self.assertRaisesRegex(ValueError,'feature parity'):
                pack.package(args)
            self.assertFalse(args.output.exists())
            features.write_text(json.dumps({'schema':'maxspin-feature-parity-v1','platforms':{
                system:{'athlete-packages':1, 'recomplauncher':1} for system in ('linux','windows')}}))
            with self.assertRaisesRegex(ValueError, 'RecompLauncher'):
                pack.package(args)
            for file in ('MaxSpin.sh', 'recomplauncher.json'):
                shutil.copy2(Path(pack.__file__).parents[1]/file, source/file)
            self.assertGreater(pack.package(args),10)
            manifest=json.loads((args.output/'RELEASE_MANIFEST.json').read_text())
            self.assertEqual(len(json.loads((args.output/'relink/targets.json').read_text())['targets']),10)
            self.assertEqual(manifest['features'],{'athlete-packages':1, 'recomplauncher':1})
            self.assertIn('recomplauncher.json', manifest['files'])
            self.assertIn('bin/MaxSpin-ShaderPrep', manifest['files'])
            self.assertEqual(manifest['files']['recomplauncher.json'], pack.sha(source/'recomplauncher.json'))
            self.assertFalse(any('\\' in name for name in manifest['files']))
            self.assertFalse(any('links.json'in name for name in manifest['files']))
            self.assertIn('third-party-sources/third-party-sources/SOURCE_MANIFEST.json',manifest['files'])
            with self.assertRaisesRegex(ValueError,'must be new'):pack.package(args)


if __name__=='__main__':unittest.main()
