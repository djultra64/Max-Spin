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

### The game runs slowly or stutters

Try 1280 × 720 with SSAA off first. Some stutter is normal the first time a
scene appears, or after clearing the shader cache, while shaders are prepared.
If it continues, include the [`[FRAME-SUMMARY]` lines](#frame-summary) in your
report and say which scene was slow.

### Replays or scenes between points run at 30 FPS

This is normal. The original game plays replays, match intros and scenes
between points at 30 images per second, and Max Spin keeps that rate. The
`cinematic_fps` setting has no visible effect in a match.

If a replay looks slower or faster than it should, include its `[MOTION]` line
and the [frame summaries](#frame-summary) with your report.

### A graphics or language setting does not apply

Save and restart the whole application. Unsupported combinations are skipped
or rejected. If a previous configuration prevents startup, close Max Spin and
rename `Settings/graphics.ini`. The next start uses the defaults. Leave
`Saves` alone.

Older versions reject a `graphics.ini` containing `language` or `cinematic_fps`
and use default graphics settings. Back up the file and remove both lines
if you go back to an older version. Menus added for PC stay in English.

### Controller prompts use the wrong layout

Select the controller family manually in Graphics Options. For Nintendo,
Confirm on the bottom face button should show **B**, and Cancel on the right
face button should show **A**. In a report, include the controller model,
selected family, physical button pressed, displayed label and resulting action.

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
[FRAME-SUMMARY] mode=<image> phase=<live|scene|replay|intro|scene30|startup> requested_ms=<x> n=<frames> p50=<ms> p95=<ms> p99=<ms> max=<ms> late=<count> over50ms=<count> ...
```

Max Spin records how long frames took and writes a summary for each part of
the game, repeated while it runs. Each summary covers everything since that
part started, so the last one is the most complete. A separate
`[FRAME-SUMMARY]` line gives the GPU, resolution and presentation mode.

| Field | Meaning |
| --- | --- |
| `phase` | `live` covers normal play. In Game, `scene` covers scenes between points and `replay` covers replays. `intro` identifies the experimental intro. `startup` covers the first seconds of a mode and `scene30` covers other 30 FPS requests. |
| `requested_ms` | Time per frame the game asked for. 16.67 is 60 FPS and 33.33 is 30 FPS. |
| `n` | Number of frames measured. |
| `p50`, `p95`, `p99`, `max` | 50%, 95% and 99% of frames took this long or less. `max` is the slowest frame. |
| `late` | Frames that took at least 1.5 ms longer than requested. |
| `over50ms` | Frames slower than 50 ms, which you would see as a hitch. |
| `exec_p95` | Elapsed time from the end of one frame wait to the start of the next. It includes GPU waits and time without work, so it is not CPU usage. 95% of frames took this long or less. |
| `fence_p95` | Time spent waiting for the GPU. 95% of frames took this long or less. |
| `shaders`, `pipelines` | Graphics programs that had to be prepared while playing. High numbers can explain stutter on a first run. |

The Game worker writes one line at the start of each replay or scene between
points, and one at its end:

```text
[SCENE-RATE] <replay|scene> 30 reason=<hold|original> seq=<n> interval=2
[MOTION] end <replay|scene> seq=<n> ... speed=<x> late=<count> lost_ms=<ms> ...
```

The rate is always 30. `reason=original` means the setting or an override asked
for the original rate. `reason=hold` means it asked for 60, and each image still
stays on screen for two refreshes at 60 Hz, as in the original game. In the
second line, `speed` compares the pace of the sequence with the original, where
1.000 is the same, and can be `unknown`. `late` counts updates that started
late. It measures the game's updates, not the images on your display. For
those, find the `phase=replay requested_ms=33.33` summary and check `n`, `p50`,
`p95` and `late`.

A third line, `[REPLAY-TRACE] end <replay|scene> seq=<n> ...`, counts what the
game drew in that sequence. The most useful fields are:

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
which the game draws after the recording has stopped and its cameras are gone.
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
