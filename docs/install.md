# Install Max Spin from your Xbox ISO

You need your own **Top Spin (USA) (En,Fr,De)** for the **original Xbox**
(MS-053). Both the US and European discs list the same three languages.
Choose the **USA** edition. Changing the assistant language or renaming a
European disc does not change its region.

If your disc is inside a `.7z`, extract it first. Select the **.iso** in
the installer. You can also select a trimmed XISO, or use **Choose folder**
for the root of an extracted disc containing `default.xbe`.

## RecompLauncher

In [RecompLauncher](recomplauncher.md), use **Easy
Setup**, select the USA ISO and wait for preparation to finish. **Play**
uses the retained game copy. Reinstalling the launcher package does not
require a second disc selection while that copy is intact. Use the launcher's
Saves, Logs and Mods actions to find your files.

## Standalone

Download and extract the complete `Windows-x64.zip` for Windows or
`Linux-x64.tar.gz` for Linux. On Linux you can also use the AppImage. Mark it
as executable, open it and choose a separate writable folder in the wizard.

1. Open **MaxSpin.exe** on Windows or **MaxSpin.sh** on Linux.
2. Choose **English** or **Español**, then select **Top Spin (USA) (En,Fr,De).iso**.
3. Choose a new or empty folder for the portable installation and click **Set up Max Spin**.
   Pick a normal local folder with a short path, outside the downloaded package.
   Avoid OneDrive folders.

Max Spin extracts the ISO, checks that the game is compatible and prepares its
resources automatically. When preparation finishes, click **Play**. You do not
need Python, a terminal, PowerShell or administrator
access. The package includes its preparation tools and runtime libraries.
You need an integrated or discrete GPU with a driver that supports Vulkan 1.1 or newer.
Max Spin prefers a compatible discrete GPU. On Linux, the integrated Radeon
in AMD Raphael processors can show [distorted geometry in Exhibition](troubleshooting.md#the-court-is-covered-by-stretched-triangles). If startup fails, update the
graphics driver and check the `[PC-GPU]` line in `MaxSpin.log` for the
adapter and driver selected by the game. Software adapters are unsupported.

The ISO stays unchanged and can be disconnected after installation. The
Windows PC edition, European disc and files from other consoles are incompatible.
You never need to select an individual game executable.

## Checking the disc

These identifiers refer to the ISO **after** extracting any archive.

| Top Spin USA | Bytes | CRC32 | SHA-1 |
| --- | ---: | --- | --- |
| Full XGD1, [Redump Xbox DAT](http://redump.org/datfile/xbox/) | 7,825,162,240 | `0cba787b` | `dd1c61bb180c48d8ca54e1cfacc5dbacafd0e628` |
| Trimmed XISO verified in this project | 2,721,906,688 | `613c9399` | `122ff5a74c3b84735a5df717cfb627a09db741c8` |

The tested XISO has SHA-256
`a6fd9604504030346e3958ecbac3b7d48fb6be3f98534f3a2f601bca4658ce13`.
It contains 766 files and matches all nine supported executable images.

Common trimming tools also change one byte in each executable to skip the
Xbox media check. Setup recognizes the untouched executables on a full disc
image and applies the same change to its own copy. Your ISO stays as it is.
Any other difference is rejected.

Different XISO layouts can have different hashes. Setup checks the contents
before accepting a copy. The European XISO tested here has the same byte
count, so size alone does not identify the disc.

## Portable folder

Open the installed **MaxSpin.exe** or **MaxSpin.sh** to play again. The complete
folder can be moved to another writable location on a compatible computer of the
same operating system. Keep its contents together. Everything Max Spin creates
belongs inside that folder:

- `assets/`: game data extracted from your ISO.
- `Saves/`: your progress.
- `Settings/`: `graphics.ini` for [graphics and game language](graphics.md#settings-file),
  and the optional `controls.ini` for [keys, vibration and dead zones](controls.md#keyboard-vibration-and-dead-zone-settings).
- `Cache/` and `native-linux/cache/`: resources, shaders and temporary sessions.
- `Logs/` holds `MaxSpin.log` and the previous two session logs on both platforms.
  Older installations may also have a log in `Saves/`.

The installer creates no system installation, registry settings, desktop
shortcuts or files in AppData/home configuration folders. Existing system
graphics drivers and operating-system components are used normally.

If installation fails or you cancel, the assistant removes the unfinished files
it created and allows another attempt. It does not reuse an incomplete install.
An occupied destination is refused; choose a new or empty folder.

## Game language

The USA disc contains English, French and German. The game starts in English.
To change it, choose **Game language** in RecompLauncher. In a standalone copy,
close Max Spin and edit the `language` line in `Settings/graphics.ini`:

```ini
language=french
```

Use `english`, `french` or `german`, then start the game again. If the line is
missing, add it. Menus added for PC, such as Graphics Options, stay in English.
The setup wizard has its own language buttons for English and Spanish.

## Optional athlete packages

Put compatible packages in the numbered `characters/1` through `characters/32`
folders inside the installed game, then restart Max Spin. Both platforms use the
same format and bundled preparation tools. No separate Python installation is
needed. See [package authoring](../characters/AUTHORING.md).

## Building from source

See the [build instructions](build.md) and [Windows development](windows.md).
Known limitations are listed in the [README](../README.md#known-limitations).
