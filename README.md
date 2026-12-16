https://github.com/user-attachments/assets/fa050e4f-2aa7-4cd5-9d32-646ec3d4edac

# Max Spin

<a href="https://recomplauncher.com/game/max-spin"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

**Top Spin for PC, rebuilt from the original Xbox game.** Max Spin is a native recompilation for **Windows and Linux**, maintained by **djultra64**, with modern graphics options and controls adapted to today's controllers.

## How to play

Use your own **Top Spin (USA) (En,Fr,De)** disc for the original Xbox,
MS-053. In RecompLauncher choose **Easy Setup**, select the **ISO**, then
choose **Play**. If you have a `.7z`, extract the ISO first. For a standalone
package, see [Getting started](#getting-started).

[![Max Spin Linux build — Exhibition court at 3840 × 2160](docs/images/max-spin-linux-4k.png)](docs/images/max-spin-linux-4k.png)

*Captured from our Linux build at 3840 × 2160. Click the image for full resolution.*

## What to expect in v0.2.2

Setup now accepts the full Redump image of **Top Spin (USA) (En,Fr,De)**.
Earlier versions only recognized a trimmed XISO and reported that
`default.xbe` differed from the original. See the [release notes](https://github.com/djultra64/Max-Spin/releases/tag/v0.2.2).

Version 0.2.1 fixed **Start Career** returning to the Player Creator after
changing a hairstyle or accessory in the Salon, or after using **Regenerate
player** several times. Your player is now saved and the world map opens. See the [release notes](https://github.com/djultra64/Max-Spin/releases/tag/v0.2.1).

## What to expect in v0.2.x

This update focuses on getting into a match and keeping your player after
a restart. Start with the default 720p window. Use **Start** on a controller
or **Enter** on the keyboard. After changing video settings, save them and
restart Max Spin. Keep your previous installation until you have confirmed
that your player loads in the new one.

On Linux, Exhibition can show stretched triangles on the integrated Radeon
in AMD Raphael processors. Use a dedicated GPU if available. We tested the
same court on a Radeon RX 9070 XT and a GeForce RTX 2060. Some multi-camera
replays run below 30 FPS. Online play and a full Career season remain
unverified. See [troubleshooting](docs/troubleshooting.md).

## Features

- **Native Windows and Linux builds** using SDL3 and Vulkan. An integrated or discrete GPU with Vulkan 1.1 or newer is required.
- **4K rendering and 16:9 widescreen**, including full-width loading artwork and corrected menu spacing.
- **60 FPS frame cap by default.**
- **Antialiasing and sprite filtering**, with Original, Super-xBR 2x and Super-xBR 4x options for supported 2D sprites.
- **Xbox, PlayStation and Nintendo Switch glyphs**, selected automatically from the active controller, with a manual family selector.
- **Controls mapped by action and physical position**, including Nintendo's A/B and X/Y layout, keyboard support and optional action remapping.
- **In-game Graphics Options** for resolution, antialiasing, sprite filtering, display mode and controller prompts.
- **Windowed and fullscreen output** with shared preferences across mode transitions. Windows and X11 keep the same window. Native Wayland opens a surface for each mode.
- **Separate save and graphics settings folders**, keeping personal progress independent of display preferences.

## Getting started

The bilingual wizard supports the USA disc in either installer language.

Use a package containing `recomplauncher.json` for [RecompLauncher Easy Setup](docs/recomplauncher.md). The older v0.1.4 packages predate this integration. For standalone installation, use a package with the bilingual wizard.

1. Download the package for your platform from [Releases](https://github.com/djultra64/Max-Spin/releases/latest).
2. Extract the entire archive, then open **MaxSpin.exe** on Windows or **MaxSpin.sh** on Linux. On Linux you can also mark the AppImage as executable and open it directly.
3. Select **Top Spin (USA) (En,Fr,De).iso**. If your disc image is inside a `.7z`, extract the `.iso` first. XISOs and extracted folders containing `default.xbe` also work. Choose the portable installation folder and click **Set up Max Spin**. When preparation finishes, click **Play**.

The portable installer includes everything needed to read the ISO. Game data, saves, settings and temporary files stay inside the folder you choose. See the [installation guide and disc checksums](docs/install.md) and [RecompLauncher support](docs/recomplauncher.md).

RecompLauncher keeps data together in `RECOMPLAUNCHER_DATA`. Manual `--prepare` and `--game` commands also accept that environment variable. For a fresh manual command-line setup without it, Windows uses `%LOCALAPPDATA%\MaxSpin` and Linux uses `$XDG_DATA_HOME/MaxSpin` (normally `~/.local/share/MaxSpin`).

See [controls](docs/controls.md), [graphics settings](docs/graphics.md) and [troubleshooting](docs/troubleshooting.md) for setup details. To compile the project yourself, follow the [source build instructions](docs/build.md).

## Athlete packages (Linux and Windows)

You can replace existing roster athletes with a compatible local package without
recompiling the game. Folders **1–16** address men and **17–32** address women.
The female allocation follows native database IDs; its visible selection order
still needs verification. Empty or invalid folders retain the original athlete.
This release includes the tools and empty folders; private custom athlete art
and original game resources are supplied separately by their owners.

The [complete authoring guide](characters/AUTHORING.md) explains the
folder structure, required files, validation, installation and rollback. Each
package requires `manifest.json`, both native Xbox outfit WADs, both model detail
levels, matching skeleton/material/texture dependencies, and native menu assets:

```text
characters/<number>/
  manifest.json
  outfit0.wad
  outfit1.wad
  shared/                 # optional typed GameIni replacements
```

Inside each outfit, preserve `playerlod00.ooo`, `playerlod01.ooo`, `textures/tex.pak`
and its original dependencies. Supply a posed card portrait (`vignette1.dds`,
256×256), a close face portrait (`vignettevisage.dds`, 64×64), and the scoreboard
name (`scorename.dds`, 128×16) using original native layouts. The scoreboard
lettering belongs inside both outfit WADs; the supplied helper uses the original
game font. Portrait source PNGs should be transparent, preferably 512×512. Copy
all original required members when assembling a native WAD; this is a minimum
structure, not permission to delete unknown dependencies.

From the package root:

```sh
python3 native-linux/tools/character_package_tool.py catalog
python3 native-linux/tools/character_package_tool.py template --assets assets --output-parent athlete-drafts --slot 17 --name "My athlete"
python3 native-linux/tools/character_package_tool.py validate --assets assets --packages characters
```

A template stays disabled as `manifest.template.json` until its compatibility
has been established and its manifest completed. The tool refreshes hashes and
validates complete packages and conflicts; it does not sculpt faces or convert
arbitrary PC models. The guide lists supported native formats and current
female-resource conversion limits. Never replace whole shared databases: use
the supported target-specific typed updates. Original assets and saves stay
unchanged. Both launchers automatically load the same numbered folders when a session starts. Windows uses the bundled preparation runtime, freezes only changed archives and verifies them in the native workers; it requires no separate Python, administrator access or filesystem links. Use `--characters PATH` with either launcher to choose another package directory.

The replay correction scales the original replay rectangles and camera aspect to
16:9 while retaining the original camera sequence and subviews. This release
includes the same runtime correction in Linux and Windows builds. The Linux
review has passed the user’s visual replay checks; the new Windows build is
verified by compilation and CPU contracts, without a new gameplay session.

Custom hair preparation retains both native low-detail mesh identities `02`
and `03` with the selected hairstyle. The original engine hides `02` at far
distance and `03` at middle distance. Keeping both prevents a change of hairstyle
or density as the camera moves; the package validator rejects missing or
mismatched integrated pairs. Texture preparation also preserves overall cutout
coverage in lower mip levels without changing base alpha or hair colors.
The user accepted the final Linux visual review. See
[the authoring guide](characters/AUTHORING.md) for male/female identifiers and
the repair helper. Diagnostic hair and crowd tracing remains off by default.

## Platform parity

Linux and Windows releases must provide the same user-facing features. The
shared [feature declaration](FEATURES.json) records both platforms and is checked
by `python tools/check_feature_parity.py`. Packaging refuses mismatched feature
sets or revisions. Platform-specific implementation changes must also pass
functional tests; a matching declaration alone is not proof of parity.

## Bringing the Xbox game to PC

The original game ties its menus, graphics and transitions to Xbox hardware. Max Spin recompiles the game code and connects it to a native PC runtime, adapting rendering, input and window management along the way.

That work includes coordinating the window across game modes, matching button prompts to each controller's actual layout, repositioning menu footers and stretching the loading artwork to 16:9 while preserving the ball's alignment. Prepared local resources carry these interface changes while keeping the original game files intact. More about the [UI and loading improvements](docs/ui-layout-20261025.md).

## Credits and licensing

Max Spin integration and project work: **djultra64**. The original game remains the work of its respective creators and rights holders. This independent project is not affiliated with or endorsed by them.

Original project code is available under the [MIT license](LICENSE). Bundled dependencies retain their own licenses; see [third-party notices](THIRD_PARTY.md). The project license does not cover the original game. AI assistance is described in [AI_DISCLOSURE.md](AI_DISCLOSURE.md).
