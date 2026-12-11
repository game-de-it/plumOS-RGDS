# Controls and audio

[日本語](operation.ja.md) · [Guide index](README.md)

| Control | Action |
| --- | --- |
| START in the frontend | Opens the main menu for system, network, apps, reboot, and shutdown. |
| SELECT in the game list | Opens the core settings for the highlighted game. |
| RG button in a game | Opens the emulator menu on supported launch paths. |
| SELECT + START in a game | Exits on supported launch paths. Hold the chord briefly for DraStic 64. |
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

### RetroArch display and shaders

For standard software-rendered cores, fractional upscaling blends pixel boundaries even with bilinear filtering off. Integer-scaled axes use nearest-neighbor sampling. Press RG by itself to open the Quick Menu when a RetroArch hotkey modifier is configured.

The RetroArch launcher checks `PLUMOS/Shaders/<system-id>.txt`. Put the preset path on one line. For example, `Shaders/sfc.txt` can point at `crt/crt-pi.slangp` when that preset is available. Keep the preset with the shaders and textures it references. Compatibility depends on the selected core and graphics backend.
