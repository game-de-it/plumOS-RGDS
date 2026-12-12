# RG DS用SDイメージのビルド

[English](build.md) · [ガイド目次](README.ja.md)

## ビルド方法を選ぶ

リポジトリのルートで実行します。例の `/path/to/…` は手元のファイルやフォルダの絶対パスに置き換えます。DockerでLinux/ARM64コンテナを実行できる環境を用意します。

- **フルビルド**では、Anbernic公式のRG DS用Linuxイメージ（`rgds_sdcard_20261009.img.gz`）と、以下の成果物があるplumOS-RK3566の作業ツリーを使います。Gitから取得したソースだけでは `output/` の成果物は揃いません。
- **配布候補の再作成**では、検証済みのplumOS-RGDSの生IMG（seed）からSystemを取り出し、指定したランタイムと組み合わせます。公式IMGはブート資材の入力として別に必要です。

## フルビルドの主な入力

[ビルドスクリプト](../../scripts/build-image.sh)が参照する、plumOS-RK3566のルートからの相対パスです。

- `output/v0.2.2-release-work/plumOS-RK3566-v0.2.2.img`
- `output/rgb30-v022/pinned-frontend-final/source/src/frontend/`
- `output/rgb30-v022/pinned-frontend-final/source/src/services/`
- `output/splash-handoff/assets/boot-splash.xrgb`
- `output/rg-arc-runtime/bubble/output/build/picoarch-bubble/plumOS-V90S/build/picoarch-v90s/`
- `output/rg-arc-runtime/bubble/output/build/retroarch-bubble-v1.22.2/config.mk`
- `prototype/boot-system/power.c`

フルビルドはRK3566側のレシピでPPSSPP 2.0をビルドします。既存の検証済みビルドを使う場合は、生成された `runtime/` を `PLUMOS_PPSSPP20_BUILD` に指定します。

## ビルド

```bash
bash scripts/build-image.sh /path/to/plumOS-RK3566 /path/to/official-rgds.img.gz
```

## 配布候補の再作成

既存のRG DS用seed IMGと検証済みランタイムから配布候補を組む場合は、`VERSION` に配布IMGのSystemバージョンを設定して次を実行します。生のIMG、圧縮版、SHA-256一覧は既定で `output/` に生成されます。以前の成果物を保管する場合は、`RGDS_RELEASE_OUTPUT` で別の出力先を指定できます。

第1引数は展開済みのplumOS-RGDSの `.img`、第2引数はFEとエミュレーターを収録した `plumOS-RGDS-runtime.squashfs`（`RUNTIME_ABI` が `rgds-plumos-v1`）、第3引数は公式の `.img.gz` です。同じ版の成果物が残っていると停止するため、出力先には空のディレクトリを使います。以下の `docker build` はビルド用イメージがない場合に実行します。

```bash
docker build --platform linux/arm64 -t plumos-rgds-builder:bookworm - < scripts/Dockerfile
export RGDS_RELEASE_OUTPUT="$PWD/output/candidate"
bash scripts/build-release-image.sh /path/to/rgds-seed.img \
  /path/to/plumOS-RGDS-runtime.squashfs /path/to/official-rgds.img.gz
```

配布IMGを組む際にも、参照FEのソースからゲーム起動処理をビルドします。plumOS-RK3566を別の場所に置いている場合は、`PLUMOS_REFERENCE_FRONTEND_SOURCE` に固定済みFEソースの `src/frontend` を指定します。

## 成果物の照合

`scripts/pack-image.sh` が作る `.img.sha256` は生IMGと圧縮版の両方を含む開発用の一覧です。v0.1.0では出力先で次を実行し、2件とも `OK` を確認します。最後のコマンドで配布用に圧縮版だけの照合ファイルを作ります。

```bash
cd "${RGDS_RELEASE_OUTPUT:-$PWD/output}"
shasum -a 256 -c plumOS-RGDS-v0.1.0.img.sha256
grep '  plumOS-RGDS-v0\.1\.0\.img\.gz$' plumOS-RGDS-v0.1.0.img.sha256 > plumOS-RGDS-v0.1.0.img.gz.sha256
```

リポジトリのルートに戻り、[実機検証](validation.ja.md)と[初回リリースの配布物確認](release.ja.md)を行います。
