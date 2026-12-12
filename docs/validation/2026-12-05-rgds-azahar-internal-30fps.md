# RGDSのAzahar SAで内部GPU描画を30 FPSに間引く

## FEからの操作

Nintendo 3DSで `SA: AZAHAR` を起動する。RGメニューで `Game 30 FPS: Off` をAで `On` に切り替え、Bでゲームに戻る。初期値は `Off`。左上HUDは、`LCD` が上側の物理LCDの更新頻度、`DRAW` が間引き中に描画したゲームフレームの頻度、`%` がゲーム時間と実時間の比率を示す。描画を間引いていないときは `DRAW` の位置に `FPS`（ゲームのフレーム送信頻度）が出る。

## 同じゼルダの森の場面でのUSB ADB実測

ユーザーが保存した『ゼルダの伝説 神々のトライフォース2』のスロット1を一時領域に複製し、MaliSX2 Vulkan、内部解像度1倍、上下の物理LCDを使って比較した。LCDはDRMフリップ完了を各12秒間、GPU負荷は同区間に記録した。PICAの描画呼び出し回数は同方式の計測ビルドで、ゲスト時間1秒あたりを数えた。通常の計測[^1] · 内部30 FPSの計測[^2] · PICAの計測[^3]

| モード | 上LCD FPS | 下LCD FPS | 最長フリップ間隔 (ms) | ゲーム速度 | GPU負荷 | PICAの描画呼び出し / ゲスト秒 |
|---|---:|---:|---:|---:|---:|---:|
| 通常 | 36.328 | 36.249 | 49.98 | 62% | 99% | 6,355.5 |
| 内部30 FPS | 30.022 | 30.027 | 33.35 | 100% | 85% | 3,170.5 |

内部30 FPSではALSAが全48サンプルで `RUNNING`。音声バッファが前のサンプルで埋め合わせた回数は、収集した393,216フレーム中0だった。上下それぞれの物理LCDで描画を取得し、移動入力でリンクとカメラが動くことを確認した。上LCDとHUD[^4] · 下LCD[^5] · 音声計測[^6]

## 描画を省く箇所

PDC0/PDC1の通知、ゲーム進行、入力、音声、GPUレジスタ更新と転送は通常の周期で処理する。元のゲームが毎仮想VBlankに近い頻度で描画する場合に、交互の仮想VBlank区間でPICAの通常の描画を省く。両LCDは最後に描画したフレームを保持する。ゲームが元からおよそ30 FPSで描画する場合は、その描画周期を使う。効果と描画の互換性はタイトルに依存する。[AzaharのGPU実装](https://github.com/azahar-emu/azahar/blob/b354888d38e94d3d0df487ffa8be5759b1741ff4/src/video_core/gpu.cpp)

比較した別の方式では仮想VBlank通知そのものを半減した。ゲーム速度表示が100%に戻っても同じゲスト時間のスティック入力で画面内の移動量が約半分になったため、描画だけを省く方式を採用した。VBlank間引きの比較[^7]

## ステートとSDカード

内部30 FPS有効中に一時領域のスロット1へ保存し、そのスロットをロードした。ユーザーのスロット1は試験前と署名付きtest30適用後にSHA-256が一致した。SD上の元のROM 1,740件が残り、3DSの3本のSHA-256が一致した。実機動作ログ[^8] · 適用ログ[^9]

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: 通常の計測（`output/rgds-3ds-internal30/final/standard.json`）
[^2]: 内部30 FPSの計測（`output/rgds-3ds-internal30/final/internal-30.json`）
[^3]: PICAの計測（`output/rgds-3ds-internal30/raster/verify.log`）
[^4]: 上LCDとHUD（`output/rgds-3ds-internal30/final/internal-30-forest-frame-upper-panel.png`）
[^5]: 下LCD（`output/rgds-3ds-internal30/final/internal-30-forest-frame-lower-panel.png`）
[^6]: 音声計測（`output/rgds-3ds-internal30/final/internal-30-audio.json`）
[^7]: VBlank間引きの比較（`output/rgds-3ds-internal30/release/movement.json`）
[^8]: 実機動作ログ（`output/rgds-3ds-internal30/final/verify.log`）
[^9]: 適用ログ（`output/rgds-3ds-internal30/final/deploy.log`）
