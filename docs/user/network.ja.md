# ネットワークとUSB

[English](network.md) · [ガイド目次](README.ja.md)

**START → Network Settings** でWi-Fiへ接続し、**NW Service** で必要なサービスを有効にします。ネットワーク経由の接続には、本体に表示される現在のIPアドレスを使います。

| サービス | 接続方法 |
| --- | --- |
| SSH / SFTP | TCP 22。初期ログインは `root` / `plumos`。SFTPを有効にするとSSHも起動します。 |
| FTP | TCP 21。匿名で利用者領域に接続します。日本語などのファイル名にはUTF-8を使います。 |
| Samba | 共有名は `SDCARD`。初期ログインは `plumos` / `plumos`。 |
| USB ADB | データ通信用のUSBケーブルで接続し、パソコンから `adb devices` を実行します。 |

FTP・SFTP・SambaはSDカードの利用者領域を開きます。SSHを停止するとSFTPも停止します。ネットワークサービスは信頼できるネットワークで使ってください。
