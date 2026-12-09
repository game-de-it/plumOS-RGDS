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
