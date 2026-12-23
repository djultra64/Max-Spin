# Max Spin documentation

Own work: djultra64.

## Playing

- [Install](install.md)
- [RecompLauncher, command line and backups](recomplauncher.md)
- [Controls](controls.md)
- [Graphics](graphics.md)
- [Troubleshooting](troubleshooting.md)
- [Changelog](../CHANGELOG.md)

## Athlete packages

- [Authoring guide](../characters/AUTHORING.md)
- [Native character compatibility](character-compatibility.md)
- [Character wardrobe](character-wardrobe.md)

The public distribution contains empty slots and tooling source. Private athlete artwork, WADs, meshes and Face Builder research inputs are excluded.

## Building and development

- [Linux build](build.md)
- [Windows build](windows.md)
- [Native port audit, architecture, roadmap and validation](native-port/AUDIT.md) (developer notes, in Spanish)

Linux and Windows releases must provide the same user-facing features. The
shared [feature declaration](../FEATURES.json) records both platforms and is checked
by `python tools/check_feature_parity.py`. Packaging refuses mismatched feature
sets or revisions. A matching declaration alone is not proof of parity.
