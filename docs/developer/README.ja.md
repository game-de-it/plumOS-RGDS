# plumOS-RGDS 開発者向けガイド

[English](README.md) · [プロジェクトトップ](../../README.ja.md) · [利用者向けガイド](../user/README.ja.md)

## システム構成

起動にはAnbernic RG DSのSDローダー、U-Boot、カーネル、デバイスツリーを使います。カーネルがplumOSのSystemをマウントし、plumOSの `/sbin/init` がPID 1を担当します。FEとエミュレーターは読み取り専用のSquashFSをマウントして実行します。利用者領域は初回起動時に同じSDカード上に作成します。

| パーティション | 用途 |
| --- | --- |
| p1 `uboot`、p2 `boot` | 起動用のFIT。IMG生成時にブート資材を照合し、下画面用の起動ロゴを黒にします。 |
| p3 `rootfs` | 読み取り専用のext4 System。init、サービス、出荷時ランタイムを格納します。 |
| p4 `storage` | 設定、書き込みが必要なデータ、適用済みランタイム用の4 GiBのext4。 |
| p5 `PLUMOS` | 初回起動で作られるFAT32の利用者領域。ROM、BIOS、画像、更新ファイルを置きます。 |

- [Systemと初回セットアップ](../../rootfs/usr/lib/plumos-rgds/)
- [FEの実装](../../scripts/menu/) · [Nintendo DS](../../scripts/nds/) · [Nintendo 3DS](../../scripts/3ds/)
- [詳細設計と資材の出所](../plumos-rgds-design.md)

## ビルド

Linux/ARM64コンテナを実行できるDocker環境を使います。フルビルドには公式RG DS Linux IMGと、必要な成果物を用意したplumOS-RK3566の作業ツリーが必要です。参考IMG、FEソース、起動画面素材、PicoArch、RetroArchの参照先は[ビルドスクリプト](../../scripts/build-image.sh)で確認できます。これらは参照先に事前配置します。

```bash
bash scripts/build-image.sh /path/to/plumOS-RK3566 /path/to/official-rgds.img.gz
```

既存のRG DS用seed IMGと検証済みランタイムから配布候補を組む場合は、`VERSION` に配布IMGのSystemバージョンを設定して次を実行します。生のIMG、圧縮版、SHA-256一覧は既定で `output/` に生成されます。以前の成果物を保管する場合は、`RGDS_RELEASE_OUTPUT` で別の出力先を指定できます。

```bash
bash scripts/build-release-image.sh /path/to/rgds-seed.img \
  /path/to/plumOS-RGDS-runtime.squashfs /path/to/official-rgds.img.gz
```

## ホストと実機の検証

配布するIMGと、署名付き更新ZIPを展開した `Updates` フォルダを指定します。検証スクリプトはIMGの複製で初回セットアップ、署名付きランタイムの適用、不正な更新の拒否、旧版からの復旧を試験します。

```bash
bash scripts/verify-image.sh /path/to/plumOS-RGDS-v0.1.0.img \
  /path/to/Updates
```

同じIMGを予備SDに書き込み、RG DSで起動、初回セットアップ、FE、USB ADBを確認します。同じ署名付き更新を **System Update** から適用し、自動再起動、ランタイムの版とハッシュ、旧ランタイムの退避、ROM・セーブの保持を確認します。ランチャーや描画・音声の変更は、対象タイトルで操作、メニュー、二画面、音声、FE復帰を確認します。[実機検証記録](../boot-test.ja.md)

## リリース手順

v0.1.0の初回リリースには、SD IMG、gzip圧縮版、SHA-256一覧の3点を含めます。更新試験で使用した署名付きパッケージは、別の検証用ディレクトリに保管します。アップロード前に、配布用ディレクトリの中身をこの3点と照合します。

公開用ランタイムのSquashFSを作る前に、一時ディレクトリへ展開したランタイムに[公開用の整理スクリプト](../../scripts/clean-release-runtime.sh)を実行します。Pocket Nativeのタイトル別試験プロファイルとROM照合表を削除します。更新マニフェストは `<SHA-256> rgds-plumos-v1` の1行です。Ed25519で署名し、配布IMGに収録する公開鍵で検証します。[利用者向けガイド](../user/README.ja.md#アップデート)のファイル名を使い、3ファイルを `Updates/` に収録します。更新の対象はSquashFSのランタイムです。カーネル、ブート、Systemを変更するときは新しいIMGを用意します。

公開前に、IMGの中身と公開するすべてのGit履歴を確認します。ローカルのビルド出力、秘密鍵、手元のROM・BIOS・セーブは公開物から外します。第三者由来ファイルは実際の収録物を基準に出所と再配布条件を確認します。[ARMSX2のパッチ集の出所と再配布条件](../plumos-rgds-design.md#playstation-2のゲームパッチ)
