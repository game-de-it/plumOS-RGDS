# RGDS Azahar SAの3D描画ボトルネック調査

plumOS-RGDS 0.1.0-test16の実機上で、MaliSX2を使うAzahar SAの計測ビルドを一時起動した。日本版『ゼルダの伝説 神々のトライフォース2』のリンクの寝室で、グリの最初のセリフを表示したまま各条件を14秒ずつ測定した。起動直後のデモや場面遷移を含む区間は比較から外した。 通常時の上LCD[^1] · 通常時の下LCD[^2]

## 合成、3D描画、LCD出力

| 測定条件 | 上LCD / 下LCDのFPS | ゲスト側VBlank/s | GPU稼働率の中央値 |
|---|---:|---:|---:|
| 通常の400×480合成 | 33.35 / 33.36 | 33.0 | 99% |
| 200×240合成 | 35.78 / 35.75 | 36.0 | 100% |
| 100×120合成 | 36.10 / 36.06 | 36.0 | 100% |
| ゲームの3D描画範囲を縦横1/4に制限 | 59.97 / 60.05 | 60.0 | 49% |
| LCDへのフレーム更新を一時停止 | — | 36.8 | 100% |

合成の縮小ではゲームの3D描画を標準の1倍で続けた。縮小した合成フレームは最近傍で拡大し、通常と同じKMSの上下LCD領域に出した。100×120では合成解像度の画素数が通常の1/16になっている。 200×240の計測[^3] · 100×120の計測[^4] · 100×120の上LCD[^5]

3D描画範囲の試験は、Vulkanのシザーで各描画の対象面積を最大およそ1/16に制限した。頂点、描画コマンド、描画先のサイズ、400×480合成、上下LCD出力は通常の経路を通った。60 fpsは、画面の一部を欠いた状態での診断値である。 制限時の計測[^6] · 制限時の上LCD[^7]

LCD更新停止の試験は、Azaharの画面準備・合成・コピー・KMSへの更新を省き、ゲームのVulkan描画コマンドをゲストのVBlankごとに送った。この区間の36.8はエミュレーター内部の進行速度で、物理LCDへの新規フリップはゼロだった。GPU稼働率は100%で、表示と同期を省いても内部の進行は約37 fpsにとどまった。 表示停止時の計測[^8]

## クロックを一つずつ下げた結果

| 条件 | 上LCDのFPS | GPU稼働率の中央値 |
|---|---:|---:|
| CPU 1.992 GHz、GPU 800 MHz、DMC 920 MHz | 33.35 | 99% |
| GPU 600 MHz | 29.23 | 99% |
| GPU 400 MHz | 17.53 | 99% |
| CPU 1.416 GHz | 33.24 | 99% |
| メモリコントローラー 528 MHz | 32.81 | 99% |

FPSは2つのDRM CRTCで観測したフリップ完了数から算出した。CPUとDMCを下げた時の変化は約0.1～0.5 fpsで、GPUを下げた時の変化は約4.1～15.8 fpsだった。通常時にメインスレッドがCPUで実行されていた時間は計測区間の53.4%だった。この場面ではMaliSX2で処理するゲーム側のピクセル描画が主なボトルネックと判断した。シザーはフラグメント処理、深度・ブレンド、レンダーターゲットへの書き込みをまとめて減らすため、今回の測定からはその内訳までは特定できない。 通常時[^9] · GPU 600 MHz[^10] · GPU 400 MHz[^11] · CPU 1.416 GHz[^12] · DMC 528 MHz[^13]

計測用のビルドとセーブは実機の `/run` に置いた。試験後に通常のFEへ復帰し、CPU、GPU、DMCのクロック範囲とガバナーがすべて試験前と一致することを確認した。test16が起動し、SD上のROMは1,667本、3DSの3本のSHA-256は以前の記録と一致した。 ROMの確認[^14] · クロックの復元[^15] · [元のSA実機検証](../../docs/validation/2026-12-04-rgds-azahar-standalone.md)

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: 通常時の上LCD（`output/rgds-3ds-bottleneck/bedroom-standard-return-before-upper-panel.png`）
[^2]: 通常時の下LCD（`output/rgds-3ds-bottleneck/bedroom-standard-return-before-lower-panel.png`）
[^3]: 200×240の計測（`output/rgds-3ds-bottleneck/bedroom-output-half.json`）
[^4]: 100×120の計測（`output/rgds-3ds-bottleneck/bedroom-output-quarter.json`）
[^5]: 100×120の上LCD（`output/rgds-3ds-bottleneck/bedroom-output-quarter-before-upper-panel.png`）
[^6]: 制限時の計測（`output/rgds-3ds-bottleneck/bedroom-clip-sixteenth.json`）
[^7]: 制限時の上LCD（`output/rgds-3ds-bottleneck/bedroom-clip-sixteenth-before-upper-panel.png`）
[^8]: 表示停止時の計測（`output/rgds-3ds-bottleneck/bedroom-no-present.json`）
[^9]: 通常時（`output/rgds-3ds-bottleneck/bedroom-standard-return.json`）
[^10]: GPU 600 MHz（`output/rgds-3ds-bottleneck/bedroom-gpu-600.json`）
[^11]: GPU 400 MHz（`output/rgds-3ds-bottleneck/bedroom-gpu-400.json`）
[^12]: CPU 1.416 GHz（`output/rgds-3ds-bottleneck/bedroom-cpu-1416.json`）
[^13]: DMC 528 MHz（`output/rgds-3ds-bottleneck/bedroom-dmc-528.json`）
[^14]: ROMの確認（`output/rgds-3ds-bottleneck/test16-preservation.log`）
[^15]: クロックの復元（`output/rgds-3ds-bottleneck/clock-restoration.txt`）
