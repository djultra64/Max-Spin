# Troubleshooting

Find your problem below. If it isn't listed, see
[reporting a problem](#reporting-a-problem).

## Setup

### The ISO or the game folder cannot be prepared

Extract the archive first if the file ends in `.7z`. Choose **Top Spin (USA)
(En,Fr,De).iso** for the original Xbox. The European edition can have the
same languages and file size. Compare the [disc identifiers](install.md#checking-the-disc).
An extracted USA disc folder with `default.xbe` also works.

Choose a new or empty folder that you can write to, outside the downloaded
package. Use a normal local folder with a short path, for example
`C:\MaxSpin`. OneDrive and other redirected folders can stop setup, and
long Windows paths can too. If there is not enough room, the message shows
how much space is needed and how much is free.

If v0.2.1 or older says **This file differs from the original: default.xbe**
for the full Redump image, the ISO is fine. Those versions only recognized the
executables of a trimmed XISO. Use v0.2.2 or newer.

### Upgrading from an older standalone build

Use a new folder for the new version. Keep the original installation and
its Saves folder. In the new copy, save a test player, close the game, open
it again and confirm **Career → Continue Career**. A save from an older
version that never wrote the player data may be incomplete. Do not overwrite
your only copy while troubleshooting.

## Starting the game

### Vulkan cannot start

Max Spin requires an integrated or discrete GPU that supports Vulkan 1.1 or
newer. For exit code 123, check the graphics driver for the display you
are using. Open **Logs** and look for `[PC-GPU]` in `MaxSpin.log`. It names
the selected adapter and driver, or records why no adapter was selected.
Keep the log before trying again. Your saves and the ISO can stay in place.

For exit code 124, Vulkan started but could not finish a frame. Include
the last `[D3D8-VK]` lines and the settings in the report. Try 1280 × 720
with SSAA off to check whether the problem depends on the render size.

### Max Spin says it is already running

Only one copy can use the same saves at a time. Close the other Max Spin
window. If you can't see one, wait a few seconds for the last session to
finish closing, or restart the computer.

A second standalone copy on Windows shows a different message: **Cannot create
MaxSpin.log. Check folder access and close any other copy.** If no other copy is
open, check that you can write to the installation folder.

### Stuck at Press Start

Bring the game window to the foreground. Press and release Start or the
bottom face button. On a keyboard press and release Enter. If the screen
stays on Press Start, keep `MaxSpin.log` and note whether either device
worked. For a diagnostic run, set `TOPSPIN_INPUT_STATUS=1` before starting.
The input log records focus, the initial port change and the players
enabled by the menu. The keyboard and the first controller share player 1.

## Player Creator, Career and saves

### Player Creator closes while browsing DNA samples

In v0.2.2 and older, looking through many DNA samples (roughly ten or more)
could use up the memory available to the game. It then closed or froze when
you moved on to the next screen. `MaxSpin.log` shows this line:

```text
xbox_HeapAlloc: out of memory
```

This is fixed in v0.3.0. If you have to stay on an older version, restart the
game, look at only a few samples and then continue. If you still see that line
in v0.3.0 or newer, please report it with the log.

### Start Career returns to the Player Creator

In v0.2.0, previewing or buying a hairstyle or accessory in the Salon could
prevent the player from being saved. So could using **Regenerate player**
several times. Update to v0.2.1 or newer. If it still happens, keep
`MaxSpin.log` and note every screen you visited, including
**Regenerate player**, before choosing Begin Career.

### Opening a Career tournament closes the game

In v0.2.x the game closed when you opened a tournament on the Career world map.
`MaxSpin.log` shows this line:

```text
[ICALL] unresolved guest target 0003ca55
```

This is fixed in v0.3.0. A player saved before that still loads. Most of Career
has not been played yet, so another part could still end the game. If you see an
`unresolved guest target` line in v0.3.0 or newer, report it with the log and say
which tournament, coach or sponsor you had opened.

### Hair disappears or hats are black in the Salon

In v0.2.x, changing the style in the Salon could leave the player bald, or show
hair and hats in flat black. Max Spin did not carry out the texture copies that
the game makes for each new style. This is fixed in v0.3.0. At least one style is
meant to be bald. If a style still looks wrong in v0.3.0 or newer, note its
position in the list and report it with `MaxSpin.log`.

### Closing the game after a save

Wait until the game says that it has finished saving before you close the
window. Max Spin does not wait for a save in progress when you close it. On
Windows it ends a game mode that is still running 10 seconds after you close
the window. That limit prevents a stuck process and does not protect a save.

### Career appearance and saves

Some Career clothing or appearance materials can render black, and some
clothing previews can omit items. A successful save and reload does not
establish that every material or appearance is correct. Complete Career
progression and visual recovery following a failed save are still unverified.

Back up the complete save folder with Max Spin closed. Report the screen and
appearance affected, and whether the issue also occurs after closing and
reloading. Do not attach your save files to a public issue.

Record whether the failure happened on the first save, on overwrite or on
reopening a player. A message containing `coherent source set incomplete` means
the renderer could not supply a complete set of appearance resources. A
`Save transaction rejected` line indicates the file transaction failed.

## Graphics, controls and language

### The screen goes black between the menu, a match and Career

Each of these is a separate program, and changing takes a little over a second.
On Windows, a window keeps the last image during that time and fullscreen shows
black. This is normal. In v0.2.x the window turned white and fullscreen showed
the desktop. With native Wayland on Linux, each part opens its own window, so one
closes and another opens.

If the next part never appears, close the window and report it with
`MaxSpin.log`.

### The court is covered by stretched triangles

This was reproduced in Melbourne on a Radeon integrated in an AMD Raphael
processor under Linux, even at 720p. Max Spin prefers a compatible discrete
GPU when the system makes it available. Check the **[PC-GPU]** entries in
the game log for the adapter selected by each mode. If the computer has
two GPUs, try launching on the dedicated card. The same match and replay
displayed correctly on the RX 9070 XT with RADV. A fix for the integrated
GPU is still pending.

### Black screen, rendering defects or a crash

Keep the current log before changing settings. Include the selected game mode,
the action immediately before the failure, the internal resolution, AA and the
window mode. If a loading icon or dialog remains on top, record whether the menu
behind it still moves. Compare a windowed 720p run with SSAA off. Include the
`[RASTER]`, `[FRAME-PACING]`, `[FRAME-SUMMARY]` and `[GPU]` lines if present.

For a stuck loading ball, include whether you just tried to load a saved
tournament and whether a Career or player warning appeared. For a dialog
that stays open, include its text, the buttons pressed and which menu item
received the next input. A short recording can help distinguish the two.

If Max Spin displays a disc error after the menu opened, keep the
`[MENU-DISK]` lines and any `[PC-IO]` lines from before the error. They
distinguish a failed music read or cache copy from a later interruption while
switching to Stop.

### The picture stops and never comes back

In very rare cases v0.2.2 and older could miss a signal from the renderer and
stop drawing for good, for example in the main menu. The window could still be
closed. The cause found in the code is corrected in v0.3.0. It did not happen in 59
passes through the main menu with the correction, but it is too rare for that to
prove that it is gone. If it happens in v0.3.0 or newer, close the window, keep
`MaxSpin.log` and report the screen you were on and how long you had been playing.

### The game runs slowly or stutters

Try 1280 × 720 with SSAA off first. Some stutter is normal the first time a
scene appears, or after clearing the shader cache, while shaders are prepared. The
first scene of a match can stop for several tenths of a second.
If it continues, include the [`[FRAME-SUMMARY]` lines](#frame-summary) in your
report and say which scene was slow.

### Replays or scenes between points run at 30 FPS

Check **Graphics Options → Interpolation**. Choose **Adaptive** and save,
then restart Max Spin. Existing profiles without the setting keep **Pan only**.
`cinematic_fps` has no visible effect in a match.

In `MaxSpin.log` look for `[RENDER-CONFIG] interpolation=on`. If the source
is `env`, a diagnostic variable overrides the file. Adaptive can skip extra
images around a cut, on a busy GPU or if the window cannot replace a queued
image. Live play keeps its own 60 FPS target. See
[frame interpolation](graphics.md#frame-interpolation).

If a replay looks slower or faster than it should, include its `[MOTION]` line
and the [frame summaries](#frame-summary) with your report.

### A graphics or language setting does not apply

Save and restart the whole application. Unsupported combinations are skipped
or rejected. If a previous configuration prevents startup, close Max Spin and
rename `Settings/graphics.ini`. The next start uses the defaults. Leave
`Saves` alone.

Older versions reject a `graphics.ini` containing `language`, `cinematic_fps`
or `interpolation` and use default graphics settings. Back up the file and
remove the lines if you go back to an older version. Menus added for PC stay in English.

### Controller prompts use the wrong layout

Select the controller family manually in Graphics Options. For Nintendo,
Confirm on the bottom face button should show **B**, and Cancel on the right
face button should show **A**. In a report, include the controller model,
selected family, physical button pressed, displayed label and resulting action.

With a keyboard, some prompts keep the controller symbols of the original game.
`MaxSpin.log` then contains the line below, once each time you go from a
controller to the keyboard or start another part of the game. It only means that
there is no picture for the key. The keys work, and no report is needed. If it
appears while you only use a controller, please report the controller model.

```text
[MENU-PROMPTS] ERROR: active input has no supported physical prompt projection (keyboard/non-face bindings remain pending)
```

### A key or stick setting does not apply

Check `Settings/controls.ini` against the [list of accepted names and
values](controls.md#keyboard-vibration-and-dead-zone-settings). Max Spin ignores
an invalid line, keeps the default for it and writes one line about it in
`MaxSpin.log`. The file must be a regular file of 1 to 16,384 bytes, not a link.
Restart after editing it.

## Reading MaxSpin.log

The log is in the `Logs` folder. RecompLauncher opens it with **Open Logs
Folder**. The previous two sessions end in `-1.log` and `-2.log`. Copy the
file before you start the game again.

### Exit status

```text
[LAUNCH] <image> exited with status <n>
```

Each part of the game (menu, match, Career and so on) is a separate program.
This line names the one that stopped with an error. The
[exit code table](recomplauncher.md#exit-codes) explains the known numbers. Any
other number usually means that part of the game crashed. A normal exit writes
no such line.

### Frame summary

```text
[FRAME-SUMMARY] mode=<image> phase=<name> requested_ms=<x> n=<frames> p50=<ms> p95=<ms> p99=<ms> max=<ms> late=<count> over50ms=<count> ...
```

Max Spin records how long frames took and writes a summary for each part of
the game, repeated while it runs. Each summary covers everything since that
part started, so the last one is the most complete. A separate
`[FRAME-SUMMARY]` line gives the GPU, resolution and presentation mode.

| Field | Meaning |
| --- | --- |
| `phase` | In a match, `live` is play, `reaction` the scenes between points, `replay` the replays, `intro` the match intro, `wipe` the screen wipes and `paused` the pause menu. `startup`, `load`, `input_wait`, `transition` and `suspended` cover the time around them. Other parts of the game only write `unknown`. `all` adds everything up. |
| `requested_ms` | Time per frame the game asked for. 16.67 is 60 FPS and 33.33 is 30 FPS. |
| `n` | Number of frames measured. |
| `p50`, `p95`, `p99`, `max` | 50%, 95% and 99% of frames took this long or less. `max` is the slowest frame. |
| `late` | Frames that took at least 1.5 ms longer than requested. |
| `over50ms` | Frames slower than 50 ms, which you would see as a hitch. |
| `exec_p95` | Elapsed time from the end of one frame wait to the start of the next. It includes GPU waits and time without work, so it is not CPU usage. 95% of frames took this long or less. |
| `fence_p95` | Time spent waiting for the GPU. 95% of frames took this long or less. |
| `shaders`, `pipelines` | Graphics programs that had to be prepared while playing. High numbers can explain stutter on a first run. |

### Display timing and game speed

The times above end at the graphics driver. When the driver reports output
times, the log includes a summary every two seconds like this one.

```text
[FRAME-PACING] queued=<n> ... screen=<x>/s results=<n> certain=<n> doubtful=<n> replaced=<n> no_time=<n> lost=<n> unasked=<n> pending=<n> screen_interval_ms p50=<ms> p95=<ms> max=<ms> delay_ms mean=<ms> max=<ms> waited_extra=<n> clock=<state> moved_ms=<ms> corrections=<n> returns=<n> misses=<n>
```

| Field | Meaning |
| --- | --- |
| `screen` | Rate from first-pixel output times reported by the driver. This cannot establish whether pixels changed or when the panel showed them. Gaps with unknown outcomes are excluded. `unknown` means that the driver told nothing. |
| `results` | Images whose fate became known since the last line. It is the sum of the next four fields. |
| `certain` | Images with a display time that can be true. Only these count for the times in this line and for the clock. |
| `doubtful` | Images with a display time that cannot be true, for example before the image was finished or between two refreshes. Their actual timing is uncertain. |
| `replaced` | Images that a later one replaced: the images before and after them were shown at two refreshes in a row. |
| `no_time` | Images without a usable time, including expired reports and changes of window or clock. A window behind another one can cause this. |
| `lost` | Requests still unanswered when their 250 ms lifetime expired. |
| `unasked`, `pending` | Images without a request, because too many answers are missing, and images still waiting for one. |
| `screen_interval_ms` | Time between two images on the display. |
| `delay_ms` | From handing over an image to the refresh that shows it. Late images make the game feel slow to react even at 60 FPS. |
| `waited_extra` | Images whose estimated wait after GPU work exceeded one refresh by more than 1 ms. Repeated high counts can reveal an extra queued image even when the clock is off. |
| `clock` | What the 60 Hz clock of the game does about that, see below. |
| `moved_ms` | Net displacement from experimental steering in this worker. A return reduces it. |
| `corrections`, `returns` | How often it was moved, and how often a part of that was given back. |
| `misses` | Suspected missed refreshes inferred from wait changes at even queue intervals while steering is enabled. |

By default on Windows and Linux, the game keeps its own 60 Hz schedule.
The timer carries fractions of a counter tick. After a late wake it recovers up
to one eighth of a period on each following tick. A whole deadline that has
already passed during a stall is counted as skipped. No burst of ticks follows.
A driver can keep an extra image queued indefinitely, adding about 16.7 ms at
60 Hz even when the output rate looks steady.

`RECOMP_SCANOUT_CLOCK=1` enables **experimental steering** on either platform.
Only this exact value allows measured display times to move the game clock.
The experiment also tries to shorten a long initial wait after observing 120
images. It can cost up to six periods of game time (100 ms at 60 Hz) **per
worker process**. A change of program, such as entering a match, starts a new
allowance. Time returned during a scene never replenishes it. Stalls cost
additional time. Audio runs independently and may get ahead of the action.

A correction with no apparent effect causes a 10 second pause, then 20 seconds
after the second failure. Three failures disable further attempts for that
display generation. `[SCANOUT-CLOCK]` records the changes.

| State | Meaning |
| --- | --- |
| `watching` | Nothing to do. |
| `waiting` | Too few display times yet, or none lately. |
| `draining`, `returning` | The clock falls back, or gives back a refresh during a scene at 30 images per second. |
| `limit` | An image too many is in the driver, but the clock is as far back as it may be. |
| `rate` | The display does not run close to 60 Hz. A faster one needs none of this. |
| `variable`, `unknown` | The display has no fixed refresh, or the driver does not say. |
| `no_effect` | Moving the clock did not help. |
| `off` | It was not asked for. |

The second place is at the end of each long `[FRAME-PACING] mode=...` line.
`displayed` counts images with a certain display time, `doubtful`, `unseen` and
`untimed` are `doubtful`, `replaced` and `no_time` as above, and `between` counts
the extra pictures drawn between two of the game. `display_*` is the time between
images on the display, `delay_*` the time from handing over to the display and
`waited_*` the part of it after the graphics card had finished the image.
`scanout=unknown` means that nothing could be measured.

Each worker ends with a `[DISPLAY-CLOCK]` line. `epoch` identifies the
current schedule. A foreground resume or a gap of at least one second between
timer dispatches starts a fresh epoch. `ticks` counts timer pulses in this
epoch, including the first. `elapsed_ms` spans the first and last dispatches,
so `ticks_per_s` uses one fewer interval than pulses. `last_ns` is the last
dispatch on the host monotonic clock. These counts cannot confirm how many
guest updates ran.

`skipped` and `skipped_ms` count whole missed deadlines and their duration.
`phase_ms` is the remaining recoverable delay at the next deadline.
`spent_ms` totals positive steering steps since the worker started.
`moved_ms` subtracts returns. Neither includes skipped or recoverable time.
`steer_requested` reports the switch. The pacing line shows the current
steering state in `clock` and the measured output rate in `screen`.

`RECOMP_SCANOUT=0` disables display timing and steering. With timing available,
`RECOMP_SCANOUT_TRACE=<file>` records individual image results.

### Training camera and results

When the opening camera finishes, `[TRAINING-PAN]` reports how many updates
ran during loading (`load`) and while waiting for input (`wait`). The
`tagged` count records completed scene and overlay markers. A nonzero
`lost-marks` means the game could not place some markers in the command
buffer. Check `shown` in `[BETWEEN] training-load` and `[BETWEEN] training-wait`
for the extra frames actually drawn. A lesson can start without either pan.

With Adaptive, `[TRAINING-RESULT]` reports the number of marked steps in a
victory or defeat shot. The `group` value is hexadecimal (16 or 17). Look for
`shown` in `[BETWEEN] training-result` to see how many extra frames reached
presentation. A step needs a moving camera track, a confirmed player draw
and an overlay boundary. The still pose at the end can remain on screen
without increasing either count.

### Replays and scenes

A match writes one line at the start of each replay or scene between points, and
one at its end:

```text
[SCENE-RATE] <replay|scene> 30 reason=<hold|original> seq=<n> interval=2
[MOTION] end <replay|scene> seq=<n> ... speed=<x> late=<count> lost_ms=<ms> ...
```

The game updates these sequences 30 times per second, even with interpolation.
`reason=original` means the setting or an override asked for the original
rate. `reason=hold` means it asked for 60 and the game kept its original timing.
In the second line, `speed` compares the pace of the sequence with the original.
A value of 1.000 means the same speed. It can also be `unknown`. The `late` field
counts game updates that started late. For delivery times, see the
`phase=replay requested_ms=33.33` summary and check `n`, `p50`, `p95` and `late`.

The `[BETWEEN]` summary counts extra images in `shown`. The `backlog` field
counts late images that were already queued when the display reported a
miss. These are included in `delayed`. A `cause=backlog` line does not add
another pause. A `cause=clock` line records a change in the display clock.

If only the display reported late images, moving to another monitor can
allow one retry in the same sequence. `resumed after 6 confirmed originals`
means the new display confirmed six consecutive originals on time. A replay
can still wait for a camera cut before adding a picture. Resizing the window
on the same monitor does not allow a retry. If the window moves again,
`left the confirmed output` means only originals will be shown until the
next sequence.

`metadata_only` counts complete steps that skipped pose capture while
interpolation was stopped in a scene. Temporary pauses keep the
last pose. Detailed logging keeps all poses for inspection. When the GPU
needs more surfaces, `detail` in `[BETWEEN-STEP]` reports how many were
prepared in the available time. `matched requirements` means that Max Spin
already knew their sizes and formats from this same frame.

In a replay, `estimates` counts cases where the original finished with time
to spare and the renderer skipped the extra submission based on its expected
cost. The step log calls the brief pause that can follow `pause after estimate`.
An actual wait that times out can still lead to `pause after failures`.
`slot unknown` means the scheduler could not confirm a display slot. The
original image keeps its turn in all three cases.

With `TOPSPIN_INTERP_LOG=1`, `[BETWEEN-RETURN]` reports whether the GPU
started drawing any of the next 29 live originals during an existing wait
after a replay. `originals_started` counts those early starts. `max_us`
is the longest time the host spent checking and submitting one of them.
The line appears only if a split occurred. Use display timing to check
when those originals actually reached the screen.

`search_us` and `record_us` are the mean times in microseconds spent matching
draws and recording commands. `searches` and `recordings` give their sample
counts. Both can overlap the original frame. `shortfalls` counts submissions
skipped for lack of estimated time, and `short_us` is the average extra time
they would have needed. `fence_timeouts` counts waits that ended before the
second image finished. `timed` counts complete second-image timings.

For the ball, `[REPLAY-BALL]` counts samples with a position in `applied`,
mesh traversals in `model` and confirmed visible traversals in `visible`.
`matrices` counts traversals with a matching position, model and camera
selection before the renderer checks what the material actually used.
The six `sent` counts give the main view first, then the insets. A single
ball can use several materials. In `[BETWEEN]`, `ball_pairs` counts views
with a confirmed midpoint and `ball_kept` counts views where the ball kept
its original projection. `ball_draws` counts material updates during drawing.
These counts describe work on the extra image. Check `shown` for delivery.

`projected` counts identified ball shadows and `shadow_sent` counts the
ones with a usable model and ground plane. `ball_shadows` counts views
where the renderer matched both the ball and its shadow. If the two
cannot move together, `ball_shadow_kept` increases and both keep their
original projection.

`trail` and `trail_sent` count the standard trail meshes observed and
confirmed before drawing. In `[BETWEEN]`, `ball_trails` counts views where
the renderer could move all ten copies with the ball. `ball_trail_kept`
counts those where it preserved the original group. Extra cameras can
record the same position more than once, so mesh counts and view counts
measure different things.

The `[REPLAY-TRACE] end <replay|scene> seq=<n> ...` line counts what the
game drew in that sequence.

| Field | Meaning |
| --- | --- |
| `images` | Images the game drew in the sequence. |
| `doubtful` | Times the main camera jumped far enough to look like a cut. |
| `blinks` | Times a player went missing from a view for up to six updates and came back. |
| `flashes` | Times a player appeared for up to six updates between two absences. |
| `views_lost` | Views that the game should have drawn and did not, or that had no players in them. |
| `detail` | 1 if the detailed lines below are on. |

These are hints and not faults by themselves: a player who leaves the picture
for a moment also counts. If a player flickers in a replay, start Max Spin with
`TOPSPIN_REPLAY_TRACE=1`, repeat the replay and keep the log. It adds one line
for each camera and each player at the end of a sequence, the updates around the
first anomaly of a sequence and a check of the players' bones. Leaving the match also
writes the images in which a player left a view. The lines of the sequences are
written while the match runs and can cause a small hitch, so remove the variable
for normal play and before comparing frame times.

At some camera changes the original game moves or hides the players one or two
frames before it moves the camera. Max Spin leaves the previous image on for
that moment, so the players do not blink. This happens in scenes between points
and when a scene or replay ends. There it always leaves out the first image of
live play. If a replay plays to its end, it also leaves out the last two images,
which the game draws after the recording has stopped and its cameras are gone. The
last view of the replay then stays for about 0.1 seconds before play resumes.
It can leave out two more images of live play if a player still jumps to another
place or disappears. It never leaves out more than three images of live play,
all of them among the first six, and it does not delay the game or your input. A
player who walks out of the picture does not cause it. Each scene or replay gets
a line, and the end of the match another with the totals:

```text
[SCENE-HOLD] <replay|scene> seq=<n> mode=<on|count> images=<n> held=<n> after=<n> after_held=<n> ... over=<n> first=<n> jumped=<n> needed=<n> wrong=<n> wrong_at=<n> wrong_sq=<n> jumps=<n> dropped=<n> missed=<n>
[SCENE-HOLD] total gen=<n> asked=<n> repeated=<n>
```

| Field | Meaning |
| --- | --- |
| `held`, `after_held` | Images left out in a scene or replay, and after its end. |
| `dropped`, `over` | Of those, the last two of a replay: the one that lost the cameras of the replay, and the one after it. Each should be 1 if the replay played to its end. `dropped` is 0 if the replay already ended on the camera of the match. |
| `first`, `jumped` | The first one of live play, and those left out because a player jumped. |
| `needed` | How many of `dropped`, `over` and `first` had a player more than one meter from the image before. |
| `missed` | Images at the end of a sequence that should have been left out and were shown, because of a pause, a wipe or a gap before them. It should be 0 otherwise. |
| `wrong` | Images shown although a player had jumped or was missing, because no more could be left out. It should be 0. |
| `wrong_at`, `wrong_sq` | The first of them, counted from the end of the sequence (0 is inside it), and the longest jump, in square centimeters. |
| `jumps` | Images shown in a scene in which a player jumped and the camera did not cut. |
| `left` | Times a player left the picture and the image was shown, because nothing told that the game had moved or hidden the player. |
| `passed` | Times a player was missing in the first image after a camera cut. This is normal. |
| `asked`, `repeated` | Images to leave out and images really left out. They should be the same. |

To compare with the original images, start Max Spin with `TOPSPIN_SCENE_HOLD=0`.
The lines then say `mode=count`, and nothing is left out.

## Diagnostic switches

Max Spin reads these environment variables when it starts. You do not need any
of them to play. Set one, repeat the problem, and remove it afterwards. A
variable applies to that launch and to every part of the game.

```powershell
$env:TOPSPIN_SCENE_HOLD = '0'; .\MaxSpin.exe
```

```sh
TOPSPIN_SCENE_HOLD=0 ./MaxSpin.sh
```

In PowerShell the variable stays set until you close that window. These are the
ones a bug report may ask for:

| Variable | Default | Use |
| --- | --- | --- |
| `RECOMP_CUTOUT_AA` | `1` | Edges of plants, seats and fences with SSAA 2×2. `0` original, `3` mixed edges without the new outlines, `2` includes the players, for testing. |
| `RECOMP_FIGURE_DENSITY` | `6` | How many times larger the spectators may be drawn. `0` keeps the original size, `2` to `6` set the limit. |
| `TOPSPIN_CAREER_MAP` | `1` | `0` turns off the 16:9 corrections of the Career world map. |
| `TOPSPIN_SCENE_HOLD` | `1` | `0` shows the images in which a player is missing or out of place at a camera change, as the original game does. |
| `TOPSPIN_PVIDEO` | `1` | `0` turns off the video plane of the opening movie. |
| `TOPSPIN_CONTROLLER_FAMILY` | saved choice | `auto`, `xbox`, `playstation` or `nintendo` button prompts. |
| `TOPSPIN_BIND_<ACTION>` `TOPSPIN_KEY_<ACTION>` | not set | Controller button or key for one action. See [controls](controls.md#remapping-controller-buttons). |
| `RECOMP_FRAMES_IN_FLIGHT` | `1` | `2` prepares a frame while the GPU finishes the previous one. Optional and less tested. Needs about 132 MiB more. |
| `RECOMP_RT_BUDGET_MB` | automatic | Graphics memory for drawing surfaces, from 16 to 65536 MiB. Automatic is a quarter of the video memory, at least 256 MiB. The limit is 1536 MiB, or 2048 MiB for a canvas above 2160 lines. |
| `TOPSPIN_INTERP` | from settings | `1` selects Adaptive, `pan` selects Pan only and `0` disables extra frames. Overrides `interpolation` in `graphics.ini` for this session. |
| `TOPSPIN_INTERP_REPLAY` | `1` | With `TOPSPIN_INTERP=1`, `0` leaves replays at 30 images per second. |
| `TOPSPIN_INTERP_ROOM_US` | not set | For tests, with `TOPSPIN_INTERP`: holds every step outside replays back until only this many microseconds, and up to 3000 more, are left for the picture in between. `1800-3400` sets the least and the most. `5000` is what a slower card has in close-ups. |
| `TOPSPIN_INTERP_PHASE_US` | not set | For tests, with `TOPSPIN_INTERP=1`: replays take the display for one that refreshes this many microseconds after each beat of the game's clock, whatever the driver tells. `1400:1600` also hands their pictures over up to 1600 microseconds late. |
| `TOPSPIN_INTERP_LOG` | `0` | With interpolation enabled, `1` writes a `[BETWEEN-STEP]` line for each original in a passage. Read `done` for the outcome. A skipped camera search says `not searched`, a stopped one says `interrupted`, and an unexamined draw list says `not checked`. The log reports only work done for that step. |
| `TOPSPIN_REPLAY_TRACE` | `0` | `1` adds the detailed lines about cameras and players in replays. |
| `TOPSPIN_INPUT_STATUS` | `0` | `1` records focus, controllers and the first button press. |
| `TOPSPIN_SCENE_TRACE` | `0` | `1` records the menu scene and the dialogs above it. |

The rest are for development. Where a row names several variables, their
defaults follow the same order, or one default covers them all. Some reports
only appear in source builds, because installed copies always keep the log short.
Some captures need a path that starts with `/` and only work on Linux.

<details>
<summary>Parts that are on, for comparison (<code>0</code> turns each one off)</summary>

| Variable | Default | Use |
| --- | --- | --- |
| `TOPSPIN_NATIVE_SCANOUT` `TOPSPIN_NATIVE_VBLANK` `TOPSPIN_NATIVE_FRAME_REQUESTS` | `1` | PC display queue, its clock and the direct delivery of frame requests. |
| `TOPSPIN_NATIVE_SUBMIT` `TOPSPIN_COMMAND_WAIT` | `1` | PC command submission, and waiting for work without polling. |
| `TOPSPIN_NATIVE_GEOMETRY` `TOPSPIN_NATIVE_VERTEX_UPLOAD` `TOPSPIN_NATIVE_MATERIAL_STATE` `TOPSPIN_NATIVE_TEXTURES` `TOPSPIN_NATIVE_MATERIALS` | `1` | PC paths for geometry, vertex data, material state, texture updates and the prepared shaders. |
| `TOPSPIN_HELPERS` | half the processors, 6 at most | Threads that make shaders, pipelines and textures while the game draws. A number sets how many. |
| `TOPSPIN_NATIVE_INPUT` `TOPSPIN_MENU_NATIVE_ACTIONS` `TOPSPIN_NATIVE_RUMBLE` | `1` | Direct controller input, menu actions and vibration. |
| `TOPSPIN_NATIVE_PORTS` | `1` | Controller connections through SDL. `live` adds removal notices and `0` uses the original USB path. |
| `TOPSPIN_NATIVE_MUSIC` | `1` | Reads music from the installed copy. |
| `TOPSPIN_NATIVE720` `TOPSPIN_MENU_NATIVE720` | `1` | The game's own 720p mode. The second name only affects the menu. |
| `TOPSPIN_LOADING_LAYOUT` `TOPSPIN_RUI_FONT_ASPECT` `TOPSPIN_ENV_MOVIE_LAYOUT` | `1` | 16:9 layout of loading pictures, menu text and menu clips. |
| `TOPSPIN_FLIP_SYNC` | `1` | Original wait between a finished frame and the next. |
| `RECOMP_TEXTURE_EPOCH` | `1` | Checks an unchanged compressed texture once per batch of drawing commands. |
| `RECOMP_MAX_ANISOTROPY` | `1` | Anisotropic filtering at the highest level of the GPU. |
| `RECOMP_GPU_TIMING` | `1` | GPU times in the log. |
| `RECOMP_RT_FAILURE_TRACE` | `1` | Up to eight lines when a drawing surface cannot be created. |
| `RECOMP_GPU_PREEMPT` | `1` | Holds the game for a moment when the renderer falls behind. |
| `RECOMP_GUEST_TURN_PRIO` | `1` | Urgent game threads get their turn first. |
| `RECOMP_TICK_THREAD` | `1` | Separate thread for the game's millisecond clock. |
| `RECOMP_PRECISE_SLEEP` `RECOMP_APU_SLICE_PACE` | `1` | Short sleeps and audio pacing. Linux only. |
| `RECOMP_WIN32_TIMER_TAIL` | `1` | Fine adjustment at the end of the 60 Hz wait. Windows only. |
| `RECOMP_APU_MIXDOWN_ALL` | `1` | Mixes every sound channel instead of the first two. |

</details>

<details>
<summary>Timing</summary>

| Variable | Default | Use |
| --- | --- | --- |
| `RECOMP_VBLANK_HZ` `RECOMP_FLIP_HZ` | `60` | Display clock and frame pace of the game. Changing them changes its speed. |
| `RECOMP_TIMER_DEADLINE_WAIT` | `1` in matches | Waits for the next display clock tick with a timer. |
| `RECOMP_PRESENT_HOST_WAIT` | `0` | `1` waits for the GPU on the CPU before showing a frame. |
| `RECOMP_PRESENT_VSYNC` | `0` | `1` asks for one more wait for the display. |
| `RECOMP_PRESENT_PACING` | `0` | `1` reports every two seconds how evenly frames were sent. |
| `TOPSPIN_SCENE_RATE` | from settings | `original` or `60`. Only changes the reason in `[SCENE-RATE]`. Replays and scenes stay at 30. |
| `TOPSPIN_SCENE_RATE_INTRO` | `0` | `1` together with the 60 setting turns on an unfinished match-intro test. |
| `TOPSPIN_DRIVER_PRESENT_TIMING` | `0` | `1` adds the time spent in graphics driver calls to the frame file. |
| `TOPSPIN_FRAME_CSV` | not set | File for the time of each frame. |
| `TOPSPIN_TIMING_TRACE` `TOPSPIN_TIMING_START_SECONDS` `TOPSPIN_TIMING_DURATION_SECONDS` | not set, `25`, `2` | Timing trace file, its start and its length. |
| `TOPSPIN_CPU_PROFILE` | not set | File for a CPU profile. Needs the timing trace. |
| `TOPSPIN_SCHEDULER_TRACE` `TOPSPIN_SCHEDULER_START_MS` `TOPSPIN_SCHEDULER_DURATION_MS` | not set, `25000`, `2000` | File with late wake-ups of the system scheduler. |
| `TOPSPIN_PHYSICS_TRACE` `TOPSPIN_PHYSICS_TRACE_START_SECONDS` `TOPSPIN_PHYSICS_TRACE_END_SECONDS` | not set, `14`, `40` | File with the simulation steps of a match. |
| `TOPSPIN_GPU_PREEMPT_TIMING` | `0` | `1` adds the holds for the GPU to the physics trace. |
| `TOPSPIN_RENDER_TRACE` `TOPSPIN_INTERVAL_EVENTS` `TOPSPIN_RENDER_TRACE_START_SECONDS` `TOPSPIN_RENDER_TRACE_END_SECONDS` | not set, not set, `14`, `40` | Files with rendered frames and their intervals. |
| `TOPSPIN_GUEST_TURN_TRACE` | `0` | `1` reports how game threads take turns. Windows only. |
| `TOPSPIN_REVIEW_ROUTE` `TOPSPIN_REVIEW_1080` | `0` | `1` marks a comparison session in three parts and refuses most other switches on this page. The second name uses a 1080p window, on Windows. |

</details>

<details>
<summary>Graphics captures and reports</summary>

| Variable | Default | Use |
| --- | --- | --- |
| `RECOMP_VK_VALIDATE` | not set | Any value turns on the Vulkan validation layer, if it is installed. |
| `RECOMP_WINDOW_SHOT` `RECOMP_WINDOW_SHOT_FRAME` | not set, `20` | Saves the window to this file at the given frame. |
| `TOPSPIN_CAPTURE_PREFIX` `TOPSPIN_CAPTURE_SECONDS` `TOPSPIN_CAPTURE_FRAMES` | not set | Saves images at the given seconds or frames. |
| `TOPSPIN_CAPTURE_REQUEST_FILE` `TOPSPIN_CAPTURE_RT_ADDRESS` `TOPSPIN_CAPTURE_PB_HISTORY` | not set | Captures on request, of one drawing surface, or with the last draws. |
| `TOPSPIN_REPLAY_RENDER_CAPTURE` | `0` | `1` records the surfaces of a replay with the capture prefix. |
| `TOPSPIN_REPLAY_SAMPLE_PREFIX` `TOPSPIN_REPLAY_SAMPLE_START_SECONDS` `TOPSPIN_REPLAY_SAMPLE_END_SECONDS` | not set, `60`, `85` | Records replay samples. |
| `TOPSPIN_BLACK_WATCH_PREFIX` `TOPSPIN_BLACK_WATCH_START` `TOPSPIN_BLACK_WATCH_END` | not set, `10`, `100` | Looks for black frames between two times in seconds. |
| `TOPSPIN_CROWD_CAPTURE` `TOPSPIN_CROWD_CAPTURE_PREFIX` `TOPSPIN_CROWD_CAPTURE_MIN_FRAME` `TOPSPIN_CROWD_CAPTURE_INTERVAL_FRAMES` `TOPSPIN_CROWD_CAPTURE_MATCH_HAIR` | `0`, not set, `1000`, `60`, `0` | Captures spectator figures. `1` turns it on. |
| `RECOMP_CROWD_CAPTURE_PREFIX` `RECOMP_CROWD_CAPTURE_MAX` `RECOMP_CROWD_CAPTURE_MIN_FLIP` | not set, `1`, `400` | Captures the draws of spectator figures. |
| `RECOMP_STADIUM_CAPTURE_PREFIX` `RECOMP_STADIUM_CAPTURE_MODE` `RECOMP_STADIUM_CAPTURE_POINT` `RECOMP_STADIUM_CAPTURE_MIN_FLIP` | not set, not set, `310,40`, `500` | Captures draws of the stadium. With the mode `point` the place is `490,70` unless you give one. |
| `RECOMP_POINT_CAPTURE_PREFIX` `RECOMP_POINT_CAPTURE_POINT` `RECOMP_POINT_CAPTURE_MIN_FLIP` | not set, `615,50`, `1000` | Captures every draw that covers one point. |
| `RECOMP_HAIR_CAPTURE_PREFIX` `RECOMP_HAIR_CAPTURE_MIN_FLIP` | not set, `1000` | Captures the draws of the hair. |
| `TOPSPIN_HAIR_PASS_TRACE` `TOPSPIN_HAIR_PASS_TRACE_MIN_COUNTER` | `0`, `0` | `1` reports the hair passes. |
| `TOPSPIN_CROWD_POSE_TRACE` `TOPSPIN_INTERP_PROBE` `TOPSPIN_VIDEO_TRACE` `TOPSPIN_MOVIE_TRACE` | `0` | `1` reports spectator poses, the difference between the steps of replays, scenes and the camera pan before a match, the video layout or the movie draws. |
| `TOPSPIN_LOD_TRACE` | not set | File with the level of detail of the players. |
| `TOPSPIN_MINIPORT_TRACE` `TOPSPIN_SHADOW_TRACE` | not set | Any value reports graphics driver calls or shadow surfaces. |
| `TOPSPIN_MOVIE_CAPTURE_PREFIX` `TOPSPIN_MOVIE_CAPTURE_SIZE` `TOPSPIN_MOVIE_CAPTURE_MIN_MS` | not set, `640x350`, `0` | Captures a menu clip. |
| `RECOMP_FRAME_TRACE` `RECOMP_FRAME_TRACE_METHODS` | not set | Logs one whole frame once the named file exists. The second name adds every command. |
| `RECOMP_PB_BATCH_DUMP` `RECOMP_PB_PROBE` `RECOMP_PB_HISTORY` `RECOMP_PB_SURFACE_TRACE` | not set | Reports the draws of given frames, the triangles over given points, the last draws and the drawing surfaces. |
| `RECOMP_PB_BLIT_TRACE` | not set | Lists the 2D copies between surfaces, for example the hair and hat textures of the Salon. |
| `RECOMP_PB_SKIP_TEX` `RECOMP_SKIP_RT_SAMPLE` `RECOMP_TEX_ONLY` `RECOMP_TEX_FORMATS` `RECOMP_TEX_STATE` `RECOMP_PAL_DUMP` | not set | Leaves out draws or reports the textures they use. |
| `RECOMP_NO_COMBINERS` `RECOMP_NO_DEPTH` `RECOMP_NO_STENCIL` `RECOMP_FORCE_ALPHA_BLEND` `RECOMP_VSH_NO_REUSE` | not set | Any value turns off one part of the drawing, forces blending, or stops reusing vertex results. |
| `RECOMP_COMBINER_DUMP` `RECOMP_VSH_DUMP` `RECOMP_VSH_TRACE` `RECOMP_CLEAR_TRACE` `RECOMP_REPORT_TRACE` `RECOMP_TOPSPIN_BODY_DIAGNOSTIC` | not set | Writes generated shaders, vertex programs, clears or visibility tests to the log. `magenta` in the last one paints the players' bodies. |
| `RECOMP_TEXTURE_PACKS` `RECOMP_TEXTURE_ROOT` `RECOMP_TEXTURE_CACHE_MB` `RECOMP_TEXTURE_SYNC` `RECOMP_TEXTURE_TRACE` `RECOMP_TEXTURE_SHA_C` | not set, not set, `512`, `0`, `0`, not set | Replacement textures from the runtime library. Max Spin does not use them. |
| `RECOMP_TEXTURE_DUMP_DIR` `RECOMP_TEXTURE_DUMP_LIMIT` | not set, `2000` | Saves textures to a folder. |
| `TOPSPIN_VISUAL_SCENE_LIFECYCLE` `TOPSPIN_VISUAL_SCENE_SNAPSHOT` `TOPSPIN_VISUAL_SCENE_RECORD` `TOPSPIN_VISUAL_ACTOR_BINDING` `TOPSPIN_VISUAL_PB_LINEAGE` | `0` | Scene recording for renderer research. Installed copies remove them. |

</details>

<details>
<summary>Input, Player Creator and Career</summary>

| Variable | Default | Use |
| --- | --- | --- |
| `RECOMP_PAD_SCRIPT` `RECOMP_PAD_SCRIPT_FORMAT` `RECOMP_SCRIPT_ANCHOR` | not set | Timed button presses for tests, in milliseconds or `seconds`, counted from a file being opened. |
| `RECOMP_PAD_SCRIPT_KEYS` `RECOMP_PAD_SCRIPT_VIRTUAL` | not set | Sends the script as keys or as a virtual controller. |
| `RECOMP_PAD_PRESS` `RECOMP_PAD_LIVE` | not set | Repeats one button, or reads presses from a file while the game runs. |
| `RECOMP_PAD_MIN_HOLD_MS` | `120` | Shortest time a press lasts on the original USB path. |
| `RECOMP_PAD_PORT` `RECOMP_USB_PADS` `RECOMP_USB_HC` `RECOMP_USB_NDP` | `1`, automatic | Layout of the emulated USB ports. Setting any of them returns to the USB path. |
| `RECOMP_USB_TRACE` `RECOMP_USB_STATS` `RECOMP_PAD_REPORT_TRACE` `RECOMP_INPUT_DIAG` `RECOMP_RUMBLE_LOG` | not set | USB and controller reports. The first two also return to the USB path. |
| `TOPSPIN_DIAGNOSTIC_VIRTUAL_PAD` `TOPSPIN_TEST_SCRIPT_INITIAL_ONLY` | `0` | Virtual controller for tests, and a script for the first program only. |
| `TOPSPIN_MENU_INPUT_TRACE` `TOPSPIN_CAREER_TRACE` | not set | Files with menu input and Career changes. |
| `TOPSPIN_CREATOR_INPUT_DIAGNOSTICS` `TOPSPIN_CREATOR_UI_DIAGNOSTICS` `TOPSPIN_CREATOR_MATERIAL_DIAGNOSTICS` | `0` | `1` reports input, screens or materials of the Player Creator. |
| `TOPSPIN_CREATOR_MATERIAL_READ_TRACE` `TOPSPIN_CREATOR_MATERIAL_READ_PREFIX` `TOPSPIN_CREATOR_MODEL_CHECKPOINT` `TOPSPIN_CREATOR_MODEL_OBSERVE` `TOPSPIN_CREATOR_CASE_CAPTURE` | not set | Records of the Player Creator for development. |
| `TOPSPIN_PRIVATE_APPEARANCE_IMPORT` `TOPSPIN_PRIVATE_APPEARANCE_CANONICAL_IMPORT` `TOPSPIN_PRIVATE_APPEARANCE_DIAGNOSTIC` | not set | Development tests of player appearances. |

</details>

<details>
<summary>Runtime, memory and sound</summary>

| Variable | Default | Use |
| --- | --- | --- |
| `TOPSPIN_MANUAL_DIAGNOSTICS` | `0` | `1` writes more detail in source builds. |
| `RECOMP_KERNEL_LOG_BUDGET` | `0` | Lines about system calls. `200` when `RECOMP_RUNTIME_QUIET` is `0`. |
| `XBOX_LOG_LEVEL` | `2` | Detail of the system log, from `0` (errors) to `4` (everything). |
| `RECOMP_TRACE_BUDGET` `RECOMP_TRACE_ARGS` `RECOMP_TRACE_DEREF` `RECOMP_TRACE_PROFILE` | `400000`, not set | Function traces in builds that include them. |
| `RECOMP_KERNEL_WATCH` `RECOMP_KERNEL_WATCH_ALL` `RECOMP_KE_TRACE` `RECOMP_IRQL_TRACE` `RECOMP_CS_TRACE_CRT` `RECOMP_CS_WATCH` `RECOMP_CRYPTO_TRACE` `RECOMP_FILE_READ_TRACE` `RECOMP_PHYS_MAP_TRACE` `RECOMP_PTIMER_TRACE` | not set | Reports of memory words, events, locks, signatures, file reads and clocks. |
| `RECOMP_WATCH` `RECOMP_WATCH_RAW` `RECOMP_PEEK` `RECOMP_PEEK_CHAIN` `RECOMP_POKE` `RECOMP_TRAP_NULL` `RECOMP_FORCE_RETURN` | not set | Watches, prints or changes game memory. For debugging only. |
| `RECOMP_NV2A_TRACE` `RECOMP_NV2A_REG_TRACE` `RECOMP_NV2A_REG_WATCH` `RECOMP_PGRAPH_SWM_TRACE` `RECOMP_FENCE_TRACE` `RECOMP_PB_SCAN` `RECOMP_PB_EXEC_VERBOSE` `RECOMP_PB_UNHANDLED_ALL` `RECOMP_PB_DUMP_SKIP` `RECOMP_PB_DUMP_XFER` `RECOMP_FIND_NAN` `RECOMP_FIND_QUAD` | not set | Reports of graphics registers and commands. |
| `RECOMP_PB_REPORT_MS` `RECOMP_PB_PREFETCH` `RECOMP_PB_SKIP_HISTORY` | `10000`, `8192`, `3` | Report interval, bytes read ahead and entries kept by the command reader. |
| `RECOMP_PB_NO_CALL` `RECOMP_PB_NO_STALL` `RECOMP_FENCE_ON_SUBMIT` `RECOMP_TRANS_INLINE_DRAW` `RECOMP_NO_PTIMER` | not set | Any value returns to an older behavior of the command reader or its timer. |
| `RECOMP_ASYNC_IO` `RECOMP_HEAP_RECLAIM` `RECOMP_EXT_VMA` `RECOMP_CS_MODE` `RECOMP_WORKERS` | not set | Other ways to handle files, memory, locks and threads. |
| `RECOMP_GUEST_LOCK` | `0` | `1` lets one game thread run at a time with an older lock. Linux only. |
| `RECOMP_CMDLINE` `RECOMP_DSP_ACK` `RECOMP_FMV_HOST` `RECOMP_FMV_DUMP` | not set | Start arguments, sound processor replies and movie playback of the runtime library. |
| `RECOMP_APU_TRACE` `RECOMP_APU_LEVEL` `RECOMP_APU_PCM` `RECOMP_APU_VOICE_PCM` `RECOMP_APU_MIXDOWN` `RECOMP_APU_DSP_ACK` | not set | Reports, recordings and mixing of the sound. |
| `RECOMP_APU_WAIT_TRACE` | not set | `1` reports how long the game waits for a stopped sound, and what the sound processor did meanwhile. |
| `RECOMP_APU_NESTED_IRQ` | `1` | `0` returns to the older delivery of the sound processor's interrupts, which can stop a match for half a second. |
| `RECOMP_RENDER_SCALE` | `2` | Used only when no resolution was chosen. Max Spin always chooses one. |

</details>

<details>
<summary>Set by Max Spin itself (do not change them)</summary>

| Variable | Default | Use |
| --- | --- | --- |
| `RECOMP_PB_EXEC` `RECOMP_VBLANK` `RECOMP_USB` `RECOMP_AC97_READY` `RECOMP_RGBA_TARGETS` `RECOMP_GUEST_AA1` `RECOMP_GUEST_TARGETS` `RECOMP_TITLE_KEVENTS` `RECOMP_CONTIG_RECLAIM` `RECOMP_NO_FENCE_CATCHUP` `RECOMP_NO_FENCE_FOLLOW` `RECOMP_PAD_HOST` | `1` | Runtime settings that the game needs. |
| `RECOMP_RUNTIME_QUIET` `RECOMP_WATCHDOG_SECS` | `1`, `0` | Short log, and no time limit. |
| `RECOMP_VIDEO_WIDESCREEN` `RECOMP_VIDEO_MODE` `RECOMP_LANGUAGE` | `1`, `720p`, from settings | Display mode and language given to the game. |
| `RECOMP_EXECUTOR_INVOKE` `RECOMP_SYNTHETIC_PHYSICAL_NAMESPACE` `TOPSPIN_CAREER_SAVE_VERSION` `TOPSPIN_CREATOR_MATERIAL_COHERENCE` | `1` | Needed to save a player. |
| `RECOMP_SHADER_CACHE` `TOPSPIN_GRAPHICS_INI` `TOPSPIN_SESSION_RENDER_INI` `TOPSPIN_MENU_PC_DIR` `TOPSPIN_MENU_PROMPTS_DIR` `TOPSPIN_PROMPTS_ROOT` `TOPSPIN_PROMPTS_IMAGE` `TOPSPIN_SPRITE_UI_CACHE` `TOPSPIN_UI_LAYOUT_DIR` | inside the copy | Where the settings, shaders and menu resources are. |
| `TOPSPIN_INTERNAL_HEIGHT` `TOPSPIN_RENDER_SCALE` `TOPSPIN_SESSION_INTERNAL_HEIGHT` | from settings | Resolution of a session. RecompLauncher copies ignore values given by hand. |
| `TOPSPIN_PERSISTENT_WINDOW` `TOPSPIN_PARENT_X11_WINDOW` `TOPSPIN_WINDOW_WIDTH` `TOPSPIN_WINDOW_HEIGHT` `TOPSPIN_VIDEO_CONFIG_QUERY` `MAX_SPIN_PARENT_HWND` `MAX_SPIN_QUIT_EVENT` | per session | The shared window and its closing. |
| `TOPSPIN_LAUNCH_PAGE_IN` `TOPSPIN_LAUNCH_PAGE_OUT` `TOPSPIN_WORKER_GENERATION` `TOPSPIN_HANDOFF_CLOCK` `TOPSPIN_REVIEW_LEG` `TOPSPIN_CONTROLLER_SESSION_FILE` | per session | What one part of the game passes to the next. |
| `MAX_SPIN_PORTABLE_ROOT` `MAX_SPIN_PYTHON` `MAX_SPIN_LOCK_FD` `MAX_SPIN_CHARACTER_SESSION` `MAX_SPIN_CHARACTER_ASSETS` `MAX_SPIN_CHARACTER_MANIFEST_SHA256` | per session | The installed copy, its lock and the athlete packages. |
| `RECOMPLAUNCHER` `RECOMPLAUNCHER_DATA` `RECOMPLAUNCHER_MODE` `RECOMPLAUNCHER_PAD` `RECOMPLAUNCHER_VERSION` | from RecompLauncher | Data folder, Big Picture, connected controller and version. You can set [the data folder](recomplauncher.md#command-line-and-packaging) yourself. |
| `RECOMP_HEADLESS` `RECOMP_INPUT_VIRTUAL_PADS` | not set | Runs without a window or with virtual controllers. Installed copies remove both. |

</details>

<details>
<summary>Building from source</summary>

| Variable | Default | Use |
| --- | --- | --- |
| `TOPSPIN_SDK_ROOT` `TOPSPIN_NATIVE_BUILD_DIR` | the source folder | Other folders for the runtime source and the build. |
| `TOPSPIN_SHADOW_SURFACES` | `1` | `0` draws shadows without their own surfaces in `run.sh`. |
| `RECOMP_GUEST_CORES` `RECOMP_NO_W_CLIP` `RECOMP_EXECUTOR_QOS` `RECOMP_GUEST_QOS` `RECOMP_YIELD_DEPRESS` | no effect | In the runtime source for other systems or renderers. The Windows and Linux builds do not read them. |

</details>

## Reporting a problem

Use the [bug report form](https://github.com/djultra64/Max-Spin/issues/new/choose).
Include the Max Spin version, operating system, graphics driver version,
settings and reproduction steps. The version appears in the setup window and
in `MaxSpin.log`.

Remove account names, personal file paths, network details and any save contents
before sharing a log. Do not attach executable images, disc images, extracted
game assets or generated translations.

## Building from source

### An image has not been built

Generate every required module before configuring the complete build. Building only the main game module is insufficient for menus and transitions into other modes. Use the same build directory for all modules and the launcher.

### CMake cannot find SDL3, Vulkan, or shaderc

Install development headers as well as the runtime libraries. A Vulkan loader alone is not the complete build dependency set. Configure `SDL3_DIR` with the directory containing your installation's SDL3 CMake package when it is outside the default search paths. Vulkan and shaderc also require compatible headers and libraries.

### Original prompts appear or Graphics Options is missing

Generate the local resources described in the [build instructions](build.md#prepare-local-resources). Those caches are derived from your game files and are deliberately excluded from the repository. Copying a previous user's cache is not a supported preparation step. Restart after preparing the resources.

A Linux source checkout writes its logs to `native-linux/logs/`.
