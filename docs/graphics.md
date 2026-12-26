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
| Interpolation | Adaptive, Pan only or Off. See [frame interpolation](#frame-interpolation). |
| Game language | English, French or German. Set it in RecompLauncher or in the [settings file](#settings-file). It has no entry in Graphics Options. |

New profiles use 1280 × 720, the game's antialiasing, original 2D filtering, Adaptive interpolation and windowed output. The host caps presentation at 60 FPS. Actual frame rates depend on the scene, hardware and display.

Higher resolutions and antialiasing increase GPU and memory requirements. A settings label does not establish that every original render surface uses that size. Performance and visual compatibility vary by scene. Live play does not go above 60 FPS.

### Spectators, plants and fences

These are flat cards, so more pixels alone do not smooth them.

- Each spectator is drawn as a figure of 64 × 128 pixels and then shown on a
  card. Max Spin draws the figures with the density of the canvas, up to six
  times larger. Set `RECOMP_FIGURE_DENSITY=0` to keep the original size.
- With SSAA 2×2, the edges of trees, seats and fences mix their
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
  as on most seats, nothing changes. You can see the difference on plants very
  close to the camera, for example in a replay. At normal distance, or with 1080p
  output, there is none to see.
- Seat rims and some flowers still look stepped. Those steps are painted in the
  original textures.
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
| `aa` | `guest` for the game's antialiasing, or `ssaa2x2` |
| `filter2d` | `original`, `superxbr2x` or `superxbr4x` |
| `frame_cap` | `60` |
| `window_mode` | `windowed` or `fullscreen` |
| `language` | `english`, `french` or `german`. Optional. Without it the game uses English. |
| `cinematic_fps` | Legacy diagnostic setting. `60` (default if omitted) or `original`. No visible effect in a match. |
| `interpolation` | `on` for Adaptive, `pan` for Pan only or `off`. Max Spin writes `on` when creating a profile. An older file without the key keeps `pan`. |

The `language`, `cinematic_fps` and `interpolation` keys need v0.3.0 or newer.
Saving Graphics Options preserves the three choices. Older versions reject an
INI with any of these keys and use default graphics settings. Back up the file
and remove the lines before using it with an older version.

## Frame interpolation

Choose **Options → Graphics Options → Interpolation** in Max Spin or
**Video → Frame interpolation** in RecompLauncher. Save and restart the
whole application. Switching from a match to the menu keeps the current
session's settings.

| Mode | Where Max Spin tries to draw an extra frame |
| --- | --- |
| Adaptive | Opening camera pans, player entrances, scenes between points, match replays and Training result animations |
| Pan only | Opening camera pans in matches and Training |
| Off | Nowhere |

Adaptive aims for 60 FPS by drawing an image halfway between two originals.
Live play keeps its own 60 FPS target. A busy scene can stay at 30 FPS
when time or graphics memory runs short. The renderer checks again as the
scene changes. Interpolated replays add about 16.7 ms of video delay at 60 Hz.
Motion quality still needs verification across matches and graphics cards.

In Training, the camera can move while the court loads and while the game
waits for input. Each part starts with an original frame. The renderer
needs two complete views of the court in the same part to add a frame.
It leaves the prompts and the timing of the lesson alone. A short load can
finish before there is a pair to use.

Adaptive also covers the moving part of a Training victory or defeat.
The final still image keeps its original duration. A pause, a camera cut
or a change in the lights casting the player's shadow can break a pair.
The next complete shot can start a new one.

In a replay, Max Spin can finish the original image and estimate that the
extra one would miss its turn. If there is still time to spare, it skips at
most two further updates before checking the estimate again. A real timeout
or an overrun still calls for a longer pause. Live play skips the extra clock
lookups once the transition is complete.

If the display reports a late image, Max Spin can pause interpolation for six
game updates to let the queue drain. Another late image already in that queue
counts in the log without restarting the pause. A separate miss can stop
interpolation for the rest of the scene. A delay caused by drawing the extra
image stops interpolation in the scene immediately.

If only the display reported delays, moving the window to a different
monitor can allow one retry in the same scene. Max Spin waits for six
consecutive originals to reach the new screen on time. Resizing the window
on the same monitor does not trigger a retry. In a replay, the next extra
image may have to wait for a camera cut.

The window must support replacing an image before it appears on screen
(`present_mode=MAILBOX` or `IMMEDIATE` in `MaxSpin.log`). Interpolation
needs at least three window images. Replays need four so the game can
reserve the original. Max Spin requests them when opening a match with
replay interpolation enabled. If the driver provides fewer images, the
affected scenes keep their normal timing. A display curve, video or
overlay can also prevent interpolation.

The renderer checks each pair of original images before adding one. A cut,
pause or repeated animation step breaks the pair. Interpolation can resume
with the next two matching steps. When a window is hidden or resized, a
pending replay image for the old window is discarded. The original game
clock keeps running at its usual rate.

The extra pictures use up to 190 MiB of graphics memory when the
game is drawn at 3840x2160 (1080p with SSAA) and up to 665 MiB at 7680x4320 (4K
with SSAA). They only use what the game leaves of the limit for drawing surfaces
and give it back when the game needs it. Without room, `MaxSpin.log` says so
once and the scene plays at 30.

In an interpolated replay, Max Spin reserves the game's usual display slot for
the extra image and schedules the original one refresh later. This adds about
16.7 ms of video delay relative to the sound at 60 Hz. The delay applies to the
whole shot, even when some extra images are skipped. The image before the
replay stays one refresh longer. On a fixed display near 60 Hz,
Max Spin uses the driver's timing reports to aim for a 4 ms margin before
refresh. It can increase that target to 8 ms within the replay. Each replay
starts with a fresh estimate. Max Spin discards unreliable timing predictions.
Changing displays cancels an extra image prepared for the previous display.
When play resumes or you open the pause menu, Max Spin checks the time left
before showing the last replay image. The next original image takes priority.
If the window cannot keep an image for later, the rest of that shot plays
at 30 FPS.
`TOPSPIN_INTERP_REPLAY=0` leaves replays at 30.

The image right after a cut stays for two refreshes. Some of the crowd, light and
overlays still change 30 times per second, and so does the position of a small
view in a replay while it comes in or grows. What it shows moves at 60, except
in the step in which it cuts, or if the game does not say which view it is.

In a replay, the renderer checks the ball, its ground shadow and the
standard trail together. The trail follows the recorded path through a
bounce. If one of its ten copies is missing or the camera changes abruptly,
the group keeps its original position. Special trails and the flash at
impact use the game's own timing.

## Replays and cutscenes

The game updates replays, match intros and scenes between points 30 times
per second. At 60 Hz each original covers two refreshes. When the
[interpolation mode](#frame-interpolation) allows it, Max Spin draws a
second picture for one of those refreshes without adding a game update.

`cinematic_fps` has no visible effect in a match. The two values change only
the reason written to `MaxSpin.log`. The separate `interpolation` setting
controls the extra images.

At some camera changes the original game hides or moves the players one or two
images before it moves the camera. Max Spin repeats the previous image there, in
scenes between points and when a scene or replay ends. After a full replay, its
last view stays for about 0.1 seconds before play resumes. This does not delay the
game or your input. Set `TOPSPIN_SCENE_HOLD=0` to see every original image. See
[what the log says about it](troubleshooting.md#replays-and-scenes).

## Menus and loading screens

Setup prepares private copies of the original menu layouts for 16:9. Footer
prompts move down 16 units of the game's layout and keep each button symbol next
to its label. Loading pictures fill the whole width, and the animated ball stays
aligned with the picture behind it. The original game files and your saves are
not changed. If the prepared copies are missing or damaged, run setup again.

## Career world map

The map is drawn with a 16:9 projection. Its black opening sheet covers the
whole screen, and the region title has the same letter shape as the other text.
The help page opened from the map stays bright and its prompts overlap, as in
the original game. Set `TOPSPIN_CAREER_MAP=0` to turn the corrections off.

## Internal resolution and presentation

The separate boot sequence displays the intro through Vulkan. A 640 × 480
movie keeps its 4:3 aspect ratio in the selected canvas. The image is removed
when you skip the movie or a new one starts. Menu clips use textured panels.
The standard menu start is unchanged. Set `TOPSPIN_PVIDEO=0` only to
diagnose boot playback without the video plane.

Choose 720p, 900p, 1080p, 1440p, 1800p or 2160p. SSAA 2×2 doubles each
dimension before presentation and is available at all six. In a 1080p SSAA
session the primary canvas is 3840 × 2160, and in a 2160p session it is
7680 × 4320. The size of the window and any letterboxing are separate from that
canvas. An exact reduction by half uses a linear filter. Other reductions
from canvases taller than 1080 lines use an area filter when available.
If the driver cannot create it, original and interpolated frames use the
same linear filter. The log reports the fallback under `[OUTPUT]`.
`reduce_failed` counts images using that fallback. A single allocation
failure can affect several images.

At startup Max Spin checks the selected Vulkan adapter. It measures the
storage required for the menu, scene and replay targets, including depth
and the double-width menu image. If the selected mode exceeds the image
limits or the target pool, the renderer drops SSAA first, then tries the
largest lower preset that fits. The window size and saved preferences stay
unchanged. Graphics Options uses the same list of supported modes.

The largest canvas needs about 1.6 GB for these targets. The budget is a
quarter of the video memory, so a 6 GB card cannot hold it. With 2160p and
SSAA selected, such a card draws 3840 × 2160 with the game's antialiasing.

In the Player Creator, each new player adds surfaces until that budget is full.
Max Spin then reuses the memory of surfaces that the game has already released.
No visible fault was seen when this happened.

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
finishes the previous one. It is optional, off by default and needs about
132 MiB more memory. In test sessions on both systems it made the pace a little
more regular and showed no picture fault of its own. It is less tested than the
default: input delay, minimizing the window and changing the window mode were not
checked with it. Set either one for a single launch. The full list of variables
is under [diagnostic switches](troubleshooting.md#diagnostic-switches).

The PC command producer signals the drawing thread when work arrives. To
compare the same scene with idle waits disabled, use `TOPSPIN_COMMAND_WAIT=0`.
To test the previous submission path, use `TOPSPIN_NATIVE_SUBMIT=0` by itself.
For a persistent Menu popup, `TOPSPIN_SCENE_TRACE=1` records focus, visible
scene names, modal state and the loading icon in `MaxSpin.log`. It is off by
default. The trace ends after 2,000 changes and contains no displayed text.
