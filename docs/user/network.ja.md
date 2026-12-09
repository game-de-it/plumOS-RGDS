# ネットワークとUSB

[English](network.md) · [ガイド目次](README.ja.md)

**START → Network Settings** でWi-Fiへ接続し、**NW Service** で必要なサービスを有効にします。ネットワーク経由の接続には、本体に表示される現在のIPアドレスを使います。

| サービス | 接続方法 |
| --- | --- |
| SFTP | SSH併用時はTCP 22、SFTP単独なら2222。ユーザーは `root`。 |
| SSH | TCP 22、ユーザーは `root`。 |
| FTP | TCP 21、ユーザーは `root`。 |
| Samba | 共有名は `SDCARD`、ユーザーは `root`。生成されたパスワードはNW Serviceの **Samba Password** に表示されます。 |
| USB ADB | データ通信用のUSBケーブルで接続し、パソコンから `adb devices` を実行します。 |

SSH・SFTP・FTPの初期パスワードは `plumos` です。ネットワークサービスは信頼できるネットワークで使ってください。FTPとSFTPで接続すると、SDカードの利用者領域を開きます。
