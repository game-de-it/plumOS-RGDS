# Controls and audio

[日本語](operation.ja.md) · [Guide index](README.md)

| Control | Action |
| --- | --- |
| D-pad, A, B in the frontend (FE) | Move, select and go back, respectively. |
| SELECT on the home screen | Opens core settings for the highlighted system. Use the game list to change one game. |
| START in the frontend | Opens the main menu for system, network, apps, reboot, and shutdown. |
| SELECT in the game list | Opens the core settings for the highlighted game. |
| RG button in a game | Opens the emulator menu in supported emulators. |
| SELECT + START in a game | Exits in supported emulators. Hold the chord briefly for DraStic 64. |
| Volume buttons | Change the internal audio output level. |
| START + D-pad Left/Right | Adjusts the display brightness. |
| Short press on the button to the right of the R mark | Shows or hides the lower-screen control panel, including during supported dual-screen games. |
| Long press on that control button | Turns the lower backlight off. Press again to wake it. The lower display lights up after a reboot. |

## Launching from the PSP game list

Games launched from **PSP** in the frontend use **PPSSPP 2.0 MaliSX2** by default. To change the version or renderer for a game, press **SELECT** in the game list and use D-pad Left/Right on the **CORES** row. The other choices are 2.0 OpenGL ES, 1.20.4 MaliSX2, and 1.20.4 OpenGL ES. If the selected name is too wide, it scrolls after a short pause. [Games and saves](storage.md#ppsspp)

## Opening PPSSPP from Apps

The frontend's **START → Apps** menu lists **PPSSPP 2.0** and **PPSSPP 1.20.4** separately. Select a version to open its main menu using MaliSX2. From there, you can open PPSSPP settings or choose a game from PPSSPP's own list.

## Display and audio

Use **System Settings** for volume, audio output and display options. UI language is under **System Settings → Language**. Open **UI Settings → UI Mode** to switch Text and Graphic modes. In a game list, **X** switches to the gallery. **Lid Suspend** is controlled by System Settings.

Use **Performance Settings → CPU Governor** to set the policy for the selected system, or open the game list's **SELECT** menu to set it for a single game. When you launch a game with **Performance**, every emulator requests the highest CPU, GPU and memory clocks allowed by the device and restores the previous settings on exit. Temperature-based throttling stays active.

The control panel displays CPU, GPU, and memory use, refreshed every two seconds while visible. Tap the upper or lower slider to set the corresponding panel brightness. Both brightness values are saved.

## RetroArch display and shaders

For standard software-rendered cores, fractional upscaling blends pixel boundaries even with bilinear filtering off. Integer-scaled axes use nearest-neighbor sampling. Press RG by itself to open the Quick Menu when a RetroArch hotkey modifier is configured.

**Try a preset in a running game**

1. Highlight a game, open **SELECT → CORES** and pick an entry starting with **RA:**. Press **B** to return, **A** to launch and **RG** to open the menu.
2. Open **Quick Menu → Shaders** and turn on **Video Shaders**. **Load Preset** appears.
3. Open **Load Preset** and pick a file below. From the initial `frontend/config/retroarch/shaders/` directory, choose **Parent Directory** three times to reach `frontend/`. For shared presets, open **share → retroarch → shaders**. For Game Gear presets, open **config → shaders**. Selecting a file applies it. Use **Apply Changes** after changing shader passes or filters.
4. To use the preset with the same renderer next time, choose **Manage Presets → Save Game Preset**. **Save Core Preset** applies to every game using that core, including games from other systems. To apply a preset to one system, follow the instructions below.

Browse to these folders in the RetroArch file browser.

- Shared presets live in `/storage/plumos-rgds/frontend/share/retroarch/shaders/`.
- Game Gear-specific presets live in `/storage/plumos-rgds/frontend/config/shaders/`. The game launcher populates that directory.

| Effect | Folder | Preset |
| --- | --- | --- |
| CRT-Pi | Shared | `crt/crt-pi.slangp` |
| GBA reflective LCD | Shared | `gba-native-lcd/gba-reflective-v2.glslp` or its `.slangp` version |
| Game Boy LCD | Shared | `mgb-native-lcd/mgb-grain-fade.glslp` or its `.slangp` version |
| Game Gear LCD | Game Gear-specific | `gamegear-lcd.glslp` or `gamegear-lcd-panel-only.glslp` |

**GLSL (`.glslp`) uses OpenGL ES. Slang (`.slangp`) uses Vulkan.** **Load Preset** shows formats for the current renderer. To try CRT-Pi in a game that started in OpenGL ES, set the launch preset below and restart the game from the frontend. The launcher selects MaliSX2 Vulkan for compatible cores.

**Set a launch preset per system**

Create a `Shaders` folder at the root of the SD card's `PLUMOS` volume, beside `Roms`. Find the ID under the system name in [Supported systems](supported-systems.md). Create a plain text file named `<system-id>.txt` in `Shaders` and put the relative path to the preset on its first line. For bundled presets, use `crt/crt-pi.slangp` in `Shaders/sfc.txt`, `mgb-native-lcd/mgb-grain-fade.glslp` in `Shaders/gb.txt`, or `gba-native-lcd/gba-reflective-v2.glslp` in `Shaders/gba.txt`. Relaunch the game from the frontend to apply the setting. Delete the text file to clear the launch preset.

**Add a third-party shader**

Extract the archive and copy the preset, its shader files, and any textures into `PLUMOS/Shaders/`, keeping their directory structure. For example, place `PLUMOS/Shaders/CustomLCD/screen.glslp` together with the files it references. To try it in game, open `/storage/user/Shaders/CustomLCD/` from **Load Preset**. To use it when launching SNES games, put `CustomLCD/screen.glslp` in `PLUMOS/Shaders/sfc.txt`. Use ASCII letters, digits, hyphens, underscores, and periods in file and folder names, and keep the preset's relative references intact.
