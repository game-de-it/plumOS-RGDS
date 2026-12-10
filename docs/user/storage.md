# Games and saves

[日本語](storage.ja.md) · [Guide index](README.md)

## Games and BIOS

| Path on the `PLUMOS` volume | Contents |
| --- | --- |
| `Roms/<system>/` | Your game dumps. Use the system folders created at first boot, such as `nes`, `nds`, `3ds`, and `saturn`. Keep each disc image and its companion files together. |
| `BIOS/` | Firmware dumps required by some emulators. Required filenames vary by core. |
| `Images/` | Frontend artwork. |
| `Saves/pocket-native/` | Pocket Native game saves and generated cache. |

Disc descriptors such as `.cue` or `.m3u` must reference files kept with them. [System folders and extensions](supported-systems.md) · [BIOS filenames](bios.md)

## Library and artwork

After adding games, open **START → UI Settings → Refresh TOP**. To fetch artwork over Wi-Fi, use **START → Apps → Scraping**. Match the artwork name to the game and use the appropriate folder under `Images/`.

## Saves and backups

Exit the emulator first. For a complete backup, copy the whole card. For a file-level backup, use SFTP or ADB to reach `/storage/plumos-rgds/frontend/` in addition to the visible `PLUMOS` volume. Make an in-game save before changing cores. Save states are generally tied to the emulator and version.

| Emulator | Save data on this card |
| --- | --- |
| RetroArch | `saves/` and `states/` under the frontend directory |
| PicoArch | `saves/<system-id>/` and `state/picoarch/` under the frontend directory |
| DraStic 64 | `saves/drastic64/` and `states/drastic64/` under the frontend directory |
| DSperate and DSperate-MaliSX2 | `saves/dsperate/` and `states/dsperate/` under the frontend directory |
| ARMSX2 | `state/standalone/armsx2/ARMSX2/memcards/` and `sstates/` under the frontend directory |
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
