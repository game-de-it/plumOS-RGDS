# Network and USB

[日本語](network.ja.md) · [Guide index](README.md)

Connect from **START → Network Settings**, then open **NW Service** to enable the services you need. Use the device's current IP address for network connections.

| Service | Connection |
| --- | --- |
| SSH / SFTP | TCP 22. The factory login is `root` / `plumos`. Enabling SFTP also starts SSH. |
| FTP | TCP 21. Connect anonymously to the user data area. File names use UTF-8. |
| Samba | Share `SDCARD`. The factory login is `plumos` / `plumos`. |
| USB ADB | Connect the USB data cable and run `adb devices` on the computer. |

FTP, SFTP and Samba open in the SD card's user data area. Stopping SSH also stops SFTP. Enable network services only on a trusted network.

## Transfer a game from a computer

Connect both devices to the same network. Replace `<IP>`, including the brackets, with the address displayed on the RG DS.

- **SFTP in FileZilla** — Choose SFTP, enter `<IP>` as host, port `22`, user `root` and the initial password `plumos`. Upload `Sample.nes` to the remote directory `/storage/user/Roms/nes/`.
- **Samba** — Enter `\\<IP>\SDCARD` in Windows File Explorer or `smb://<IP>/SDCARD` in Finder under **Go → Connect to Server** on Mac. Copy `Sample.nes` into `Roms/nes/` in the share.

On the RG DS, use **START → UI Settings → Refresh TOP**. To back up saves over SFTP, enter the absolute path of the [save directory](storage.md#saves-and-backups) in the remote path field.

## Copy RetroArch saves to your computer over USB

Install `adb` from Android SDK Platform-Tools on your computer and enable ADB on the RG DS. Open a terminal in a new backup folder on your computer. Run the first command and confirm the RG DS is listed as `device` before running the remaining two.

```sh
adb devices
adb pull /storage/plumos-rgds/frontend/saves ./saves
adb pull /storage/plumos-rgds/frontend/states ./states
```
