# Frontend and emulator changes

[日本語](frontend-emulators.ja.md) · [Guide index](README.md)

- [Runtime packaging](../../scripts/pack-emulator-runtime.sh) installs the catalog and launchers. Keep each profile and executable aligned. [Nintendo DS installer](../../scripts/nds/install-launchers.py) · [Saturn and Atari defaults](../../scripts/apply-core-defaults.py)
- RetroArch uses plumOS-RK3566's faster DRM blit and fractional scaling filters (`da2c27f`, `c8f5fa3`, and `dcc49ec`). Software-rendered cores default to OpenGL ES on KMS. melonDS uses the dual-screen DRM path. Explicit shaders and MaliSX2 profiles use their dedicated paths. [RetroArch build patches](../../scripts/retroarch/apply-scaling-patches.sh)
- Test through the FE. Check controllers, the RG menu, SELECT + START, return to FE and ALSA audio. For dual-screen games, check both LCDs, touch and the overlay.
- [Nintendo 3DS launchers](../../scripts/3ds/) should open the same decrypted `.cci` in Pocket Native with its [converted `title.so`](../user/3ds.md) beside it and in standalone Azahar after moving that library out of the game folder. For Saturn, [Pirry patches](../../scripts/saturn/) need testing with data and audio tracks together.

### MAME 2010

The [fetch script](../../scripts/fetch-mame2010.sh) verifies the tested Libretro Buildbot AArch64 binary by SHA-256. The binary identifies its source as `9c8fd09`. The [installer](../../scripts/install-mame2010.py) stages the core, its information file, license notice and separate ROM folder entry. Retain the license notice and the corresponding source required by the non-commercial license when redistributing. [Core source and license](https://github.com/libretro/mame2010-libretro/tree/9c8fd0918d20fabcd0d9697a3b7adc92a46b1628)
