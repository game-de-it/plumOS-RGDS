# ゲームとセーブ

[English](storage.md) · [ガイド目次](README.ja.md)

## ゲームとBIOS

| `PLUMOS` ボリューム内の場所 | 内容 |
| --- | --- |
| `Roms/<機種>/` | 自分で吸い出したゲーム。初回起動で作られる `nes`、`nds`、`3ds`、`saturn` などのフォルダを使います。ディスクイメージと付随ファイルは同じフォルダに置きます。 |
| `BIOS/` | エミュレーターが必要とするBIOS。ファイル名はコアごとに異なります。 |
| `Images/` | FEで表示する画像。 |
| `Saves/pocket-native/` | Pocket Nativeのゲーム内セーブと生成済みキャッシュ。 |

`.cue` や `.m3u` が参照するトラックやディスクも同じ場所に置きます。[対応機種と拡張子](supported-systems.ja.md) · [BIOSのファイル名](bios.ja.md)

## ライブラリと画像

ファイル追加後は **START → UI Settings → Refresh TOP** で再読み込みします。Wi-Fi接続時は **START → Apps → Scraping** から画像を取得できます。画像名をゲームに対応させ、`Images/` 内の機種別フォルダに置きます。

## セーブとバックアップ

ゲームを終了してから保存データをコピーします。カード全体をバックアップするか、SFTPまたはADBで `/storage/plumos-rgds/frontend/` と `PLUMOS` の必要なファイルを回収します。コア変更前はゲーム内でセーブします。ステートはエミュレーターや版に依存します。

| エミュレーター | 保存先 |
| --- | --- |
| RetroArch | FEの `saves/` と `states/` |
| PicoArch | FEの `saves/<システムID>/` と `state/picoarch/` |
| DraStic 64 | FEの `saves/drastic64/` と `states/drastic64/` |
| DSperate・DSperate-MaliSX2 | FEの `saves/dsperate/` と `states/dsperate/` |
| ARMSX2 | FEの `state/standalone/armsx2/ARMSX2/memcards/` と `sstates/` |
| Pocket Native | `PLUMOS/Saves/pocket-native/<タイトルID>/user/` |
| Azahar単体版 | ゲーム内データはFEの `saves/azahar-standalone/`、ステートは `PLUMOS/Saves/azahar-standalone/states/` |

### Saturn

YabaSanshiro-PirryはFEの `config/standalone/yabasanshiro-pirry/home/.yabasanshiro/` を使います。Pirryに `backup.bin` がないときは、通常版YabaSanshiroからコピーします。`backup.bin` と必要な `.yss` を保管し、ステート復元時にはFEで作成時と同じエミュレーターを選びます。

### PPSSPP

PSPのゲームは、既定で2.0のMaliSX2で起動します。ゲーム一覧の `SELECT → CORES` で版と描画方式を選べます。Appsでは2.0と1.20.4を別々に起動できます。以下はFEのディレクトリを基準とした保存先です。

| データ | 保存先 |
| --- | --- |
| ゲーム内セーブ（両版共通） | `config/standalone/ppsspp/ppsspp/PSP/SAVEDATA/` |
| 2.0のステートと設定 | `state/standalone/ppsspp-2.0/config/ppsspp/PSP/` の `PPSSPP_STATE/` と `SYSTEM/` |
| 1.20.4のステートと設定 | `config/standalone/ppsspp/ppsspp/PSP/` の `PPSSPP_STATE/` と `SYSTEM/` |

通常のランタイム更新では、1.20.4のステートを2.0用のフォルダへ自動コピーしません。以前のステートから確実に再開したい場合は、ゲーム一覧の **SELECT → CORES** で **PPSSPP 1.20.4** の起動経路を選びます。ゲーム内の通常セーブは、どちらの版からも読み込めます。

[SFTP・ADBの使い方](network.ja.md)
