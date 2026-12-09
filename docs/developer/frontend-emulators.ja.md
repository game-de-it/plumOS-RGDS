# FEとエミュレーターの変更

[English](frontend-emulators.md) · [ガイド目次](README.ja.md)

- [ランタイムの組み立て](../../scripts/pack-emulator-runtime.sh)でカタログとランチャーを収録します。プロファイルと実行ファイルを対応させます。[Nintendo DSの設定](../../scripts/nds/install-launchers.py) · [Saturn・Atariの既定](../../scripts/apply-core-defaults.py)
- FEから起動し、入力、RGメニュー、SELECT＋START、FE復帰、ALSAの音声を確認します。二画面では上下の物理LCD、タッチ、コントロールパネルの重ね表示も確認します。
- [Nintendo 3DSのランチャー](../../scripts/3ds/)でPocket Nativeのtitle.soとAzaharへのフォールバックを確認します。Saturnの[Pirryパッチ](../../scripts/saturn/)ではデータトラックとCD音声を併用するタイトルを試験します。
