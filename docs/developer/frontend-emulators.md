# Frontend and emulator changes

[日本語](frontend-emulators.ja.md) · [Guide index](README.md)

- [Runtime packaging](../../scripts/pack-emulator-runtime.sh) installs the catalog and launchers. Keep each profile and executable aligned. [Nintendo DS installer](../../scripts/nds/install-launchers.py) · [Saturn and Atari defaults](../../scripts/apply-core-defaults.py)
- Test through the FE. Check controllers, the RG menu, SELECT + START, return to FE and ALSA audio. For dual-screen games, check both LCDs, touch and the overlay.
- [Nintendo 3DS launchers](../../scripts/3ds/) handle Pocket Native title.so lookup and Azahar fallback. For Saturn, [Pirry patches](../../scripts/saturn/) need testing with data and audio tracks together.
