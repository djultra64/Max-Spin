# Changelog

Notable changes to Max Spin. Dates are GitHub publication dates (UTC).

## [0.3.0] - 2026-12-XX

### Added

- Game language setting for English, French and German, the three languages
  on the USA disc. Menus added for PC stay in English.
- RecompLauncher settings for keyboard remapping, vibration strength, stick
  dead zones and game language.
- RecompLauncher action to clear the shader cache, and system requirements
  on the game page.
- `Settings/controls.ini` for keyboard bindings, vibration strength and dead
  zones. It also works in standalone copies on Windows and Linux.
- **Replays and cutscenes** in RecompLauncher. In Exhibition and Career
  matches, replays can run at 60 FPS when your PC keeps up. The first replay
  of each match runs at 30 FPS. Scenes between points can be shown at 60 FPS,
  but their characters and cameras keep the original 30 steps per second, so
  they do not look smoother. The change is designed to keep the original
  speed and has not been play-tested yet. Use `cinematic_fps=original` in
  `Settings/graphics.ini` to keep 30 FPS.
- `MaxSpin.log` records the rate choice and separate frame summaries for
  live play, scenes between points, replays and startup.
- The release version appears in the setup window and in `MaxSpin.log`.
- Bug report form on GitHub.

### Changed

- The renderer does less repeated texture and material work per frame and
  saves pipeline cache snapshots in the background.
- {{PERF_RESULT}}
- Max Spin starts in fullscreen in Steam Deck Game Mode.
- Big Picture starts Max Spin in fullscreen the first time you play. After
  that, your saved display mode is used.

### Fixed

- The Player Creator no longer closes or freezes after you look through many
  DNA samples ([#5]).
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
- Match intros and scenes in Training and Online stay at 30 FPS.
- Replays may stay at 30 FPS on mid-range PCs, especially with several camera
  views.
- Online play and a full Career season have not been verified.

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
