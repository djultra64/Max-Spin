# Controls

Max Spin maps **actions** to physical controls. Controller names and glyphs follow the active controller family: Xbox, PlayStation, or Nintendo Switch. Keyboard input is supported, although some original prompts still show controller symbols during keyboard use. Automatic controller selection is intended to follow the last active controller, without requiring a separate control configuration.

## Default face buttons

| Action | Position | Xbox | PlayStation | Nintendo Switch |
| --- | --- | --- | --- | --- |
| Confirm / normal shot | Bottom | A | Cross | B |
| Cancel / topspin | Right | B | Circle | A |
| Alternate / slice | Left | X | Square | Y |
| Help / lob | Top | Y | Triangle | X |

Nintendo swaps both A/B and X/Y relative to Xbox. The table names the actual physical button for each layout. A family selection changes the displayed names and glyphs; it does not silently move the action to a different position.

Move with the left stick or directional controls. Pause uses Start, Menu, Options, or Plus, according to the controller. Back uses Back, View, Share, or Minus. Some screens retain original game-specific controls.

Keyboard defaults for the four face-button actions are **Space**, **Escape**, **U**, and **I**, in the same order as the table. Pause is **Return** and Back is **Tab**. Arrow keys provide directional input; **W/A/S/D** map to the left stick and **T/F/G/H** to the right stick.

## At Press Start

Press **Start** (Menu on an Xbox-style controller), or **Enter** on the
keyboard. Use the bottom face button or **Space** to confirm in the menus.
Keep the game in the foreground. After switching windows or reconnecting,
release any buttons you were holding before pressing them again.

A receiver can appear in SDL before it accepts input. The reader retries
while that endpoint is unavailable. A quick tap between two polls reaches
the next game update once. Standard controllers such as an xpad receiver
use the four reported face labels to select a matching prompt family.

For a test session, set `TOPSPIN_INPUT_STATUS=1` before launching. Look for
`[INPUT-STATUS]` in `MaxSpin.log`. It reports window focus, the controller
type and supported buttons, the first focused pad press and the first
delivery to each player. It also reports the first group of ports that
connected. With `TOPSPIN_SCENE_TRACE=1` it shows when the menu enables
those players. A mask of `0x1` includes player one. These checks do not
record a sequence of buttons.

## Controller family

Use **Controller Prompts** in Graphics Options when automatic detection reports the wrong family. Available families are Auto, Xbox, PlayStation, and Nintendo. The choice is shared during transitions between game modes. Device and controller testing is still ongoing; report mismatches with both the displayed prompt and the action produced by the physical button.

For a launch-time override on Linux:

```sh
TOPSPIN_CONTROLLER_FAMILY=nintendo bash native-linux/play.sh
```

The accepted values are `auto`, `xbox`, `playstation`, and `nintendo`; `switch` is also accepted as an alias.

## Vibration and focus

The nine supported USA modules send both motor strengths to the SDL3 gamepad
assigned to the player. Changing button labels does not move a player's
output to another controller. Losing focus or entering the host interface
cancels the active effect. A replacement pad starts at rest.

For diagnosis, launch with `TOPSPIN_NATIVE_RUMBLE=0` to route vibration
through the original output path. This does not turn off the in-game
vibration setting. A rotated diagnostic hub or a non-SDL input backend also
uses that path. Physical device testing is still in progress.

## Controller connections in development builds

All nine supported USA modules can use SDL3 for controller discovery, input
and vibration. By default a player keeps their slot when a pad disconnects.
The keyboard shares player one's slot. Look for `ports=PC` in the session log.

* `TOPSPIN_NATIVE_PORTS=1` selects this default. It skips the original USB
  setup when the title, native reader and vibration adapter have been verified.
* `TOPSPIN_NATIVE_PORTS=live` adds removal and replacement notifications.
  A keyboard that is still present keeps the shared slot connected.
* `TOPSPIN_NATIVE_PORTS=0` restores USB compatibility for comparison.
  The game also uses it for USB diagnostics and unsupported configurations.

These options affect all modes in a session. The change still needs in-game
testing with physical controllers on each operating system.

## Optional action remapping

Advanced users can set `TOPSPIN_BIND_<ACTION>` for controller positions and `TOPSPIN_KEY_<ACTION>` for keyboard bindings before launch. Action names are `CONFIRM`, `CANCEL`, `ALTERNATE`, `HELP`, `NORMAL_SHOT`, `TOPSPIN`, `SLICE`, `LOB`, `PAUSE`, and `BACK`.

For example, swapping menu Confirm and Cancel together avoids assigning two active actions to one button:

```sh
TOPSPIN_BIND_CONFIRM=east TOPSPIN_BIND_CANCEL=south bash native-linux/play.sh
```

Use positions such as `south`, `east`, `west`, and `north`, rather than a controller's printed face-button letters. Prompts are derived from the applied action binding. Duplicate physical bindings within one active context are rejected. These advanced overrides are not a graphical remapping interface.
