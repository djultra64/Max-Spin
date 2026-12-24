# Graphics settings

Open **Graphics Options** from the game's Options menu. Save changes and restart Max Spin when prompted. A running session keeps a consistent graphics configuration while moving between modes.

The build includes nine common lighting, texture and reflection shaders.
Max Spin selects them automatically. Other materials still use the general
shader generator. To compare a rendering issue with the earlier path, set
`TOPSPIN_NATIVE_MATERIALS=0` before launching. Remove the variable for normal
play. This diagnostic leaves graphics preferences and saved players intact.
If a specialized shader fails to load, the renderer keeps using the
general shader for that material during the session.

Texture updates are grouped across the four texture slots. Use
`TOPSPIN_NATIVE_TEXTURES=0` for a comparison with individual updates.

| Setting | Behavior |
| --- | --- |
| Resolution | Selects a supported 16:9 rendering size. Available choices depend on the active renderer and antialiasing combination. |
| Antialiasing | Offers only combinations accepted by the renderer. The saved setting may reset to the game's antialiasing when changing to a size that cannot use the previous choice. |
| Sprite filter | Original, Super-xBR 2x, or Super-xBR 4x where the prepared sprite resources are available. It applies to selected 2D sprites, not all textures or the whole scene. |
| Window mode | Windowed or desktop fullscreen. Save and restart to apply. |
| Controller prompts | Auto, Xbox, PlayStation, or Nintendo. |
| Frame limit | Capped at 60 FPS. The original game requests 30 FPS for replays, match intros and scenes between points. |
| Replays and cutscenes | Choose the rate in RecompLauncher or the [settings file](#settings-file). |
| Game language | English, French or German. Set it in RecompLauncher or in the [settings file](#settings-file). It has no entry in Graphics Options. |

The default configuration is 1280 × 720, the game's antialiasing, original 2D filtering, a 60 FPS host cap, and windowed output. A frame cap is an upper bound; it does not guarantee that frame rate or prove correct gameplay timing.

Higher resolutions and antialiasing increase GPU and memory requirements. A settings label does not establish that every original render surface uses that size. Performance and visual compatibility vary by scene, and 90/120 FPS or unlimited gameplay with verified physics are not claimed.

### Spectators, plants and fences

These are flat cards, so more pixels alone do not smooth them.

- Each spectator is drawn as a figure of 64 × 128 pixels and then shown on a
  card. Max Spin draws the figures with the density of the canvas, up to six
  times larger. Set `RECOMP_FIGURE_DENSITY=0` to keep the original size.
- With 2×2 antialiasing, the edges of trees, seats and fences mix their
  texture's transparency into the four canvas pixels of each output pixel.
  Soft-edged cards such as flowers look the same, but their almost invisible
  border no longer hides what is drawn later behind them. This applies only in
  Exhibition and Career matches, and only when the window shows exactly half
  the canvas size. The players are not included, in play or in replays. The
  umpire, line judges and ball kids are not told apart, so the border of their
  hair may change. In Training and Online the edges stay as they were.
- Close up, the outline of such a card would still show the squares of its small
  texture. Where the texture is enlarged, Max Spin draws the outline along the
  direction of the edge instead, so slanted edges, stems and wires look
  straighter. It cannot add detail that the texture does not have, and it does
  not change pictures painted inside a card. Where the texture is not enlarged,
  as on most seats, nothing changes.
- `RECOMP_CUTOUT_AA=3` keeps the mixed edges without the new outlines, and
  `RECOMP_CUTOUT_AA=0` turns both off. `2` includes the players, for testing.

## Settings file

A portable install and [RecompLauncher](recomplauncher.md) both keep
`Settings/graphics.ini` under their own data folders. A Linux source checkout
defaults to `native-linux/cache/pc-preferences/graphics.ini`. Close Max Spin
before editing the file. To return to the defaults, back it up or rename it.
Leave `Saves` alone.

| Key | Values |
| --- | --- |
| `version` | `1`. Do not change it. |
| `resolution_height` | `720`, `900`, `1080`, `1440`, `1800` or `2160` |
| `aa` | `guest` for the game's antialiasing, or `ssaa2x2` at up to 1080p |
| `filter2d` | `original`, `superxbr2x` or `superxbr4x` |
| `frame_cap` | `60` |
| `window_mode` | `windowed` or `fullscreen` |
| `language` | `english`, `french` or `german`. Optional. Without it the game uses English. |
| `cinematic_fps` | `60` (default if omitted) or `original` (30 FPS). |

The `language` and `cinematic_fps` keys need v0.3.0 or newer. Saving Graphics
Options preserves both choices. Older versions reject an INI with either
key and use default graphics settings. Back up the file and remove both
lines before using it with an older version.

## Replays and cutscenes

In Exhibition and Career matches, Max Spin can present replays and scenes
between points at 60 FPS. The change is designed to keep the original speed
and has not been play-tested yet. Replays use the game's own interpolation
between samples. Crowd motion, arena effects, screen wipes and the characters
and cameras in scenes between points still advance in 30 steps per second, so
those scenes do not look smoother. Scoreboard digits and blinking use their
live-play rate.

Max Spin chooses a rate when each sequence starts. It uses recent rendering
times and returns to 30 FPS if the PC cannot keep up. The first replay of
each match runs at 30 FPS while Max Spin collects timings. If you skip it
early, the next one may run at 30 FPS too. Replays may stay at 30 FPS on
mid-range PCs, especially with several camera views. Match intros and scenes
in Training and Online stay at 30 FPS. Set `cinematic_fps=original` to keep
30 FPS throughout these sequences. Live play keeps its 60 FPS target.

For diagnostics, `TOPSPIN_SCENE_RATE=original` or `60` overrides the file.
`TOPSPIN_SCENE_RATE=force60` bypasses the performance check and can slow
playback on a busy PC. The experimental match intro requires the separate
`TOPSPIN_SCENE_RATE_INTRO=1` override with a 60 FPS setting. Remove these
overrides after diagnosis. See the [frame summary](troubleshooting.md#frame-summary).

## Menus and loading screens

Setup prepares private copies of the original menu layouts for 16:9. Footer
prompts move down 16 units of the game's layout and keep each button symbol next
to its label. Loading pictures fill the whole width, and the animated ball stays
aligned with the picture behind it. The original game files and your saves are
not changed. If the prepared copies are missing or damaged, run setup again.

## Internal resolution and presentation

The separate boot sequence displays the intro through Vulkan. A 640 × 480
movie keeps its 4:3 aspect ratio in the selected canvas. The image is removed
when you skip the movie or a new one starts. Menu clips use textured panels.
The standard menu start is unchanged. Set `TOPSPIN_PVIDEO=0` only to
diagnose boot playback without the video plane.

Choose 720p, 900p, 1080p, 1440p, 1800p or 2160p. SSAA 2×2 doubles each
dimension before presentation and is available up to 1080p. In a 1080p SSAA
session the primary canvas is 3840 × 2160. The size of the window and any
letterboxing are separate from that canvas.

At startup Max Spin checks the selected Vulkan adapter. It measures the
storage required for the menu, scene and replay targets, including depth
and the double-width menu image. If the selected mode exceeds the image
limits or the target pool, the renderer drops SSAA first, then tries the
largest lower preset that fits. The window size and saved preferences stay
unchanged. Graphics Options uses the same list of supported modes.

Look for `[RENDER-CONFIG]` in `Logs/MaxSpin.log` to see the requested and
active size after a fallback. If even the 720p set cannot fit, startup stops
before a scene is drawn. The target budget covers those attachments. Other
textures, the window and applications sharing the GPU also use memory.

The PC renderer keeps the selected vertical resolution across the main scene
and the 640 × 480 two-sample pass observed in Game. The latter still exposes
1280 × 480 sample slots to the original code. At 1440p its Vulkan image is
2560 × 1440. The 720p two-sample menu surface still uses double-width storage.
Small procedural textures and independent shadow maps retain their own dimensions.
The renderer cannot restore detail missing from prerecorded video or artwork.

The `[RASTER]` line in `Logs/MaxSpin.log` records changes in the source actually
presented, its drawing resolution, the canvas and the window viewport.
`[FRAME-PACING]` measures presentation requests accepted by Vulkan. A request
does not establish when the display showed a frame. `[FRAME-SUMMARY]` gives
frame times for each part of a session. See
[how to read it](troubleshooting.md#frame-summary).

The normal Vulkan path queues a frame as soon as the GPU has its drawing
commands. Each window image has its own completion signal. The renderer
waits for the drawing work before recycling the frame's buffers. If the
driver runs out of memory for those signals it waits on the CPU before
presenting that window until the next swapchain is created.

On the supported USA edition, the PC display queue wakes the drawing thread
directly. If the title changes its color curve, Vulkan applies it once to the
finished canvas before movie composition. The original canvas remains available
to the next draw. For a comparison with the previous queue reader, set
`TOPSPIN_NATIVE_SCANOUT=0` for a single launch. To keep the new reader and
compare the clock and its request handler, use `TOPSPIN_NATIVE_VBLANK=0`.
To compare just the request handler, use `TOPSPIN_NATIVE_FRAME_REQUESTS=0`.
The log entry `[DISPLAY] PC frame requests delivered` confirms direct
delivery of an eligible request to the clock thread. The first
`[DISPLAY] PC clock delivered` entry confirms that the direct path ran.
During a device transition or overlapping work the scheduler retains the
original callback order. The simulation still consumes 60 ticks per second.

For a timing comparison, `RECOMP_PRESENT_HOST_WAIT=1` forces that earlier
CPU wait. On Windows, `RECOMP_WIN32_TIMER_TAIL=0` disables the fine adjustment
at the end of the 60 Hz timer wait. These diagnostic overrides apply for
the current process and its children. Leave them unset for normal play.

Two more overrides help to compare the renderer. Max Spin normally checks an
unchanged compressed texture once per batch of drawing commands.
`RECOMP_TEXTURE_EPOCH=0` checks it on every use instead.
`RECOMP_FRAMES_IN_FLIGHT=2` lets the renderer prepare a frame while the GPU
finishes the previous one. It is experimental, off by default and needs about
132 MiB more memory. Set either one for a single launch.

The PC command producer signals the drawing thread when work arrives. To
compare the same scene with idle waits disabled, use `TOPSPIN_COMMAND_WAIT=0`.
To test the previous submission path, use `TOPSPIN_NATIVE_SUBMIT=0` by itself.
For a persistent Menu popup, `TOPSPIN_SCENE_TRACE=1` records focus, visible
scene names, modal state and the loading icon in `MaxSpin.log`. It is off by
default. The trace ends after 2,000 changes and contains no displayed text.
