# plumOS-RGDS user guide

[日本語](README.ja.md) · [Project home](../../README.md) · [Developer guide](../developer/README.md)

[Install](#install) · [Games and saves](#games-and-saves) · [Controls](#controls) · [Network and USB](#network-and-usb) · [Updates](#updates) · [Troubleshooting](#troubleshooting)

## Install

1. Obtain the RG DS image and its SHA-256 manifest from the same release. Verify the file you downloaded with `shasum -a 256 <filename>` on macOS or `sha256sum <filename>` on Linux. Compare the result with the line for that file in the manifest.
2. Write the image to a spare microSD card of at least 8 GB. Use the compressed `.img.gz` if your writer can read it, or extract it and write the `.img`. Verify the target before writing because imaging overwrites the card.
3. Insert the card in the RG DS and turn it on. Wait for setup and the frontend (FE). The first boot creates the `PLUMOS` data volume, which you can open from a computer with a card reader.
4. Shut down the RG DS from the START menu before removing the card.

## Games and saves

| Path on the `PLUMOS` volume | Contents |
| --- | --- |
| `Roms/<system>/` | Your game dumps. Use the system folders created at first boot, such as `nes`, `nds`, `3ds`, and `saturn`. Keep each disc image and its companion files together. |
| `BIOS/` | Firmware dumps required by some emulators. Required filenames vary by core. |
| `Images/` | Frontend artwork. |
| `Saves/pocket-native/` | Pocket Native game saves and generated cache. |

Use **A** to open an item or start a game and **B** to go back. Press **SELECT** on a system or game to check the emulator choices. Prefer the plumOS default when trying a game for the first time. RG DS defaults include DSperate with MaliSX2 for Nintendo DS, Pocket Native for Nintendo 3DS, YabaSanshiro-Pirry for Saturn, and A5200 for Atari 5200. [Nintendo 3DS setup and Pocket Native](3ds.md)

The card also holds a Linux `/storage` partition. Many emulators keep saves, states, or settings under `/storage/plumos-rgds/frontend`. Back up the whole card before rewriting it if you need those files. Save states can depend on the emulator and its version. Make an in-game save before changing emulators.

## Controls

| Control | Action |
| --- | --- |
| START in the frontend | Opens the main menu for system, network, apps, reboot, and shutdown. |
| RG button in a game | Opens the emulator menu on supported launch paths. |
| SELECT + START in a game | Exits on supported launch paths. Hold the chord briefly for DraStic 64. |
| Volume buttons | Change the internal audio output level. |
| START + D-pad Left/Right | Adjusts the display brightness. |
| Short press on the button to the right of the R mark | Shows or hides the lower-screen control panel, including during supported dual-screen games. |
| Long press on that control button | Turns the lower backlight off. Press again to wake it. The lower display lights up after a reboot. |

The control panel displays CPU, GPU, and memory use, refreshed every two seconds while visible. Tap the upper or lower slider to set the corresponding panel brightness. Both brightness values are saved.

## Network and USB

Connect from **START → Network Settings**, then open **NW Service** to enable the services you need. Use the device's current IP address for network connections.

| Service | Connection |
| --- | --- |
| SFTP | TCP 22 with SSH active, or 2222 with SFTP alone. Connect as `root`. |
| SSH | TCP 22, user `root`. |
| FTP | TCP 21, user `root`. |
| Samba | Share `SDCARD`, user `root`. View the generated password in **Samba Password** in NW Service. |
| USB ADB | Connect the USB data cable and run `adb devices` on the computer. |

On a fresh install the SSH, SFTP and FTP password is `plumos`. Enable network services only on a trusted network. FTP and SFTP open in the SD card's user data area.

## Updates

1. Download the signed runtime update for **RG DS** and extract the ZIP.
2. Place the three files from its `Updates` folder directly in `PLUMOS/Updates/`. Keep their names and capitalization.

   ```text
   plumOS-RGDS-runtime.squashfs
   plumOS-RGDS-runtime.sha256
   plumOS-RGDS-runtime.sig
   ```

3. Open **START → System Settings → System Update**. Keep the unit powered while the update verifies, stages the runtime, and reboots. The next boot promotes the new runtime and may take longer than usual.
4. Check the System and runtime versions in **System Settings → Information**. Runtime updates apply to the frontend and emulator bundle. The System version continues to identify the base image.

## Troubleshooting

- If the computer cannot see `PLUMOS`, finish the first boot, then shut down and reconnect the card. The card also contains Linux partitions, which some computers may offer to format. Cancel those prompts.
- If a game is missing, check its folder name, file extension, and any companion files. After copying, restart the frontend or the device to refresh the library.
- If an update is rejected, check that the three files came from the same package and are directly under the case-sensitive `Updates` folder. An already-installed runtime is also rejected.
- If boot fails, try the original SD card or write the verified image to a spare. Preserve the failing card if it contains saves you need to recover.
