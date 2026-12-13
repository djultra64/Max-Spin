#!/usr/bin/env python3
"""Build the self-contained desktop installer on its target OS. djultra64.

Build-time Python/PySide6/PyInstaller only; end users install nothing.
"""
import argparse
import ast
import json
import importlib.metadata
import os
from pathlib import Path
import subprocess
import sys
import sysconfig
import shutil


def qt_notices(root, notices):
    """The wheel may ship only its commercial option, with no LGPL texts."""
    from PySide6.QtCore import qVersion
    import PySide6
    import shiboken6

    qt = qVersion()
    binding = PySide6.__version__
    shiboken = shiboken6.__version__
    target = notices/'Qt'
    target.mkdir(parents=True, exist_ok=True)
    for name in ('GPL-3.0.txt', 'LGPL-3.0.txt'):
        shutil.copyfile(root/'portable/licenses'/name, target/name)
    (target/'NOTICE.txt').write_text(
        f'Qt {qt}, PySide6 {binding} and Shiboken6 {shiboken}\n'
        'Copyright The Qt Company Ltd. and other contributors.\n\n'
        'Max Spin Setup uses the shared Qt libraries and Qt for Python bindings\n'
        'under the GNU Lesser General Public License, version 3. The license and\n'
        'the accompanying GNU GPL version 3 are in this directory. The libraries\n'
        'are dynamically loaded from the _internal tree. Keep an unmodified backup\n'
        'before replacing them with ABI-compatible builds. Other components keep\n'
        'their own notices and license terms.\n\n'
        'https://doc.qt.io/qt-6/licensing.html\n'
        'https://doc.qt.io/qtforpython-6/licenses.html\n'
        f'https://code.qt.io/cgit/qt/qtbase.git/?h=v{qt}\n'
        f'https://code.qt.io/cgit/qt/qtsvg.git/?h=v{qt}\n'
        f'https://code.qt.io/cgit/pyside/pyside-setup.git/?h=v{binding}\n',
        encoding='utf-8')


def windows_python_libraries(bundle, prefix):
    """Keep _ssl, _hashlib and _ctypes paired with their CPython distribution.

    With MSYS2 on PATH the Qt OpenSSL plugin can make PyInstaller select a
    different crypto pair. Only replace dependencies already gathered, and
    only from the build interpreter's own DLL directory.
    """
    notices = Path(__file__).resolve().parents[1]/'portable/licenses'
    internal = bundle/'_internal'
    groups = (
        ('OpenSSL', 'openssl-3.5.8.txt', ('libssl-3-x64.dll', 'libcrypto-3-x64.dll')),
        ('libffi', 'libffi-3.4.4.txt', ('libffi-8.dll',)),
    )
    for component, notice, names in groups:
        gathered = [name for name in names if (internal/name).is_file()]
        if not gathered:
            continue
        for directory in (prefix/'DLLs', prefix):
            if all((directory/name).is_file() for name in gathered):
                for name in gathered:
                    shutil.copy2(directory/name, internal/name)
                break
        target = bundle/'licenses'/component
        target.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(notices/notice, target/'LICENSE.txt')


def desktop_fonts(bundle, platform):
    """Let Linux read its own desktop font configuration with a matched library pair."""
    if platform == 'linux':
        for name in ('libfontconfig.so.1', 'libfreetype.so.6'):
            (bundle/'_internal'/name).unlink(missing_ok=True)


def main():
    if __package__:
        from .pack_release import runtime_receipt
    else:
        from pack_release import runtime_receipt
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--work',type=Path,required=True)
    parser.add_argument('--console',action='store_true',help='developer diagnostic build')
    args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    platform = 'windows' if os.name == 'nt' else 'linux'
    receipt = runtime_receipt(root, platform)
    output,work=args.output.absolute(),args.work.absolute()
    if output.exists(): parser.error('output must be a new directory')
    work.mkdir(parents=True,exist_ok=True)
    # Helpers stay as installed source files, so __file__ and data paths resolve
    # to the portable destination. Freeze their standard-library dependencies,
    # rather than freezing helper modules with incorrect _internal paths.
    modules={'ctypes','ctypes.util','zipfile','xml.etree.ElementTree','encodings.cp1252',
             'encodings.utf_16_le','hashlib','zlib','_ctypes','struct','configparser'}
    for directory in (root/'native-linux',root/'portable'):
        for source in directory.rglob('*.py'):
            if any(part in ('cache','build','manual-builds','proposed','__pycache__') for part in source.relative_to(root).parts): continue
            try: tree=ast.parse(source.read_text(encoding='utf-8'))
            except (SyntaxError,UnicodeError): continue
            for node in ast.walk(tree):
                if isinstance(node,ast.Import): candidates=[alias.name for alias in node.names]
                elif isinstance(node,ast.ImportFrom): candidates=[node.module] if node.module else []
                else: continue
                for candidate in candidates:
                    if candidate.split('.')[0] in sys.stdlib_module_names: modules.add(candidate)
    command=[sys.executable,'-m','PyInstaller','--noconfirm','--clean','--onedir','--console' if args.console else '--windowed',
             '--name','MaxSpin-Setup','--distpath',str(work/'dist'),'--workpath',str(work/'build'),
             '--specpath',str(work),'--paths',str(root)]
    for module in sorted(modules): command+=['--hidden-import',module]
    command+=[str(root/'portable/app.py')]
    subprocess.run(command,cwd=root,check=True)
    bundle=work/'dist/MaxSpin-Setup'
    desktop_fonts(bundle, platform)
    if platform == 'windows':
        windows_python_libraries(bundle, Path(sys.base_prefix))
    notices=bundle/'licenses'
    qt_notices(root, notices)
    for name in ('PySide6','PySide6-Essentials','shiboken6','pyinstaller','altgraph','packaging','pefile','pywin32-ctypes'):
        try: distribution=importlib.metadata.distribution(name)
        except importlib.metadata.PackageNotFoundError: continue
        source=Path(distribution._path)
        candidates=[source/'licenses',source/'LICENSE',source/'LICENSE.txt',
                    Path('/usr/share/licenses')/('python3-'+name.lower()),
                    Path('/usr/share/licenses/qt6-qtbase') if name=='PySide6' else source/'not-present']
        for index,candidate in enumerate(candidates):
            if not candidate.exists(): continue
            target=notices/name/str(index)
            target.parent.mkdir(parents=True,exist_ok=True)
            if candidate.is_dir(): shutil.copytree(candidate,target)
            else: shutil.copy2(candidate,target)
    python_license=Path(sysconfig.get_path('stdlib'))/'LICENSE.txt'
    if not python_license.is_file(): python_license=Path(sys.base_prefix)/'LICENSE.txt'
    if python_license.is_file():
        notices.mkdir(exist_ok=True);shutil.copy2(python_license,notices/'PYTHON-LICENSE.txt')
    binary=bundle/('MaxSpin-Setup.exe' if os.name=='nt' else 'MaxSpin-Setup')
    subprocess.run([str(binary),'--self-check'],cwd=bundle,check=True,timeout=30)
    subprocess.run([str(binary),'--check-ui-deps'], cwd=bundle, check=True, timeout=30)
    if receipt != runtime_receipt(root, platform):
        raise RuntimeError('Portable sources changed during the build. Rebuild from a stable copy.')
    (bundle/'PORTABLE_RUNTIME.json').write_text(json.dumps(receipt, sort_keys=True)+'\n')
    bundle.rename(output)
    print(output)


if __name__=='__main__':main()
