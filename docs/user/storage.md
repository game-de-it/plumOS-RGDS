# Games and saves

[日本語](storage.ja.md) · [Guide index](README.md)

## Add your first game

1. Open the card on your computer after [first boot](install.md). `PLUMOS/` denotes the volume itself. Do not create another folder called `PLUMOS` inside it. Over SFTP the same location is `/storage/user/`.
2. Find your console in [Supported systems](supported-systems.md) and check its ROM folder and file extensions. For example, copy an NES dump named `Sample.nes` to `PLUMOS/Roms/nes/Sample.nes`. Keep your game's actual filename.
3. If the selected core [requires BIOS files](bios.md), copy those too. Eject the card safely, insert it with the RG DS powered off and start the device.
4. On the frontend (FE) home screen, select **NES → Sample** and press **A** to play. If the list has not updated after a transfer, use **START → UI Settings → Refresh TOP**.

## Games and BIOS

| Path on the `PLUMOS` volume | Contents |
| --- | --- |
| `Roms/<system>/` | Your game dumps. Use the system folders created at first boot, such as `nes`, `nds`, `3ds`, and `saturn`. See the disc examples below. |
| `BIOS/` | Firmware dumps required by some emulators. Required filenames vary by core. |
| `Images/` | Frontend artwork. |
| `Saves/pocket-native/` | Pocket Native game saves and generated cache. |

### Disc games and multi-disc sets

- For Saturn, if `Game.cue` contains `FILE "Track 01.bin" BINARY`, copy both `Game.cue` and `Track 01.bin` to `PLUMOS/Roms/saturn/`. Include every audio track named by the other `FILE` lines. Choose `Game.cue` in the FE.
- For a two-disc PlayStation game, place `Disc 1.chd`, `Disc 2.chd` and `Game.m3u` in `PLUMOS/Roms/psx/`. Save these two lines as plain text in `Game.m3u`, using the actual disc filenames. Choose `Game.m3u` in the FE.

```text
Disc 1.chd
Disc 2.chd
```

## Library and artwork

Over Wi-Fi, use **START → Apps → Scraping** to fetch artwork. To add a cover manually, save a PNG with the same base name as the ROM. Mirror the folder structure under `Roms/` inside `Images/`.

| ROM | Matching cover |
| --- | --- |
| `PLUMOS/Roms/nes/Sample.nes` | `PLUMOS/Images/nes/Sample.png` |

Use **START → UI Settings → Refresh TOP**, then press **X** in the game list to check the gallery.

## Saves and backups

Save in the game and exit the emulator before copying files. A save state captures the emulator's running session. Load it with the same core and version that created it.

**Copying only the visible `PLUMOS` volume misses some saves.** For a complete backup, shut down and make a disk image of the entire card. For individual files, use [SFTP or ADB](network.md).

The frontend directory below is `/storage/plumos-rgds/frontend/` on the device. For RetroArch, copy both `/storage/plumos-rgds/frontend/saves/` (in-game saves) and `/storage/plumos-rgds/frontend/states/` (save states) to your computer.

| Emulator | Save data on this card |
| --- | --- |
| RetroArch | `saves/` and `states/` under the frontend directory |
| PicoArch | `saves/<system-id>/` and `state/picoarch/` under the frontend directory |
| DraStic 64 | `saves/drastic64/` and `states/drastic64/` under the frontend directory |
| DSperate and DSperate-MaliSX2 | `saves/dsperate/` and `states/dsperate/` under the frontend directory |
| ARMSX2 | `state/standalone/armsx2/ARMSX2/memcards/` and `state/standalone/armsx2/ARMSX2/sstates/` under the frontend directory |
| Pocket Native | `PLUMOS/Saves/pocket-native/<title-id>/user/` |
| Azahar standalone | In-game data in the frontend's `saves/azahar-standalone/`, save states in `PLUMOS/Saves/azahar-standalone/states/` |

### Saturn

YabaSanshiro-Pirry uses `config/standalone/yabasanshiro-pirry/home/.yabasanshiro/` under the frontend directory. It copies the original YabaSanshiro `backup.bin` if the Pirry copy is missing. Back up `backup.bin` and any `.yss` states you want to keep. When restoring a state, select the same Saturn emulator in the FE.

### PPSSPP

PSP games default to 2.0 with MaliSX2. The game list's `SELECT → CORES` menu lets you choose a version and renderer. Apps has separate entries for 2.0 and 1.20.4. The paths below are relative to the frontend directory.

| Data | Location |
| --- | --- |
| In-game saves shared by both versions | `config/standalone/ppsspp/ppsspp/PSP/SAVEDATA/` |
| 2.0 save states and settings | `PPSSPP_STATE/` and `SYSTEM/` under `state/standalone/ppsspp-2.0/config/ppsspp/PSP/` |
| 1.20.4 save states and settings | `PPSSPP_STATE/` and `SYSTEM/` under `config/standalone/ppsspp/ppsspp/PSP/` |

Runtime updates leave 1.20.4 save states in their original folder. To resume from an earlier state with the version that created it, choose a **PPSSPP 1.20.4** profile under **SELECT → CORES** in the game list. Both versions can load your in-game saves.

[Transfer files over SFTP or ADB](network.md)
