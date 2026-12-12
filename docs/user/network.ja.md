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

## PCからROMを転送する

PCとRG DSを同じネットワークに接続します。以下の `<IP>` は、山かっこごと本体に表示されたIPアドレスに置き換えてください。

- **FileZillaでSFTPを使う** — プロトコルを「SFTP」にし、ホストに `<IP>`、ポートに `22`、ユーザーに `root`、初期パスワードに `plumos` を入力します。接続後、リモート側の `/storage/user/Roms/nes/` にPCから `Sample.nes` を転送します。
- **Sambaを使う** — Windowsではエクスプローラーのアドレス欄に `\\<IP>\SDCARD`、MacではFinderの「移動 → サーバへ接続」に `smb://<IP>/SDCARD` を入力します。開いた共有の `Roms/nes/` に `Sample.nes` をコピーします。

転送が終わったら本体で **START → UI Settings → Refresh TOP** を実行します。SFTPでセーブを回収する場合は、リモート側のパス欄に[バックアップ対象のフォルダ](storage.ja.md#セーブとバックアップ)の絶対パスを入力してください。

## USBでRetroArchのセーブをPCにコピーする

PCにAndroid SDK Platform-Toolsの `adb` を用意し、本体でADBを有効にします。PCで新しいバックアップ用フォルダを開き、そこで次のコマンドを実行します。最初の行で接続したRG DSが `device` と表示されることを確認してから、残りの2行を実行します。

```sh
adb devices
adb pull /storage/plumos-rgds/frontend/saves ./saves
adb pull /storage/plumos-rgds/frontend/states ./states
```
