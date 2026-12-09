# システム構成

[English](architecture.md) · [ガイド目次](README.ja.md)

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

カーネルがp3をマウントし、制御をplumOSのinitへ渡します。起動時はp4の検証済みランタイムか、p3の出荷時ランタイムを使用します。[ストレージと更新](storage-and-updates.ja.md)
