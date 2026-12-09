# 実機検証

[English](validation.md) · [ガイド目次](README.ja.md)

シリーズ共通機能の変更では、RK3566の配布版に入っているFEの項目、既定値、操作、認証、保存先を照合します。RG DSの機器構成や依頼済みの機能に由来する差分と、実機で検証した範囲を記録します。[RG DSとRK3566の照合記録](../validation/2026-12-09-rgds-series-parity.md)

配布するIMGと、署名付き更新ZIPを展開した `Updates` フォルダを指定します。検証スクリプトはIMGの複製で初回セットアップ、署名付きランタイムの適用、不正な更新の拒否、旧版からの復旧を試験します。

```bash
bash scripts/verify-image.sh /path/to/plumOS-RGDS-v0.1.0.img \
  /path/to/Updates
```

同じIMGを予備SDに書き込み、RG DSで起動、初回セットアップ、FE、USB ADBを確認します。同じ署名付き更新を **System Update** から適用し、自動再起動、ランタイムの版とハッシュ、旧ランタイムの退避、ROM・セーブの保持を確認します。ランチャーや描画・音声の変更は、対象タイトルで操作、メニュー、二画面、音声、FE復帰を確認します。[実機検証記録](../boot-test.ja.md)

再梱包前のv0.1.0候補と署名付きv0.1.1試験版で実機更新を確認しました。再梱包後のIMGと試験パッケージはIMG複製で検証しました。[起動・更新記録](../boot-test.ja.md) · [エミュレーター検証](../validation/)
