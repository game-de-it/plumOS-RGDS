# RGDS Azahar SAのステート保存と30 FPS表示

## ステート保存・ロード

`SA: AZAHAR` のプレイ中にRGを押し、`Save state (slot 1)` または `Load state (slot 1)` を選ぶ。スロット1はタイトルごとに保存される。保存ファイルは書き込みを完了した一時ファイルと入れ替える。

日本版『ゼルダの伝説 神々のトライフォース2』で、ファイル選択カーソルを保存してからAzaharを終了した。起動後にスロット1を読み込むと、タイトル画面から保存したカーソル位置に戻った。さらにスロット1を上書きして移動後の位置を復元し、空スロットのロードはプレイを続けられることも確認した。試験は通常のゲーム内セーブと分離した一時領域で行った。 RGメニュー[^1] · 起動し直した後の検証ログ[^2] · 空スロットの検証[^3]

## 30 FPSモードとFPS表示

RGメニューの `30 FPS: Off` をAで `On` に切り替え、ゲームへ戻る。上下の物理LCDの更新は60 Hzの2回に1回に合わせる。ゲーム時間、入力、音声と3DS側のGPU命令は通常の処理を続ける。描画負荷が高いときの実際のエミュレーション速度は画面上のパーセンテージで確認できる。30 FPSモードの初期状態はオフ。

ゼルダのファイル選択画面で各12秒のDRMフリップ完了を測定した。30 FPSモード中のALSA状態は48サンプルすべて `RUNNING`。同モード中の別の約1秒のHUDサンプルではゲーム側が46.0 FPS、エミュレーション速度が77%だった。

| 表示モード | 上LCD FPS | 下LCD FPS | 上LCDの最長表示間隔 | 下LCDの最長表示間隔 |
|---|---:|---:|---:|---:|
| 通常表示 | 42.207 | 42.204 | 66.63 ms | 83.26 ms |
| 30 FPSモード | 30.022 | 30.027 | 33.38 ms | 33.35 ms |
| 通常表示へ復帰 | 37.998 | 37.973 | 49.99 ms | 66.61 ms |

FPS表示は起動時から有効。上画面左上の `LCD` は物理上LCDの更新頻度、`FPS` はゲームのフレーム送信頻度、`%` はエミュレーション速度を示す。RGメニューの `Toggle FPS display` またはL3＋R3で表示を切り替えられる。 30 FPS時の上LCD[^4] · HUDの確認ログ[^5] · DRM計測[^6] · 通常表示時の計測[^7]

## 更新後とSD上のROM

署名付きtest29をUSB ADBで適用した。再起動後、Azahar、起動スクリプト、RGメニュー、二画面用KMSライブラリのSHA-256を比較した。SD上のROMは全1,740件のパスが一致し、3DSの3本のSHA-256も一致した。 更新ログ[^8]

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: RGメニュー（`output/rgds-3ds-controls/hud-menu-frame-upper.png`）
[^2]: 起動し直した後の検証ログ（`output/rgds-3ds-controls/candidate.log`）
[^3]: 空スロットの検証（`output/rgds-3ds-controls/cadence-pilot.log`）
[^4]: 30 FPS時の上LCD（`output/rgds-3ds-controls/lcd-hud-30-frame-upper-panel.png`）
[^5]: HUDの確認ログ（`output/rgds-3ds-controls/verify-lcd.log`）
[^6]: DRM計測（`output/rgds-3ds-controls/half-rate.json`）
[^7]: 通常表示時の計測（`output/rgds-3ds-controls/full-rate-before.json`）
[^8]: 更新ログ（`output/rgds-3ds-controls/deploy.log`）
