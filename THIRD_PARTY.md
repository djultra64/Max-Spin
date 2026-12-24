# Third-party notices

Max Spin integration and project work are attributed to **djultra64**. Dependencies retain their original authors and licenses. The root [MIT license](LICENSE) applies to original Max Spin code; it does not replace the licenses below or license the original game.

## xboxrecomp

The bundled runtime and translation tools originate from [vyanhursky/xboxrecomp](https://github.com/vyanhursky/xboxrecomp), baseline `32aab4d1111f3caa1aa58f8ed4e8461b17ceb542`, as used by [DefJamFFNY-recomp](https://github.com/vyanhursky/DefJamFFNY-recomp), baseline `a0c9109f01dcf77f4123e12d005b76dc5b6f15ed`. Max Spin includes title integration changes and runtime modifications.

The runtime's MIT license names **sp00nz**. Keep [its license](vendor/xboxrecomp/LICENSE), [notices](vendor/xboxrecomp/NOTICE), [license texts](vendor/xboxrecomp/LICENSES/README.md), and [contributor credits](vendor/xboxrecomp/CONTRIBUTORS.md) with the source.

### LGPL components

The runtime includes xemu-derived MCPX APU and NV2A sources under the **GNU Lesser General Public License**. Their authors include **espes**, **Jannik Vogel**, and **Matt Borgerson**. Keep the individual version notices in those files: some headers specify version 2 or later, while the upstream notice describes version 2.1 or later. In addition to the files listed in [vendor/xboxrecomp/NOTICE](vendor/xboxrecomp/NOTICE), `src/nv2a/nv2a_core.c` and `src/nv2a/nv2a_state.h` identify themselves as LGPL v2+ adaptations. The retained license text is [vendor/xboxrecomp/LICENSES/LGPL-2.1.txt](vendor/xboxrecomp/LICENSES/LGPL-2.1.txt).

The corresponding runtime source is included in `vendor/xboxrecomp`, including Max Spin modifications. The [build instructions](docs/build.md) explain how to rebuild the runtime together with locally generated game modules. Users can modify these components and rebuild and relink their own local executables. If distributing binaries, preserve notices and provide the corresponding source and the materials and instructions required by the applicable LGPL terms; the source repository alone does not describe a complete binary distribution package.

### stb

`vendor/xboxrecomp/src/nv2a/stb` contains **stb_image v2.30** and **stb_image_write v1.16** from [nothings/stb](https://github.com/nothings/stb) by **Sean Barrett** and the contributors listed in each header. Both files offer a choice of two licenses: the **MIT License**, Copyright (c) 2017 Sean Barrett, or a dedication to the **public domain** (www.unlicense.org). The full text of both options is at the end of [stb_image.h](vendor/xboxrecomp/src/nv2a/stb/stb_image.h) and [stb_image_write.h](vendor/xboxrecomp/src/nv2a/stb/stb_image_write.h). Keep it with the source.

## DefJamFFNY host integration

The host vocabulary and hardware integration in `native-linux/src/host.h`, `native-linux/src/hardware/ac97_bm.c`, and `native-linux/src/hardware/nv2a_regs.c` originate from DefJamFFNY-recomp. **Copyright (c) 2026 Vlad Yanhursky**, MIT. See [the full license](native-linux/licenses/DefJamFFNY-MIT.txt).

## Super-xBR

The sprite filtering code adapts Super-xBR work by **Hyllian**, copyright 2015, under the MIT license. See [the full notice](native-linux/licenses/super-xbr-MIT.txt). The reference implementation and any retained notices remain covered by their original license.

## Controller artwork

[Xelu's Free Controller Prompts](https://thoseawesomeguys.com/prompts/) are by **Nicolae (Xelu) Berbece**, with updates by **Paul Paun (2021)**, released under **CC0-1.0**. Original notices and source identities are retained in `native-linux/assets/controller-prompts-xelu/`. Max Spin resizes selected artwork into a controller prompt atlas. This artwork is separate from original game resources.

## Portable setup program

Max Spin Setup uses shared [Qt libraries](https://doc.qt.io/qt-6/licensing.html),
[PySide6 and Shiboken6](https://doc.qt.io/qtforpython-6/licenses.html) by The Qt
Company Ltd. and other contributors under the GNU Lesser General Public
License version 3. The onedir bundle keeps the shared libraries in
`portable-runtime/_internal`. The versioned source links, replacement notes,
[LGPL](portable/licenses/LGPL-3.0.txt) and accompanying
[GPL](portable/licenses/GPL-3.0.txt) texts are under `portable-runtime/licenses/Qt`.
Retain these files and provide the corresponding library sources for the
versions actually distributed.

The setup program includes CPython and the
[PyInstaller bootloader](https://pyinstaller.org/en/stable/license.html)
with its distribution exception. The build collects the installed Python
and packager notices under `portable-runtime/licenses`. The Windows reference
build includes the [OpenSSL 3 license](portable/licenses/openssl-3.5.8.txt)
and [libffi notice](portable/licenses/libffi-3.4.4.txt) for its Python DLLs.
Linux bundles that include ICU 73 carry the [ICU 73.2 text](portable/licenses/ICU-73.2.txt).
Check the deployed versions when changing the Python distribution or Qt wheels.

## Native dependencies and Linux images

SDL3 uses the zlib license. The runtime retains [the license text](vendor/xboxrecomp/LICENSES/SDL3-zlib.txt).
The Vulkan loader, shaderc, glslang, SPIRV-Tools, libiconv and winpthreads retain
their own notices. The packager copies matching MSYS2 notices to
`licenses/windows-libraries` and records them by DLL. On Linux, distribution
notices go in `licenses/linux-libraries` or `licenses/runtime-dependencies`.
Supply any missing notices from the actual build with `--extra-license` and
include the required source and relinking materials. Drivers come from the host.

The AppImage additionally uses [AppImage/type2-runtime](https://github.com/AppImage/type2-runtime).
Keep its matching license in `licenses/appimage-runtime`, together with notices
for components in the runtime build. The tarball does not include that runtime.
Capstone, pyxbe and other development tools keep their own licenses.

## Original game

No license in this repository grants rights to the original game's executable code, assets, trademarks, music, or other protected material. Users supply the game files needed for local generation and execution. Game-derived generated C, resource caches, and saves are excluded from this source release. Locally built native workers contain translations generated from the supported game executable images; the Max Spin MIT license does not grant rights to that underlying game code. Native builds still require the original game files.
