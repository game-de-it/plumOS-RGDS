# Network and USB

[日本語](network.ja.md) · [Guide index](README.md)

Connect from **START → Network Settings**, then open **NW Service** to enable the services you need. Use the device's current IP address for network connections.

| Service | Connection |
| --- | --- |
| SFTP | TCP 22 with SSH active, or 2222 with SFTP alone. Connect as `root`. |
| SSH | TCP 22, user `root`. |
| FTP | TCP 21, user `root`. |
| Samba | Share `SDCARD`, user `root`. View the generated password in **Samba Password** in NW Service. |
| USB ADB | Connect the USB data cable and run `adb devices` on the computer. |

On a fresh install the SSH, SFTP and FTP password is `plumos`. Enable network services only on a trusted network. FTP and SFTP open in the SD card's user data area.
