# Changelog

Notable changes to Max Spin. Dates are GitHub publication dates (UTC).

## [0.4.1] - 2027-01-02

### Changed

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
- The last player list stays visible while the matchup loads. This prevents
  the old grid and unassigned controller panels from flashing on screen.
- Frame diagnostics now report the spacing of all queued presentations,
  including interpolated frames, separately from original frames.

### Known issues

- Transitions can still pause while loading players or entering a match.
  A material outside the prepared set may compile the first time it appears.

## [0.4.0] - 2027-01-01

### Added

- Windows and Linux share a two-list men's Exhibition singles selector,
  comparison stars, player names and flags loaded from the player's own game.
- Additive athlete patches can supply two outfits per player in slots 1–16.
  Both platforms validate and reconstruct the same resources at session start.
  The next start can reuse the validated roster when its inputs match.
- RecompLauncher continues to use Open Mods Folder for manual ZIP extraction.

### Fixed

- Extended the menu stripes and the Exhibition introduction bar to the frame
  edges and corrected the venue video bounds.
- Kept disc UI reads compatible with Windows session validation.
- Fixed Windows error 74 when starting a match with the roster locked.
- Check the Linux game and setup libraries against the declared glibc minimum
  during packaging.

## [0.3.1] - 2026-12-26

### Fixed

- The Windows and Linux downloads now declare **Straight to Game** in the
  [RecompLauncher profile](recomplauncher.json). Play already started the game
  directly after Easy Setup, but the profile was missing that information.

## [0.3.0] - 2026-12-26

### Added

- Game language setting for English, French and German, the three languages
  on the USA disc. Menus added for PC stay in English.
- RecompLauncher settings for keyboard remapping, vibration strength, stick
  dead zones and game language.
- RecompLauncher action to clear the shader cache, and system requirements
  on the game page.
- `Settings/controls.ini` for keyboard bindings, vibration strength and dead
  zones. It also works in standalone copies on Windows and Linux.
- SSAA 2×2 at 1440p, 1800p and 2160p. At 2160p the game draws on a
  7680 × 4320 canvas. RecompLauncher and Graphics Options offer SSAA at all
  six resolutions. If the graphics card does not have enough memory, Max Spin
  drops SSAA first and then lowers the resolution for that session.
- Smoother edges on plants, fences and similar flat cards in Exhibition and
  Career matches, with SSAA 2×2. On plants very close to the camera the outline
  is also straighter. At normal distance, or with 1080p output, that makes no
  visible difference. Set `RECOMP_CUTOUT_AA=0` for the old look.
- **Frame interpolation** in RecompLauncher and **Interpolation** in Graphics
  Options. Adaptive can add frames to the opening pan, player entrances,
  scenes between points, replays and Training results. The game keeps its
  original timing. Some shots still run at 30 FPS.
  Interpolated replays add one refresh of video delay and may still look
  uneven. See [frame interpolation](docs/graphics.md#frame-interpolation).
- New profiles created by Max Spin select Adaptive. Existing files keep
  their choice, including Pan only when `interpolation` is absent.
  `cinematic_fps` remains available for diagnostics in `Settings/graphics.ini`.
- `MaxSpin.log` has separate frame summaries for live play, scenes between
  points and replays, GPU times, and a line for each scene and replay.
- `MaxSpin.log` tells how many images per second reached the display and how long
  each one waited, on graphics drivers that can report it.
- The release version appears in the setup window and in `MaxSpin.log`.
- Bug report form on GitHub.

### Changed

- On Windows and Linux, supported drivers report when an extra queued image
  adds a refresh of delay. The game clock stays independent by default.
  Experimental steering can cost up to 100 ms of game time per worker.
  See [display timing](docs/troubleshooting.md#display-timing-and-game-speed).
- After a hitch the 60 Hz clock of the game goes back to its beat. Before, each hitch
  moved it against the display, and images could wait longer or be shown twice until
  the next one.
- The renderer does less repeated texture and material work per frame and
  saves pipeline cache snapshots in the background.
- In automated play sessions, live play stayed at 60 images per second. On
  Windows with a GeForce RTX 2060 6 GB, at 1920 × 1080 with SSAA 2×2, 0.12% of
  the images were late, and 99% took 17.00 ms or less. On Linux with a Radeon
  RX 9070 XT, at 3840 × 2160 with SSAA 2×2, 0.07% were late. These measurements
  predate the final interpolation, Career and window changes. Each figure
  comes from one PC, and the Linux session ran without a real display.
- On Windows, `MaxSpin.log` is written line by line and by a separate thread. It
  used to be written one character at a time by the parts of the game themselves.
  What the game wrote stays in the file even if its process is killed.
- On Windows, XAudio2 mixes the sound with one thread instead of 32.
- The game reads several display and diagnostic settings once instead of many
  times per frame.
- Spectators are drawn with the density of the canvas, up to six times larger
  than before. Set `RECOMP_FIGURE_DENSITY=0` for the old look.
- A canvas larger than the window is reduced with an area filter, so every
  pixel counts.
- Max Spin starts in fullscreen in Steam Deck Game Mode.
- Big Picture starts Max Spin in fullscreen the first time you play. After
  that, your saved display mode is used.
- Shaders, pipelines and textures that a scene needs for the first time are made
  by up to six threads while the game draws. When the players walk on, the
  picture used to stand still for up to half a second the first time, and for
  up to a tenth of a second in every match. On the Linux test PC the first
  pause is now about a tenth of a second and the later ones are gone. This was
  not measured on Windows. Set `TOPSPIN_HELPERS=0` to turn the threads off.

### Fixed

- Replays discard an extra image if the window refuses it or the previous
  original is lost. Interpolation also skips repeated animation steps and
  checks each player's shadow separately in split views.
- Adaptive follows the racket, ball, trail and shadows in compatible replay
  shots. It checks each camera view separately and gives the original image
  priority when the next display deadline is too close.
- Moving a window to another monitor can restore interpolation after display
  delays. The new monitor must confirm six consecutive originals on time.
- Matches no longer stop for half a second when a sound that has just been cut off
  starts again. This could happen about once per match.
- The Player Creator no longer closes or freezes after you look through many
  DNA samples ([#5]).
- Hair and hats show correctly in the Salon after you change the style. In
  v0.2.x the player could turn bald, and hair and hats could be flat black. The
  game copies their textures, and Max Spin did not carry out those copies.
- Opening a tournament from the Career world map no longer closes the game, as
  it did in v0.2.x. Two separate faults ended it, the second right behind the
  first. On Linux, a tournament in Lisbon was played through its quarterfinal and
  back to the map, along with a coach lesson and a sponsor match. The player was
  saved and continued after a restart.
- The Career world map is drawn with the right 16:9 projection. Its black
  opening sheet covers the whole screen, and the region title is no longer
  too wide.
- Inset views in replays no longer jump to half their size when they reach the
  edge of the screen.
- With `interpolation=on`, a replay can try again sooner when the cost estimate
  alone kept an extra image off the GPU. Max Spin also checks the remaining
  time before showing the last replay image when play resumes or a menu opens.
- At some camera changes the original game hides or moves the players one or
  two images before it moves the camera. In scenes between points, and when a
  scene or replay ends, Max Spin now repeats the previous image instead. After
  a full replay, its last view stays for about 0.1 seconds before play resumes.
  Set `TOPSPIN_SCENE_HOLD=0` to turn this off.
- Corrected the order in which the renderer reports its progress to the game.
  In rare cases the game could miss it and the picture stopped for good. This
  was seen once, in the main menu, and all earlier versions have the same code.
  It did not happen in 59 passes through the main menu with the correction, 28 on
  Linux and 31 on Windows. That cannot prove that such a rare fault is gone.
- On Windows, a change of game mode no longer shows a white window, or the
  desktop in fullscreen, for about a second. The last image now stays until the
  next mode has one, in a window and in fullscreen. If that image cannot be
  kept, the game shows black instead, and `MaxSpin.log` says why. The change
  itself still takes a little over a second.
- Closing the window on Windows ends every part of the game, and waits for the
  graphics driver on exit have a limit.
- Disc errors name the last file that could not be read.
- `MaxSpin.log` records where a crash happened, which controller is in use and
  why a created player was not saved.
- Setup explains a wrong ISO path, a full disk (with the space needed and
  available), OneDrive folders and paths that are too long.
- Setup accepts paths pasted with quotation marks, and the folder picker no
  longer starts in a folder that setup rejects.
- Linux standalone copies show an error when the game cannot start.
- On Linux, a second copy can no longer open the same saves at the same time.
  Windows already prevented this.
- `MaxSpin.log` records the exit status when a game mode stops unexpectedly.

### Known issues

- Exhibition can show stretched triangles on the integrated Radeon in AMD
  Raphael processors under Linux.
- A 6 GB graphics card cannot hold the 7680 × 4320 canvas. With 2160p and
  SSAA 2×2 selected, it uses 2160p with the game's antialiasing.
- Seat rims and some flowers still look stepped, because the steps are painted
  in the original textures. The players' hair, Training and Online keep their
  original edges.
- The very first walk-on after installing can pause once for about a tenth of a
  second while shaders are compiled, longer on slower processors.
- The help page opened from the Career world map stays bright and its prompts
  overlap, as in the original game.
- The "1P" flag over a player can collapse for one or two images, and a scene can
  show one image of the next shot just before play. Both were seen rarely, also
  in earlier development builds.
- After a full replay, its last view stays for about 0.1 seconds.
- In the Player Creator, each new player takes more graphics memory until the
  limit for drawing surfaces is reached. Max Spin then reuses that memory. No
  visible fault was seen.
- `RECOMP_FRAMES_IN_FLIGHT=2` is optional and off by default. It prepares an
  image while the graphics card finishes the previous one, which made the pace a
  little more regular in test sessions. It is less tested, and its effect on
  input delay was not measured.
- The game stays at 60 images per second on a 120 Hz output. This was tried only
  on Linux with a virtual output. Steam Deck Game Mode has not been checked with
  this version.
- Sound was checked with level meters and recordings, not by ear.
- With native Wayland, each game mode opens its own window, so one closes and
  another opens at a change of mode. X11, the default where it is available, and
  Windows keep one window.
- Most of Career has not been played: the other tournaments and regions, the
  higher classes, most coaches and the later sponsor events. If the game closes
  there, please report it with `MaxSpin.log`.
- French, German, online play and a full Career season have not been verified.

## [0.2.2] - 2026-12-16

### Fixed

- Setup accepts the untouched full Redump USA image as well as a trimmed
  XISO ([#4]).

## [0.2.1] - 2026-12-16

### Fixed

- Start Career no longer returns to the Player Creator after Salon changes or
  repeated use of Regenerate player ([#6]).

## [0.2.0] - 2026-12-13

### Added

- RecompLauncher Easy Setup, a Linux AppImage and an English/Spanish installer.
- Setup from an extracted disc folder.

### Fixed

- Player-one activation at Press Start, and input after regaining focus.
- New Career players load after a restart.
- Restart after changing graphics settings, and accented Windows paths.
- Purple rectangles on strong shots, and widescreen loading screens.
- Missing function that crashed the disc error screen ([#3]).

## [0.1.4] - 2026-10-31

### Added

- Portable graphical ISO installer with a bundled runtime for Windows and
  Linux.

## [0.1.3] - 2026-10-26

### Added

- Athlete packages on Windows, matching Linux, and a release check that both
  platforms offer the same features.

## [0.1.2] - 2026-10-26

### Added

- Local athlete packages on Linux (32 slots).

### Fixed

- 16:9 replay framing and distance-dependent hairstyle changes.

## [0.1.1] - 2026-10-25

### Fixed

- Footer prompt spacing and full-width loading artwork.
- First-start guidance on Linux.

## [0.1.0] - 2026-10-24

- First native preview for Windows and Linux (prerelease).

[0.4.1]: https://github.com/djultra64/Max-Spin/compare/v0.4.0...v0.4.1
[0.4.0]: https://github.com/djultra64/Max-Spin/compare/v0.3.1...v0.4.0
[0.3.1]: https://github.com/djultra64/Max-Spin/compare/v0.3.0...v0.3.1
[0.3.0]: https://github.com/djultra64/Max-Spin/compare/v0.2.2...v0.3.0
[0.2.2]: https://github.com/djultra64/Max-Spin/compare/v0.2.1...v0.2.2
[0.2.1]: https://github.com/djultra64/Max-Spin/compare/v0.2.0...v0.2.1
[0.2.0]: https://github.com/djultra64/Max-Spin/compare/v0.1.4...v0.2.0
[0.1.4]: https://github.com/djultra64/Max-Spin/compare/v0.1.3...v0.1.4
[0.1.3]: https://github.com/djultra64/Max-Spin/compare/v0.1.2...v0.1.3
[0.1.2]: https://github.com/djultra64/Max-Spin/compare/v0.1.1...v0.1.2
[0.1.1]: https://github.com/djultra64/Max-Spin/compare/v0.1.0...v0.1.1
[0.1.0]: https://github.com/djultra64/Max-Spin/releases/tag/v0.1.0
[#3]: https://github.com/djultra64/Max-Spin/issues/3
[#4]: https://github.com/djultra64/Max-Spin/issues/4
[#5]: https://github.com/djultra64/Max-Spin/issues/5
[#6]: https://github.com/djultra64/Max-Spin/issues/6
