# Max Spin with RecompLauncher

Max Spin v0.2.0 and newer include [a RecompLauncher profile](../recomplauncher.json). The profile targets
[Max Spin](https://recomplauncher.com/game/max-spin) on Windows x64 and Linux x86-64.

With RecompLauncher installed, `recomplauncher://game/max-spin` opens Max Spin in it.

## Easy Setup

1. Bring your own **Top Spin (USA) (En,Fr,De)** disc image for the original Xbox, MS-053.
   If it came in an archive, extract it first. Choose the **ISO**. A trimmed XISO
   or a folder containing the extracted disc with `default.xbe` at its root also works.
2. Run **Easy Setup**. The first progress messages count the files checked in the
   installed package. Max Spin checks the disc, copies its files and prepares the menus,
   controller prompts and graphics resources. Keep the disc available until this finishes.
3. Press **Play**. On Windows and Linux, **Straight to Game** starts Max Spin
   from the verified copy without opening the setup wizard or asking you to press Play again.

**Open Logs Folder** shows the current session and the two previous logs.
**Open Mods Folder** opens the 32 numbered [athlete package slots](../characters/AUTHORING.md).

The European disc lists the same languages and can be exactly the same size.
Renaming it will not change its region. The disc check uses the Xbox certificate
and all nine supported executable identities. The two CRC32 entries help identify
known images. Other XISO layouts can have different CRCs.
See [disc sizes, checksums and sources](install.md#checking-the-disc).

## Settings

Restart the game to apply any change. A session keeps one set of preferences
through all mode switches.

| Setting | What it does |
| --- | --- |
| Resolution and antialiasing | One list, from 1280 × 720 to 3840 × 2160, each with the game's antialiasing or SSAA 2×2. |
| Display mode | Windowed or desktop fullscreen. |
| Frame interpolation | **Adaptive (up to 60 FPS)**, **Pan only** or **Off**. |
| 2D sprite filter | Original, Super-xBR 2× or Super-xBR 4×. |
| Game language | English, French or German. Menus added for PC stay in English. |
| Keyboard | Keys for the ten game actions. Movement keys are fixed. |
| Vibration strength | From 0 (off) to 100%. |
| Left and right stick deadzone | How far each stick must move before it counts. Raise it if a stick drifts. |
| Button prompts | Auto, Xbox, PlayStation or Nintendo Switch. |

Under **Video**, choose **Frame interpolation → Adaptive** to smooth player
entrances, scenes between points and replays as well as the opening pan.
Max Spin selects it when creating a new graphics file. An existing file
without `interpolation` keeps **Pan only** until you choose another mode.
The same choice appears in **Graphics Options** in the game. See
[frame interpolation](graphics.md#frame-interpolation) for timing and limits.

If the graphics card does not have enough memory for the selected resolution
with SSAA, Max Spin drops SSAA first and then lowers the resolution for that
session. A 6 GB card cannot use SSAA 2×2 at 3840 × 2160.

The first time you play from Big Picture after a new Easy Setup, Max Spin
starts in desktop fullscreen. After that it uses your saved display mode. In
Steam Deck Game Mode, Max Spin always runs in fullscreen.

**Clear Shader Cache** deletes the prepared graphics programs. Use it if graphics
look wrong after a driver update. Saves and settings stay, but expect some
stutter while the programs are prepared again.

**Auto** changes prompts with the last active device. Before the first input,
Max Spin prefers the connected player-one controller, then the launcher's
`RECOMPLAUNCHER_PAD` hint. Changing the prompt family leaves the logical
actions intact. See [controls](controls.md) and [graphics](graphics.md).

Linux uses a shared window under X11. On a Wayland-only desktop, or when
you select Wayland explicitly, each mode opens its own window using the
same graphics settings. On desktops that offer both backends the launcher
keeps the shared X11 window by default.

## Files and backups

The launcher supplies `RECOMPLAUNCHER_DATA`, normally `recompdata` inside
its installation. It owns updates. Max Spin has no self-updater on either platform
and requires no first-run download or elevation.

An update from menu revision 4 to 5 triggers preparation again. Max Spin
rebuilds the menu from the local game copy without asking for the ISO.
The new menu dismisses the Career selection panel when control returns
to the main menu. The update keeps saves, settings and athlete packages.

| Relative to the data folder | Purpose | Included in the profile's save list |
| --- | --- | --- |
| `Saves/UserData` | Players, Career, the active generation marker and its files | Yes |
| `Saves/TitleData` | Title data | Yes |
| `Settings/graphics.ini` | Graphics settings and game language | Yes |
| `Settings/controls.ini` | Keyboard keys, vibration strength and stick dead zones | Yes |
| `Saves/Imported` | Local fallback copies from an import | No |
| `game` | Retained game files and `source.json` | No |
| `characters` | Locally supplied athlete packages | No |
| `Logs` | `MaxSpin.log`, `MaxSpin-1.log` and `MaxSpin-2.log` | No |
| `cache` | Prepared resources, shader cache and session files | No |

When you uninstall Max Spin, RecompLauncher first copies the items marked
**Yes**. That copy does not include `characters`. If you added athlete
packages, back up that folder yourself before you uninstall.

Keep hidden files and the entire save tree when moving progress by hand. Close
Max Spin before copying. Back up the current destination first. To keep local
rollback copies, copy `Saves/Imported` too. A backup does not
replace your own disc. The launcher waits for the last mode process to exit
before it can back up a session.

## Command line and packaging

The public entry points are `MaxSpin.exe` and `MaxSpin.sh`. Both support the same
arguments. These commands exercise preparation without opening a game.

```sh
./MaxSpin.sh --prepare --game="/path/Top Spin (USA) (En,Fr,De).iso"
./MaxSpin.sh --prepare
```

```powershell
.\MaxSpin.exe --prepare --game="D:\My discs\Top Spin (USA) (En,Fr,De).iso"
.\MaxSpin.exe --prepare
```

`--prepare` emits progress and returns after preparation. Running it again checks
the retained content and can rebuild missing resources. `--play` starts a prepared
session. `--game PATH` on its own prepares and starts the session. Use
`--controller-family=auto|xbox|playstation|nintendo` with Play to override prompts.
This changes the button labels for that session. Running `--play` with this
option on a copy installed by the wizard keeps using that copy's saves and
settings. A launcher-supplied data directory still takes priority.
An unprepared package opened without arguments starts the bilingual wizard.
The [standalone installation](install.md) stays in the directory chosen there.

Setup also uses the player's verified USA copy to prepare Vulkan vertex
programs in `cache/Shaders/spirv` (`Cache/Shaders/spirv` in a standalone
installation). These files can be rebuilt, and **Clear Shader Cache** removes
them too. Deleting them does not remove players or careers. The renderer can translate missing programs on demand.
No vertex programs from the disc are included in the download.

On compatible Vulkan 1.3 hardware, setup also prepares common match materials
and asks the GPU driver to cache pipelines. If the driver cannot do this
during setup, the renderer can create them during play. The first use of
a new material or a different GPU can still cause a short pause.

For manual headless use, set `RECOMPLAUNCHER_DATA` to a separate absolute
writable directory to move everything at once. Without a launcher or an override,
the default is `%LOCALAPPDATA%\MaxSpin` on Windows and `$XDG_DATA_HOME/MaxSpin`
on Linux (normally `~/.local/share/MaxSpin`). An existing prepared `recompdata`
in the package continues to work. A mounted AppImage and an unpacked one
use the same rules. Keep data outside the mount.

### Exit codes

When a part of the game stops with an error, `MaxSpin.log` contains
`[LAUNCH] <image> exited with status <n>`.

| Exit | Meaning and next step |
| ---: | --- |
| 2 | Check the package, write access and available space. Retry Easy Setup. |
| 3 | Check the input and USA region. Preparation also emits `wrong-input game` with the reason. |
| 74 | A mode transfer could not be written. Check space and the permissions on the data folder. |
| 123 | Vulkan could not start on a physical GPU. Check that the integrated or discrete GPU driver supports Vulkan 1.1 or newer and review MaxSpin.log. |
| 124 | A graphics operation failed. Try a lower resolution with SSAA off and keep the log. |
| 125 or 126 | An unsupported instruction or missing function stopped a mode. Keep the log and record the mode. |

Each archive carries the same profile at its root. Windows uses a ZIP. The
Linux tarball and AppImage come from one portable tree. The AppImage can
run unpacked through `MaxSpin.sh` without `APPIMAGE`. No archive contains
a `recompdata` folder, a disc image or extracted game resources.

## Verification

For a native Ninja build, pass `--ninja-build <CMake build directory>` to
`tools/pack_release.py` alongside `--build-root` pointing at the folder with
the nine modes, supervisor and `MaxSpin-ShaderPrep` (`.exe` on Windows). This
extracts the ten mode and supervisor link commands without running them.
Build the CPU tool from the included source with the `maxspin_prepare_shaders`
target. An exported `--link-commands` file is also supported.

For a distribution check, extract a disposable copy on each platform and
follow `RELINKING.md` with rebuilt runtime libraries for all ten targets.
The SDK's settings module belongs to the corresponding source. The player's
settings, installed data and shader cache must remain outside the archive.

The profile follows the [support guide](https://github.com/elripalda/RecompLauncher/blob/main/docs/ADD-SUPPORT.md),
[developer reference](https://github.com/elripalda/RecompLauncher/blob/main/docs/DEVELOPERS.md)
and [input specification](https://github.com/elripalda/RecompLauncher/blob/main/docs/SETUP-INPUTS.md).
Validate it against the [official schema](https://recomplauncher.com/schema/recomplauncher.json).
The packager checks that `start.args` passes `--play` and `start.opens` is `"game"`.
RecompLauncher reads [Straight to Game](https://github.com/elripalda/RecompLauncher/blob/main/docs/DEVELOPERS.md#opens-what-play-opens)
from the profile in the published download.
Run `tests/test_recomplauncher.py`, `tests/test_recomplauncher_native.py`,
`tests/test_launcher_errors.py`, `tests/test_pc_video_settings.py`,
`tests/test_pack_release.py` and `tests/test_archive_release.py`.
The frontend build checks the console dependencies and loads the installer’s
native Qt plugin without creating a window. For a Linux build without
an isolated hardware desktop, use `--protocol-only` in the supervisor
and packaged-session tests. That option exercises the window-owner pipe
with an inert endpoint. It provides no coverage of focus or presentation.

The standalone supervisor checks and `tests/check_packaged_session.py` substitute
synthetic processes for every mode. They exercise argument forwarding, window
ownership, log rotation, data isolation and exit status. They do not validate
the launcher's UI, cloud service, a physical Steam Deck or play on court.

Before stripping symbols, run `tests/check_native_input_links.py`,
`tests/check_native_display_links.py`, `tests/check_native_video_links.py` and
`tests/check_native_music_links.py`
with the directory of the nine linked images. These check the native calls
in the compiled programs without starting a game.

See [validation records](native-port/PROGRESS.md) for the tested versions and
the remaining work on both operating systems.
