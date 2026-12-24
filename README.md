https://github.com/user-attachments/assets/fa050e4f-2aa7-4cd5-9d32-646ec3d4edac

# Max Spin

<a href="https://recomplauncher.com/game/max-spin"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

**Top Spin for PC, rebuilt from the original Xbox game.** Max Spin is a native recompilation for **Windows and Linux**, maintained by **djultra64**, with modern graphics options and controls adapted to today's controllers.

## How to play

Use your own **Top Spin (USA) (En,Fr,De)** disc for the original Xbox,
MS-053. In RecompLauncher choose **Easy Setup**, select the **ISO**, then
choose **Play**. If you have a `.7z`, extract the ISO first. For a standalone
package, see [Getting started](#getting-started).

[![Max Spin Linux build — Exhibition court at 3840 × 2160](docs/images/max-spin-linux-4k.jpg)](docs/images/max-spin-linux-4k.jpg)

*Captured from our Linux build at 3840 × 2160. Click the image for full resolution.*

## What's new in v0.3.0

- **Player Creator:** looking through many DNA samples no longer makes the
  game close or freeze.
- **Replays:** in Exhibition and Career matches, replays can run at 60 FPS
  when your PC keeps up. The first replay of each match runs at 30 FPS.
  Scenes between points can be shown at 60 FPS, but their characters and
  cameras keep the original 30 steps per second, so they do not look
  smoother. The change is designed to keep the original speed and has not
  been play-tested yet. Set [`cinematic_fps=original`](docs/graphics.md#replays-and-cutscenes)
  to keep the original rate.
- The renderer does less repeated texture and material work per frame.
- **Languages:** play in English, French or German, the three languages on
  the USA disc.
- **Controls:** remap the keyboard and adjust vibration and stick dead zones
  from RecompLauncher or a settings file.
- **Setup:** errors now say what went wrong and what to do about it.

The [changelog](CHANGELOG.md) has the full list, including earlier versions.

## Known limitations

- On Linux, Exhibition can show stretched triangles on the integrated Radeon
  in AMD Raphael processors. Use a dedicated GPU if you have one.
- Match intros and scenes in Training and Online stay at 30 FPS.
- Replays may stay at 30 FPS on mid-range PCs, especially with several camera
  views.
- French and German have had little testing. Menus added for PC, such as
  Graphics Options, stay in English.
- Online play and a full Career season have not been verified.

See [troubleshooting](docs/troubleshooting.md) for workarounds. When you update,
keep your previous installation until your player loads in the new one.

## Features

- **Native Windows and Linux builds** using SDL3 and Vulkan. You need an integrated or discrete GPU with Vulkan 1.1 or newer.
- **Setup from your own disc image**, with a wizard in English and Spanish. It accepts a full ISO, an XISO or an extracted folder, and needs no other downloads.
- **RecompLauncher support**, including Easy Setup, game settings, save backups and shortcuts to the saves, logs and athlete folders.
- **4K rendering and 16:9 widescreen**, including full-width loading artwork and corrected menu spacing.
- **60 FPS frame cap.**
- **Antialiasing and sprite filtering**, with Original, Super-xBR 2x and Super-xBR 4x options for supported 2D sprites.
- **In-game Graphics Options** for resolution, antialiasing, sprite filtering, display mode and controller prompts.
- **Windowed and fullscreen output** with shared preferences across mode transitions. Windows and X11 keep the same window. Native Wayland opens a surface for each mode.
- **English, French and German game language.**
- **Xbox, PlayStation and Nintendo Switch button prompts**, chosen automatically from the active controller or by hand.
- **Controls mapped by action and physical position**, including Nintendo's A/B and X/Y layout, with keyboard remapping and adjustable stick dead zones.
- **Controller vibration** with adjustable strength.
- **Career and player saves** that carry over between sessions and stay separate from graphics settings.
- **Athlete packages** that replace roster players without rebuilding the game.

## Getting started

With [RecompLauncher](docs/recomplauncher.md), add Max Spin and use **Easy Setup**. For a standalone copy:

1. Download the package for your system from [Releases](https://github.com/djultra64/Max-Spin/releases/latest). On Windows, take the file ending in `Windows-x64.zip`. On Linux, take `Linux-x64.tar.gz` or `Linux-x64.AppImage`. Files named `Max-Spin-…-x86_64` are the same builds, kept under their old names for RecompLauncher.
2. Extract the entire archive, then open **MaxSpin.exe** on Windows or **MaxSpin.sh** on Linux. For the AppImage, mark it as executable and open it directly.
3. Select **Top Spin (USA) (En,Fr,De).iso**. If your disc image is inside a `.7z`, extract the `.iso` first. XISOs and extracted folders containing `default.xbe` also work.
4. Choose an empty folder for the game and click **Set up Max Spin**. When preparation finishes, click **Play**.

The wizard is available in English and Spanish, and both use the same USA disc. Game data, saves, settings and temporary files stay inside the folder you choose. See the [installation guide and disc checksums](docs/install.md).

RecompLauncher keeps its data together in `RECOMPLAUNCHER_DATA`. The [command line](docs/recomplauncher.md#command-line-and-packaging) accepts that variable too.

See [controls](docs/controls.md), [graphics settings](docs/graphics.md) and [troubleshooting](docs/troubleshooting.md) for details. To compile the project yourself, follow the [source build instructions](docs/build.md). To report a problem, use the [bug report form](https://github.com/djultra64/Max-Spin/issues/new/choose) and attach `MaxSpin.log`.

## Athlete packages

You can replace existing roster players with compatible local packages without rebuilding the game. Put each package in its numbered folder under `characters/` (1–16 for men, 17–32 for women) and restart Max Spin. Empty or invalid folders keep the original athlete, and your game files and saves stay unchanged. The download includes the tools and empty folders, but no athlete art. The [authoring guide](characters/AUTHORING.md) covers the folder structure, required files, validation and removal.

## Bringing the Xbox game to PC

The original game ties its menus, graphics and transitions to Xbox hardware. Max Spin recompiles the game code and connects it to a native PC runtime, adapting rendering, input and window management along the way.

That work includes coordinating the window across game modes, matching button prompts to each controller's actual layout, repositioning menu footers and stretching the loading artwork to 16:9 while preserving the ball's alignment. Prepared local resources carry these interface changes while keeping the original game files intact. More about [menus and loading screens](docs/graphics.md#menus-and-loading-screens).

## Credits and licensing

Max Spin integration and project work: **djultra64**. The original game remains the work of its respective creators and rights holders. This independent project is not affiliated with or endorsed by them.

Original project code is available under the [MIT license](LICENSE). Bundled dependencies retain their own licenses; see [third-party notices](THIRD_PARTY.md). The project license does not cover the original game. AI assistance is described in [AI_DISCLOSURE.md](AI_DISCLOSURE.md).
