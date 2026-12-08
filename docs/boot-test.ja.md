# plumOS-RGDS 実機起動試験

対象はRG DSのmicroSDスロット1基です。参照のRG ARC（IP末尾151）では、BusyBox上のplumOS initがPID 1、ルートが読み取り専用、`/storage` がext4、`/storage/user` がFAT32で、フロントエンドの初回描画完了を記録していました。RGDSもこの状態を試験の基準にします。

## 初回起動

1. 同梱のチェックサムと照合し、`plumOS-RGDS-v0.1.0-test4.img` を予備のmicroSDに書き込みます。圧縮イメージを受け付ける書き込みツールでは `.img.gz` も使えます。
2. RG DSに挿入して電源を入れます。初回はPLUMOS領域の作成後にフロントエンドが表示されます。
3. `NES → plumOS RGDS Test` を開きます。画面は緑で、Aを押している間は青と短いトーンが出ます。RetroArchはSELECTを押しながらSTARTを押すと終了します。PicoArchは本体のMenuボタンでメニューを開き、終了項目からFEへ戻ります。
4. FEのSTARTメニューから電源を切り、カードをPCに挿します。FAT32の `PLUMOS` に `Roms/`、`BIOS/`、`Images/` があることを確認します。同じカードで再起動し、作成済みの領域と設定が使われることを確認します。

## 起動状況の確認

`PLUMOS/Logs/plumOS-RGDS-boot.log` に初回セットアップとFEの起動ログが出ます。ログが作られる前の段階で止まった場合は、本体で最後に見えたロゴや画面と、USB ADBの接続可否を確認します。USBデータケーブルで接続し、最初に `adb devices -l` を実行します。状態が `device` なら、次のコマンドで起動の段階を確認できます。ADBサービスはFEより先に起動し、USB通信の切断やプロセスの終了を検知すると起動し直します。FEが起動した場合は `PLUMOS/Logs/plumOS-RGDS-adb.log` にその時点のADBログも保存されます。

```sh
adb shell 'tr "\000" " " </proc/1/cmdline; echo; cat /proc/cmdline'
adb shell 'findmnt -n /; findmnt -n /storage; findmnt -n /storage/user'
adb shell 'cat /tmp/plumos-fe-ready; tail -n 45 /storage/plumos-rgds/logs/frontend.log'
adb shell 'tail -n 45 /run/plumos-rgds/adb.log'
```

初回はplumOSのPID 1、PLUMOSの作成、USB ADB、FEからのゲーム起動と終了を確認します。PSPの既定はPPSSPP GLESで、コア選択からPPSSPP Vulkanも起動できます。Nintendo DSの既定はmelonDSです。DSの上画面を上LCD、タッチ画面を下LCDに表示します。下LCDのタッチとRetroArchメニューからの復帰も確認項目に含めます。

test7ではNintendo DSのゲームにカーソルを合わせてSELECTを押し、コア欄を左右に切り替えると `SA: DRASTIC64` または `SA: DSPERATE` を選べます。Bでゲーム一覧に戻り、Aで起動します。終了はSELECT＋STARTの同時押しです。DraStic 64ビット版では約0.5秒押し続けます。

test8では `SA: DSPERATE-MALISX2` を選ぶと、DSperateの3D描画をMaliSX2のVulkanで実行します。設定とセーブは `SA: DSPERATE` と共有します。

test40から、Nintendo 3DSの既定はPocket Nativeです。ゲームの入れ方、起動手順、操作は[Nintendo 3DSの遊び方](3ds-play.ja.md)を参照してください。

## ホストで確認した結果

- 公式ブート領域のハッシュ、seedの4パーティションのGPT、SystemとRuntimeのext4を確認しました。`test2` のSystemを読み取り専用でマウントし、PID 1、初回セットアップ、ADBなどが使う38コマンドの存在と、主要ツールの実行を確認しました。
- 8 GiBに拡張したSDイメージの複製で、p5の自動作成、FAT32への試験ROM配置、再マウント時のPARTUUIDと保存データの保持を確認しました。
- ARM64のSystem内でFEのテキスト表示、試験ROMの一覧への登録、QuickNES、FCEUmm、2048の各コアの120フレーム描画をヘッドレスで確認しました。実機のブート、DRM表示、操作、音声は本体で確認します。
- QEMUの仮想USBで実際の `test2` に同梱した `adbd` を起動し、`adb shell` でUID 0とSystemへの参照を確認しました。切断後はサービスが自動再起動し、新しいUSBトランスポートで `adb shell` が再び動きました。この試験はテスト用Linuxカーネルの `dummy_hcd` を使用しています。RG DSのUSB端子、OTGのロール切替、公式ブートチェーンからの起動は実機で確認します。 [Linux USB Gadgetの文書](https://docs.kernel.org/driver-api/usb/gadget.html)
