#!/usr/bin/python3 -I
"""Start the private Linux exhibition build. Own work by djultra64."""
from pathlib import Path
import argparse
import os
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0,str(HERE.parent))
from selector_roster import library_for


def ensure_library(root):
    packages = root/'characters'
    base = root/'native-linux/cache/selector-b'
    target = library_for(base,packages)
    if (target/'library.json').is_file() and (target/'cards.bin').is_file():
        return target
    print('Preparando los retratos de la plantilla actualizada…',flush=True)
    sys.path[:0]=[str(HERE),str(root/'Cache/SelectorTools')]
    os.environ['OPENBLAS_NUM_THREADS']='1'
    from prepare import build
    from library import store_library
    font = Path('/usr/share/fonts/liberation-sans-fonts/LiberationSans-BoldItalic.ttf')
    if not font.is_file():
        font = Path('/usr/share/fonts/truetype/liberation/LiberationSans-BoldItalic.ttf')
    target.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=target.parent) as temp:
        folder=Path(temp)
        build(argparse.Namespace(output=folder/'png',assets=root/'assets',packages=packages,
            renderer=base/'portrait',vert=base/'vert.spv',frag=base/'frag.spv',only=None))
        store_library(root/'assets',packages,folder/'prepared',folder/'png',font)
        if library_for(base,packages)!=target:
            raise ValueError('Los paquetes cambiaron durante la preparación.')
        (folder/'prepared').rename(target)
    return target


def main():
    try:
        ensure_library(ROOT)
    except Exception as error:
        message = 'No se pudo preparar la selección de tenistas. '+str(error)
        print(message,file=sys.stderr)
        dialog = shutil.which('kdialog')
        if dialog and (os.getenv('DISPLAY') or os.getenv('WAYLAND_DISPLAY')):
            subprocess.run([dialog,'--title','Max Spin','--error',message],check=False)
        return 1
    os.environ['MAXSPIN_SELECTOR_B']='1'
    executable=str(ROOT/'Jugar-Vulkan')
    os.execv(executable,[executable,*sys.argv[1:]])


if __name__=='__main__':
    sys.exit(main())
