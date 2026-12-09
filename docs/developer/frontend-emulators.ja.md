# FEとエミュレーターの変更

[English](frontend-emulators.md) · [ガイド目次](README.ja.md)

- [ランタイムの組み立て](../../scripts/pack-emulator-runtime.sh)でカタログとランチャーを収録します。プロファイルと実行ファイルを対応させます。[Nintendo DSの設定](../../scripts/nds/install-launchers.py) · [Saturn・Atariの既定](../../scripts/apply-core-defaults.py)
- FEから起動し、入力、RGメニュー、SELECT＋START、FE復帰、ALSAの音声を確認します。二画面では上下の物理LCD、タッチ、コントロールパネルの重ね表示も確認します。
- [Nintendo 3DSのランチャー](../../scripts/3ds/)でPocket Nativeのtitle.soとAzaharへのフォールバックを確認します。Saturnの[Pirryパッチ](../../scripts/saturn/)ではデータトラックとCD音声を併用するタイトルを試験します。

### MAME 2010

[取得スクリプト](../../scripts/fetch-mame2010.sh)は検証したLibretro BuildbotのAArch64バイナリをSHA-256で照合します。バイナリ内のソース版は `9c8fd09` です。[組み込み処理](../../scripts/install-mame2010.py)はコア、コア情報、ライセンス文、専用ROMフォルダの項目を収録します。再配布時は非商用ライセンスに従い、ライセンス文と対応ソースを配布物に含めます。[コアのソースとライセンス](https://github.com/libretro/mame2010-libretro/tree/9c8fd0918d20fabcd0d9697a3b7adc92a46b1628)
