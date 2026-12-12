# RGDS Azahar SAのプレイ中測定とFPS表示

## test27のプレイ中測定

ユーザーが日本版『ゼルダの伝説 神々のトライフォース2』をプレイしていたセッションで、ゲームを終了せず20秒間のDRMフリップ完了を計数した。入力とクロック設定は操作していない。

| 物理LCD | 表示FPS | フリップ回数 | 25 msを超えた表示間隔 |
|---|---:|---:|---:|
| 上 | 45.284 | 906 | 295 |
| 下 | 45.290 | 906 | 295 |

AzaharのメインスレッドはCPU 1コアの98.0%を使用した。GPU使用率の中央値は89%。CPUは1.992 GHz、GPUは800 MHz、DMCは920 MHzだった。この区間では表示間隔の約3分の1で1回分の垂直更新をまたいだ。 ADBで採取したトレース[^1] · 計測値[^2]

## test28のFPS表示

`SA: AZAHAR` でL3＋R3を同時に押すと、上の物理LCDの左上にゲームFPSとエミュレーション速度を表示する。もう一度押すと消える。初期状態はオフ。約1秒ごとに値を更新し、既存のVulkanカーソル描画を使って小さな領域に数字と文字を描く。表示のFPSはゲームによるGSPフレーム送信の頻度で、上の表の物理LCDフリップ頻度とは測定点が異なる。

同じNintendo 3DSのFE経路からゼルダを起動し、L3＋R3でのオン・オフ、上下の物理LCD表示、ALSA再生、SELECT＋STARTでのFE復帰を確認した。表示確認は一時保存領域を使って行った。 FPS表示中の上LCD[^3] · ADB検証ログ[^4]

## 実機適用後とSD上のROM

署名付きtest28の適用後にRGDSを再起動し、表示確認に使ったAzaharの実行ファイルが実機の実行ファイルと同じSHA-256であることを確認した。SD上のROMは全1,740件のパスが一致し、3DSの3本のSHA-256も一致した。 適用と照合のログ[^5]

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: ADBで採取したトレース（`output/rgds-3ds-live-fps/live-first.log`）
[^2]: 計測値（`output/rgds-3ds-live-fps/live-first.json`）
[^3]: FPS表示中の上LCD（`output/rgds-3ds-live-fps/fps-on-frame-upper-panel.png`）
[^4]: ADB検証ログ（`output/rgds-3ds-live-fps/candidate.log`）
[^5]: 適用と照合のログ（`output/rgds-3ds-live-fps/deploy.log`）
