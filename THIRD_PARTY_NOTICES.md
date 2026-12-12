# Third-party notices for plumOS-RGDS

[日本語](THIRD_PARTY_NOTICES.ja.md) · [README](README.md)

The project [MIT License](LICENSE) covers original plumOS-RGDS code and documentation. Upstream code and modifications to it, ports, binaries, libraries, fonts, images, logos and game screenshots remain subject to their respective terms. Check copyright notices and any `SPDX-License-Identifier` in individual files. The project MIT grant does not cover the entire disk image.

## Finding licenses in v0.1.0

[Connect over SFTP](docs/user/network.md) and enter `/run/plumos-rgds/emulators/` in the remote path field. Paths below are relative to that folder. For example, open `/run/plumos-rgds/emulators/licenses/RetroArch-COPYING` for RetroArch. Web links open on GitHub.

| Selected component | Bundled notices or references |
| --- | --- |
| RetroArch / PicoArch | `licenses/RetroArch-COPYING` · `licenses/RetroArch-Assets-COPYING` · `licenses/picoarch-LICENSE` |
| MAME 2010 | `licenses/mame2010.LICENSE` · [MAME 0.139](https://github.com/libretro/mame2010-libretro/blob/9c8fd0918d20fabcd0d9697a3b7adc92a46b1628/docs/license.txt) |
| Nintendo DS | `licenses/melonds.LICENSE` · `licenses/dsperate-LICENSE` · `licenses/drastic-upstream-NOTICE.txt` · `licenses/drastic64-LICENSE.txt` · `licenses/superdrastic-LICENSE` · `licenses/superdrastic-THIRD_PARTY.md` |
| Nintendo 3DS | `licenses/azahar-LICENSE` · `licenses/pocket-native-LICENSE` · [Pocket Native v0.6.6](docs/licenses/pocket-native-0.6.6.txt) · [Pocket Native credits](https://github.com/whovian64/pocket-native/blob/v0.6.6/CREDITS.md) |
| YabaSanshiro-Pirry | `emulator/standalone/yabasanshiro-pirry/COPYING.txt` |
| PPSSPP 1.20.4 / 2.0 | `licenses/ppsspp-LICENSE.txt` · `emulator/standalone/ppsspp-2.0/licenses/` |
| ARMSX2 | `emulator/standalone/armsx2/licenses/` · `emulator/standalone/armsx2/resources/` |
| MaliSX2 / Vulkan | `emulator/standalone/ppsspp/vulkan/licenses/` |
| Arm Mali (Pocket Native) | `emulator/standalone/pocket-native/gles/END_USER_LICENCE_AGREEMENT.txt` |
| CRT-Pi / GBA Native LCD / MGB Native LCD | `share/retroarch/shaders/crt/LICENSE` · `share/retroarch/shaders/gba-native-lcd/LICENSE` · `share/retroarch/shaders/mgb-native-lcd/LICENSE` |
| PortMaster / Python / Pyxel | `apps/portmaster/upstream/PortMaster/licenses/` · `apps/python/lib/python3.11/LICENSE.txt` · `apps/pyxel/site/` |
| SSH / SFTP / FTP / Samba | `share/rgds-network/licenses/` |

## Other components and redistribution

- Licenses vary by core. Find the core name in [Supported systems](docs/user/supported-systems.md), then check the bundled `licenses/` directory and upstream terms for that version. MAME 2010 restricts commercial use.
- For bootloaders, kernel, device trees, drivers and firmware from the Anbernic image, see the [design and provenance notes (Japanese)](docs/plumos-rgds-design.md) and the terms from each supplier.
- [Pocket Native v0.6.6](docs/licenses/pocket-native-0.6.6.txt) has separate terms for its logo and icon. Forks need written approval to use them. Without that approval, replace them with original artwork, including logos embedded in executables. The plumOS-RGDS v0.1.0 shader preparation screen uses the plumOS logo.
- Check the DraStic executable and integration code separately. For ARMSX2’s `patches.zip`, we have not confirmed blanket permission to redistribute the collection in a third-party disk image. [Source and review notes (Japanese)](docs/plumos-rgds-design.md#playstation-2のゲームパッチ)
- Before redistributing any component, including those omitted here, check its version-specific terms for notices, corresponding source and any separate permissions. This index does not grant permission.
