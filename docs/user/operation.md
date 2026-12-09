# Controls and audio

[日本語](operation.ja.md) · [Guide index](README.md)

| Control | Action |
| --- | --- |
| START in the frontend | Opens the main menu for system, network, apps, reboot, and shutdown. |
| RG button in a game | Opens the emulator menu on supported launch paths. |
| SELECT + START in a game | Exits on supported launch paths. Hold the chord briefly for DraStic 64. |
| Volume buttons | Change the internal audio output level. |
| START + D-pad Left/Right | Adjusts the display brightness. |
| Short press on the button to the right of the R mark | Shows or hides the lower-screen control panel, including during supported dual-screen games. |
| Long press on that control button | Turns the lower backlight off. Press again to wake it. The lower display lights up after a reboot. |

## Display and audio

Use **System Settings** for volume, audio output and display options. UI language is under **System Settings → Language**. Open **UI Settings → UI Mode** to switch Text and Graphic modes. In a game list, **X** switches to the gallery. **Lid Suspend** is controlled by System Settings.

The control panel displays CPU, GPU, and memory use, refreshed every two seconds while visible. Tap the upper or lower slider to set the corresponding panel brightness. Both brightness values are saved.

### CRT and LCD shaders in RetroArch

The RetroArch launcher checks `PLUMOS/Shaders/<system-id>.txt`. Put the preset path on one line. For example, `Shaders/sfc.txt` can point at `crt/crt-pi.slangp` when that preset is available. Keep the preset with the shaders and textures it references. Compatibility depends on the selected core and graphics backend.
