# Troubleshooting

## The court is covered by stretched triangles

We reproduced this in Melbourne on a Radeon integrated in an AMD Raphael
processor under Linux, even at 720p. Max Spin prefers a compatible discrete
GPU when the system makes it available. Check the **[PC-GPU]** entries in
the game log for the adapter selected by each mode. If the computer has
two GPUs, try launching on the dedicated card. The same match and replay
displayed correctly on the RX 9070 XT with RADV. A fix for the integrated
GPU is still pending.

## Start Career returns to the Player Creator

In v0.2.0, previewing or buying a hairstyle or accessory in the Salon could
prevent the player from being saved. So could using **Regenerate player**
several times. Update to v0.2.1 or newer. If it still happens, keep `MaxSpin.log` and note every screen you visited, including
**Regenerate player**, before choosing Begin Career.

## Upgrading from an older standalone build

Use a new folder for the new version. Keep the original installation and
its Saves folder. From the installed copy, close the game after saving a
test player, open it again and confirm **Career → Continue Career**. A
save from an older version that never wrote the player data may be
incomplete. Do not overwrite the only copy while troubleshooting.

## ISO or installation cannot be prepared

Extract the archive first if the file ends in `.7z`. Choose **Top Spin (USA)
(En,Fr,De).iso** for the original Xbox. The European edition can have the
same languages and file size. Compare the [disc identifiers](install.md#checking-the-disc).
Choose a writable new or empty folder. The installer checks the contents and
available space. An extracted USA disc folder with `default.xbe` also works.

If v0.2.1 or older says **This file differs from the original: default.xbe**
for the full Redump image, the ISO is fine. Those versions only recognized the
executables of a trimmed XISO. Use v0.2.2 or newer.

## Vulkan cannot start

Max Spin requires an integrated or discrete GPU that supports Vulkan 1.1 or
newer. For exit code 123, check the graphics driver for the display you
are using. Open **Logs** and look for `[PC-GPU]` in `MaxSpin.log`. It names
the selected adapter and driver or records why no adapter was selected.
Keep the log before trying again. Your saves and the ISO can stay in place.

For exit code 124, Vulkan started but could not finish a frame. Include
the last `[D3D8-VK]` lines and the settings in the report. Try 1280 × 720
with SSAA off to check whether the problem depends on the render size.

## Stuck at Press Start

Bring the game window to the foreground. Press and release Start or the
bottom face button. On a keyboard press and release Enter. If the screen
stays on Press Start, keep `MaxSpin.log` and note whether either device
worked. For a diagnostic run, set `TOPSPIN_INPUT_STATUS=1` before starting.
The input log records focus, the initial port change and the players
enabled by the menu. The keyboard and the first controller share player 1.

## For source builds

## An image has not been built

Generate every required module before configuring the complete build. Building only the main game module is insufficient for menus and transitions into other modes. Use the same build directory for all modules and the launcher.

## CMake cannot find SDL3, Vulkan, or shaderc

Install development headers as well as the runtime libraries. A Vulkan loader alone is not the complete build dependency set. Configure `SDL3_DIR` with the directory containing your installation's SDL3 CMake package when it is outside the default search paths. Vulkan and shaderc also require compatible headers and libraries.

## Original prompts appear or Graphics Options is missing

Generate the local resources described in the build instructions. Those caches are derived from your game files and are deliberately excluded from the repository. Copying a previous user's cache is not a supported preparation step. Restart after preparing the resources.

## Controller prompts use the wrong layout

Select the controller family manually in Graphics Options. For Nintendo, Confirm on the bottom face button should show **B**, and Cancel on the right face button should show **A**. Include the controller model, selected family, physical button pressed, displayed label, and resulting action in an issue report.

## A graphics setting will not apply

Use Save and restart the whole application. Unsupported combinations are skipped or rejected. Reset the graphics preferences file with the application closed if a previous configuration prevents startup. Keep save files intact.

## Black screen, rendering defects, or a crash

Keep the current log before changing settings. Include the selected game mode,
the action immediately before the failure, the internal resolution, AA and the
window mode. If a loading icon or dialog remains on top, record whether the menu
behind it still moves. Compare a windowed 720p run with SSAA off. Include the
`[RASTER]`, `[FRAME-PACING]` and `[GPU]` lines if present.

For a stuck loading ball, include whether you just tried to load a saved
tournament and whether a Career or player warning appeared. For a dialog
that stays open, include its text, the buttons pressed and which menu item
received the next input. A short recording can help distinguish the two.

If Max Spin displays a disc error after the menu opened, keep any `[PC-IO]`
and `[MENU-DISK]` lines from before the error. They distinguish a failed music
read or cache copy from a later interruption while switching to Stop.

## Career appearance and saves

Some Career clothing or appearance materials can render black, and some clothing previews can omit items. A successful save and reload does not establish that every material or appearance is correct. Complete Career progression and visual recovery following a failed save are still being tested.

Keep a backup of the complete save folder with Max Spin closed. Report the screen and appearance affected, and whether the issue also occurs after closing and reloading. Do not upload your save files with a public issue report.

Record whether the failure happened on the first save, on overwrite or on
reopening a player. A message containing `coherent source set incomplete` means
the renderer could not supply a complete set of appearance resources. A
`Save transaction rejected` line indicates the file transaction failed.

## Reporting a problem

Include the Max Spin revision, operating system, graphics driver version,
settings and reproduction steps. Use **Open Logs Folder** in RecompLauncher
or `Logs/MaxSpin.log` in a portable installation. The previous two runs end
in `-1.log` and `-2.log`. A Linux source checkout uses `native-linux/logs/`.
Remove account names, personal file paths, network details and any save contents
before sharing a log. Do not attach executable images, disc images, extracted
game assets or generated translations.
