# リリース検証

[English](release.md) · [ガイド目次](README.ja.md)

## 実機で確認する項目

配布候補の実ファイルを使って[実機検証](validation.ja.md)を行います。

## 配布するファイル

v0.1.0の初回リリースに添付するファイルは `plumOS-RGDS-v0.1.0.img.gz` と、その圧縮ファイルを照合する `plumOS-RGDS-v0.1.0.img.gz.sha256` の2点です。初回リリースのIMGを作り直す場合も、この2点を用意します。生のIMGと過去に作成した署名付き更新試験パッケージは、ローカルの検証用成果物として保管します。アップロード前に添付するファイル名とSHA-256を照合します。

公開用ランタイムのSquashFSを作る前に、一時ディレクトリへ展開したランタイムに[公開用の整理スクリプト](../../scripts/clean-release-runtime.sh)を実行します。Pocket Nativeのタイトル別試験プロファイルと、試験ROMから記録したAzaharのAArch64キャッシュを含むプロファイルを、ROM照合情報とともに削除します。NESの検証用ROMはビルドホストで生成し、配布IMGの初回セットアップでは空のROMフォルダを作成します。

## 後日ランタイム更新を配布する場合

更新マニフェストは `<SHA-256> rgds-plumos-v1` の1行です。Ed25519で署名し、配布IMGに収録する公開鍵で検証します。[利用者向けガイド](../user/updates.ja.md)のファイル名を使い、3ファイルを `Updates/` に収録します。更新の対象はSquashFSのランタイムです。カーネル、ブート、Systemを変更するときは新しいIMGを用意します。

## 配布前の共通チェック

plumOS-RK3566と共通のFE入力・操作ログ、Mr.Boomの起動診断、PPSSPPのデバッガー素材は収録します。公開用の整理スクリプトは、Pocket Native、Azahar、RetroArchにRG DS専用の計測・入力トレースが残っていないことを検査します。古いランタイムを元にIMGを作り直す場合は、ARM64版のRetroArch 4種（`retroarch`、`retroarch-rgds`、`retroarch-vulkan`、`retroarch-vulkan-3ds`）と `azahar-rgds`、`pocket-native` を置いたディレクトリを、[IMG作成スクリプト](../../scripts/build-release-image.sh)の第4引数に渡します。

公開前に、IMGの中身と公開するすべてのGit履歴を確認します。ローカルのビルド出力、秘密鍵、手元のROM・BIOS・セーブは公開物から外します。第三者由来ファイルは実際の収録物を基準に出所と再配布条件を確認します。[ARMSX2のパッチ集の出所と再配布条件](../plumos-rgds-design.md#playstation-2のゲームパッチ)
