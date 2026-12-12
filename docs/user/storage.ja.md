# ゲームとセーブ

[English](storage.md) · [ガイド目次](README.ja.md)

## ゲームを1本追加する

1. [初回起動](install.ja.md)を終えたカードをPCで開きます。以下の `PLUMOS/` はボリューム名です。中にもう一つ `PLUMOS` フォルダを作る必要はありません。SFTPでは `/storage/user/` が同じ場所です。
2. [対応システム](supported-systems.ja.md)でゲーム機の行を探し、ROMフォルダと拡張子を確認します。例として、NESのゲーム `Sample.nes` を `PLUMOS/Roms/nes/Sample.nes` にコピーします。`Sample` は例なので、実際のROM名を使ってください。
3. [BIOSが必要な場合](bios.ja.md)は、使用するコアに合ったBIOSもコピーします。カードを安全に取り外し、電源を切ったRG DSに挿して起動します。
4. FEのトップ画面で **NES → Sample** と選び、**A** で起動します。転送後に一覧が変わらない場合は **START → UI Settings → Refresh TOP** を実行します。

## ゲームとBIOS

| `PLUMOS` ボリューム内の場所 | 内容 |
| --- | --- |
| `Roms/<機種>/` | 自分で吸い出したゲーム。初回起動で作られる `nes`、`nds`、`3ds`、`saturn` などのフォルダを使います。CDのトラック構成は下の例を参照してください。 |
| `BIOS/` | エミュレーターが必要とするBIOS。ファイル名はコアごとに異なります。 |
| `Images/` | FEで表示する画像。 |
| `Saves/pocket-native/` | Pocket Nativeのゲーム内セーブと生成済みキャッシュ。 |

### CDゲームと複数枚組の例

- Saturnで `Game.cue` の中に `FILE "Track 01.bin" BINARY` と書かれていれば、`Game.cue` と `Track 01.bin` の両方を `PLUMOS/Roms/saturn/` にコピーします。ほかの `FILE` 行にある音声トラックもすべてコピーし、FEでは `Game.cue` を選びます。
- PlayStationの2枚組なら、`PLUMOS/Roms/psx/` に `Disc 1.chd`、`Disc 2.chd`、`Game.m3u` を置きます。`Game.m3u` は次の2行を保存したプレーンテキストです。実際のディスク名に合わせ、FEでは `Game.m3u` を選びます。

```text
Disc 1.chd
Disc 2.chd
```

## ライブラリと画像

Wi-Fi接続時は **START → Apps → Scraping** で画像を取得できます。手動で追加する場合は、ROMの拡張子を `.png` に替えた名前で画像を保存します。`Roms/` 以下と同じフォルダ構成を `Images/` 以下に作ります。

| ROM | 対応するジャケット画像 |
| --- | --- |
| `PLUMOS/Roms/nes/Sample.nes` | `PLUMOS/Images/nes/Sample.png` |

画像を追加したら **START → UI Settings → Refresh TOP** を実行し、ゲーム一覧で **X** を押してギャラリーを確認します。

## セーブとバックアップ

ゲーム内でセーブしてエミュレーターを終了してから、保存データをコピーします。エミュレーターの途中経過を記録する「ステート」は、作成時と同じコア・バージョンで読み込んでください。

**PCで見える `PLUMOS` だけをコピーすると、一部のセーブが抜けます。** 全体を保管するには、電源を切り、カード全体をディスクイメージとしてバックアップします。個別に保存する場合は[SFTPまたはADB](network.ja.md)を使います。

以下の「FEの」は本体の `/storage/plumos-rgds/frontend/` を起点にします。たとえばRetroArchは `/storage/plumos-rgds/frontend/saves/`（ゲーム内セーブ）と `/storage/plumos-rgds/frontend/states/`（ステート）の両方をPCにコピーします。

| エミュレーター | 保存先 |
| --- | --- |
| RetroArch | FEの `saves/` と `states/` |
| PicoArch | FEの `saves/<システムID>/` と `state/picoarch/` |
| DraStic 64 | FEの `saves/drastic64/` と `states/drastic64/` |
| DSperate・DSperate-MaliSX2 | FEの `saves/dsperate/` と `states/dsperate/` |
| ARMSX2 | FEの `state/standalone/armsx2/ARMSX2/memcards/` と `state/standalone/armsx2/ARMSX2/sstates/` |
| Pocket Native | `PLUMOS/Saves/pocket-native/<タイトルID>/user/` |
| Azahar単体版 | ゲーム内データはFEの `saves/azahar-standalone/`、ステートは `PLUMOS/Saves/azahar-standalone/states/` |

### Saturn

YabaSanshiro-PirryはFEの `config/standalone/yabasanshiro-pirry/home/.yabasanshiro/` を使います。Pirryは初回に `backup.bin` がない場合、通常版YabaSanshiroのバックアップがあれば自動でコピーします。`backup.bin` と必要な `.yss` を保管し、ステート復元時にはFEで作成時と同じエミュレーターを選びます。

### PPSSPP

PSPのゲームは、既定で2.0のMaliSX2で起動します。ゲーム一覧の `SELECT → CORES` で版と描画方式を選べます。Appsでは2.0と1.20.4を別々に起動できます。以下はFEのディレクトリを基準とした保存先です。

| データ | 保存先 |
| --- | --- |
| ゲーム内セーブ（両版共通） | `config/standalone/ppsspp/ppsspp/PSP/SAVEDATA/` |
| 2.0のステートと設定 | `state/standalone/ppsspp-2.0/config/ppsspp/PSP/` の `PPSSPP_STATE/` と `SYSTEM/` |
| 1.20.4のステートと設定 | `config/standalone/ppsspp/ppsspp/PSP/` の `PPSSPP_STATE/` と `SYSTEM/` |

通常のランタイム更新では、1.20.4のステートを2.0用のフォルダへ自動コピーしません。以前のステートから確実に再開したい場合は、ゲーム一覧の **SELECT → CORES** で **PPSSPP 1.20.4** の起動経路を選びます。ゲーム内の通常セーブは、どちらの版からも読み込めます。

[SFTP・ADBの使い方](network.ja.md)
