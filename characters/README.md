# Local character packages

Own work: djultra64.

Folders 1 through 32 are empty in this public distribution. They keep the original Xbox roster until you provide a validated compatible package. The [eight-player download](https://github.com/djultra64/Max-Spin/releases/download/v0.4.1/MaxSpin-Athletes.zip) contains separate patches for slots 9–16. Max Spin applies them to your own game files. `slots.json` records the original selector order and measured roster IDs.

The optional Linux and Windows loaders validate source hashes, both outfits and LODs, bounded resource paths and typed changes before freezing a private asset view. Invalid slots retain their original athlete. Original game files and saves remain user supplied. Both launchers automatically load these folders at session start using the bundled preparation runtime; no separate Python installation is needed. Windows uses native authenticated routes for its frozen archives and needs neither administrator privileges nor filesystem links.

In men's Exhibition singles and doubles, version 2 packages in folders 1 through 16 add
players after Custom, Career and Random. Version 1 packages replace a player.
Use one package per numbered folder and restart after changing a package.
Extract into **Open Mods Folder** in RecompLauncher or the standalone
installation's `characters` folder. Back up existing folders first.

Slots 1 through 16 follow the verified original male selector. Slots 17 through 32 are provisional female native-ID allocations; their visible selector order is unverified.

See [package authoring](AUTHORING.md), [compatibility](../docs/character-compatibility.md) and [wardrobe](../docs/character-wardrobe.md). Preparation and Face Builder tools may require explicitly referenced private preserved research inputs, which are not part of this release.
