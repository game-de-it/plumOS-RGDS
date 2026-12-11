# RG DS用SDイメージのビルド

[English](build.md) · [ガイド目次](README.ja.md)

## 入力

Linux/ARM64コンテナを実行できるDocker環境を使います。フルビルドには公式RG DS Linux IMGと、必要な成果物を用意したplumOS-RK3566の作業ツリーが必要です。参考IMG、FEソース、起動画面素材、PicoArch、RetroArchの参照先は[ビルドスクリプト](../../scripts/build-image.sh)で確認できます。これらは参照先に事前配置します。

フルビルドはRK3566側のレシピでPPSSPP 2.0をビルドします。既存の検証済みビルドを使う場合は、生成された `runtime/` を `PLUMOS_PPSSPP20_BUILD` に指定します。

## ビルド

```bash
bash scripts/build-image.sh /path/to/plumOS-RK3566 /path/to/official-rgds.img.gz
```

既存のRG DS用seed IMGと検証済みランタイムから配布候補を組む場合は、`VERSION` に配布IMGのSystemバージョンを設定して次を実行します。生のIMG、圧縮版、SHA-256一覧は既定で `output/` に生成されます。以前の成果物を保管する場合は、`RGDS_RELEASE_OUTPUT` で別の出力先を指定できます。

```bash
bash scripts/build-release-image.sh /path/to/rgds-seed.img \
  /path/to/plumOS-RGDS-runtime.squashfs /path/to/official-rgds.img.gz
```

配布IMGを組む際にも、参照FEのソースからゲーム起動処理をビルドします。plumOS-RK3566を別の場所に置いている場合は、`PLUMOS_REFERENCE_FRONTEND_SOURCE` に固定済みFEソースの `src/frontend` を指定します。

## 照合とパッケージ化

生IMGと圧縮版をSHA-256一覧と照合し、[ホスト検証](validation.ja.md)を実行します。

## 検証済みSystemから試験IMGを作る

検証済みのRG DS seedと、候補ごとに分けた出力先をリリースビルダーに指定します。

## ランタイム更新パッケージ

署名と初回公開の配布物は[リリース検証](release.ja.md)を参照してください。
