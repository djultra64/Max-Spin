# Max Spin

<a href="https://recomplauncher.com/game/max-spin"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

**Top Spin for PC, rebuilt from the original Xbox game.** Max Spin is a native recompilation for **Windows and Linux**, maintained by **djultra64**, with modern graphics options and controls adapted to today's controllers.

This project was created with AI assistance. If that's not your cup of tea, feel free to move along.

## How to play

Use your own **Top Spin (USA) (En,Fr,De)** disc for the original Xbox,
MS-053. In RecompLauncher choose **Easy Setup**, select the **ISO**, then
choose **Play**. If you have a `.7z`, extract the ISO first. For a standalone
package, see [Getting started](#getting-started).

[![Max Spin Linux build — Exhibition court at 3840 × 2160](docs/images/max-spin-linux-4k.jpg)](docs/images/max-spin-linux-4k.jpg)

*Captured from our Linux build at 3840 × 2160. Click the image for full resolution.*

## What's new in v0.4.1

- Exhibition now uses the list selector for men's and women's singles and
  doubles. In doubles, each column shows one team. The comparison follows
  the active player on each side.
- Men's doubles accepts the same additive athlete mods as singles. The eight
  existing downloads still work and keep the original roster available.
- Fixed stretched triangles on the integrated Radeon in AMD Raphael processors.
  The fix activates automatically.
- Setup and RecompLauncher prepare common Vulkan shaders and pipelines before
  the first match on supported GPUs. Replays can start without waiting for
  the first interpolated frame.

## Highlights from v0.4.0

- Men's Exhibition singles has two scrolling lists. Compare Serve, Forehand,
  Backhand and Volley using Mastery, Power, Accuracy or Angle.
- New additive mods keep all 16 original men selectable. Custom jumps to the
  first import. Career and Random stay in the list.
- The menu stripes and court introduction bar reach the screen edges.

## Highlights from v0.3.1

The Windows and Linux packages now tell RecompLauncher that Max Spin supports
**Straight to Game**. After Easy Setup, press **Play** once to start the game
without opening a second launcher. Existing saves and settings stay in place.

## Highlights from v0.3.0

- **Adaptive interpolation** is on for new profiles. It can add frames to
  camera pans, player entrances, scenes between points, replays and Training
  results while preserving the original game speed. Existing profiles keep
  their settings. See [frame interpolation](docs/graphics.md#frame-interpolation).
- **Player Creator:** looking through many DNA samples no longer makes the
  game close or freeze. Hair and hats show correctly in the Salon after you
  change the style.
- **Sharper picture:** SSAA 2×2 now works at every resolution, up to a
  7680 × 4320 canvas for a 4K screen. Spectators are drawn in more detail, and
  in matches the edges of plants and fences look smoother.
- **Career:** opening a tournament no longer closes the game, as it did in
  v0.2.x. The world map, its title and its opening transition now fit a 16:9
  screen.
- **Windows:** the game window no longer turns white, or shows the desktop in
  fullscreen, between the menu, a match and Career.
- **Scenes and replays:** at some camera changes the original game hides or
  moves the players a moment too early. Max Spin now keeps the previous image
  on instead, so players no longer go missing when a scene or replay ends. Inset
  views in replays keep their size at the edge of the screen.
- The renderer does less repeated texture and material work per frame.
- **Languages:** play in English, French or German, the three languages on
  the USA disc.
- **Controls:** remap the keyboard and adjust vibration and stick dead zones
  from RecompLauncher or a settings file.
- **Setup:** errors now say what went wrong and what to do about it.

The [changelog](CHANGELOG.md) has the full list, including earlier versions.

## Known limitations

- [Adaptive interpolation](docs/graphics.md#frame-interpolation) can bring
  player entrances, replays and scenes between points up to 60 FPS. Some
  shots still play at 30. Interpolated replays add one refresh of video delay.
- SSAA 2×2 at 4K needs more memory than a 6 GB graphics card can give it.
  Max Spin then uses 4K with the game's antialiasing.
- Some edges still look stepped, such as seat rims and some flowers, because
  the steps are painted in the original textures. The players' hair, Training
  and Online keep their original edges.
- Loading the players and starting a match can still cause a pause. The first
  use of a material outside the prepared set may also briefly interrupt play.
- Rarely, the "1P" flag over a player collapses for one or two images, or a scene
  shows one image of the next shot just before play.
- French and German have not been verified in play. Menus added for PC, such as
  Graphics Options, stay in English.
- Most of Career has not been played. One tournament in Lisbon, a coach lesson and
  a sponsor match were tried on Linux. The other tournaments, the higher classes
  and a full season are unverified.
- Online play has not been verified.

The [changelog](CHANGELOG.md) lists the other known issues. See
[troubleshooting](docs/troubleshooting.md) for workarounds. When you update, keep
your previous installation until your player loads in the new one.

## Features

- **Native Windows and Linux builds** using SDL3 and Vulkan. You need an integrated or discrete GPU with Vulkan 1.1 or newer.
- **Setup from your own disc image**, with a wizard in English and Spanish. It accepts a full ISO, an XISO or an extracted folder, and needs no other downloads.
- **RecompLauncher support**, including Easy Setup, game settings, save backups and shortcuts to the saves, logs and athlete folders.
- **Rendering up to 4K, or 7680 × 4320 with supersampling, in 16:9 widescreen**, including full-width loading artwork and corrected menu spacing.
- **Live play targets 60 FPS.** Adaptive interpolation can add frames to slower scenes without speeding up the game.
- **Antialiasing and sprite filtering**, with Original, Super-xBR 2x and Super-xBR 4x options for supported 2D sprites.
- **In-game Graphics Options** for resolution, antialiasing, sprite filtering, interpolation, display mode and controller prompts.
- **Windowed and fullscreen output** with shared preferences across mode transitions. Windows and X11 keep the same window. Native Wayland opens a surface for each mode.
- **English, French and German game language.**
- **Xbox, PlayStation and Nintendo Switch button prompts**, chosen automatically from the active controller or by hand.
- **Controls mapped by action and physical position**, including Nintendo's A/B and X/Y layout, with keyboard remapping and adjustable stick dead zones.
- **Controller vibration** with adjustable strength.
- **Career and player saves** that carry over between sessions and stay separate from graphics settings.
- **Athlete packages** to add or replace players without rebuilding the game.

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

[Download all eight players](https://github.com/djultra64/Max-Spin/releases/download/v0.4.1/MaxSpin-Athletes.zip) or [choose individual players](https://github.com/djultra64/Max-Spin/releases/tag/v0.4.1). The pack adds Roger Federer, Rafael Nadal, Novak Djokovic, Andre Agassi, Boris Becker, John McEnroe, Cédric Pioline and Tommy Haas. Back up any existing mods in slots 9–16 before extracting the archive.

Use **Open Mods Folder** in RecompLauncher and extract your mod directly there. Version 2 packages add players to men's Exhibition singles and doubles. Version 1 packages keep their replacement behavior. Put each package in its numbered folder under `characters/` (1–16 for men, 17–32 for women) and restart Max Spin. Empty or invalid folders keep the original athlete, and your game files and saves stay unchanged. The base game download includes the loader and empty mod folders. The [authoring guide](characters/AUTHORING.md) covers the folder structure, required files, validation and removal.

## Bringing the Xbox game to PC

The original game ties its menus, graphics and transitions to Xbox hardware. Max Spin recompiles the game code and connects it to a native PC runtime, adapting rendering, input and window management along the way.

That work includes coordinating the window across game modes, matching button prompts to each controller's actual layout, repositioning menu footers and stretching the loading artwork to 16:9 while preserving the ball's alignment. Prepared local resources carry these interface changes while keeping the original game files intact. More about [menus and loading screens](docs/graphics.md#menus-and-loading-screens).

## Credits and licensing

Max Spin integration and project work: **djultra64**. The original game remains the work of its respective creators and rights holders. This independent project is not affiliated with or endorsed by them.

Original project code is available under the [MIT license](LICENSE). Bundled dependencies retain their own licenses; see [third-party notices](THIRD_PARTY.md). The project license does not cover the original game. AI assistance is described in [AI_DISCLOSURE.md](AI_DISCLOSURE.md).
