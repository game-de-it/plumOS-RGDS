# マリオカート7の等速条件の比較

日本版の同じコースのスロット20をRAMに複製し、各起動で1回読み込んだ。内部解像度1倍、MaliSX2、上下の物理LCD各60 Hz。ゲーム速度100%は3DS相当の約59.8261仮想VBlank/秒で、1周期に約16.72msを使える。試験ではゲストARM11の命令予算を変え、LCD設定と実機CPUの周波数設定を共通にした。ゲストARM11の予算を下げた条件では、同じ仮想VBlank数でもゲーム側の描画更新頻度が変わる可能性があるため、ゲーム更新数と音声も別々に計測する。 ADB計測[^1]

前回の診断では、Vulkanの描画準備を大幅に省くと10秒窓のゲーム速度は97.98%だった。同じ操作の先頭60仮想VBlankは53.783回/秒で、試験中に下LCDの地図と上のレース映像が入れ替わった。等速かつ正しい表示の構成としては扱えない。 [5 FPS切り分け試験](../../docs/validation/2026-12-06-rgds-3ds-fps5-probe.md)

初回の5条件は、起動時の仮想ARM11設定だけを確認していた。ロード時にタイマーをデシリアライズする一方、CPU倍率はステートに含まれない。仮想ARM11を変更した初回の結果は有効な倍率比較から外した。計測用ビルドで読み込み完了直後に全タイマーへ倍率を適用し、ログで確認してから再計測した。 タイマーの保存項目[^2] · [試験用の設定適用](../../scripts/3ds-rgds-new/fps-probe-display.py#L46)

仮想ARM11が通常設定の基準では、同じ入力を保持した先頭60仮想VBlankが24.74 ms/VBlankだった。内訳はゲストCPU 13.65ms、PICA 7.04ms、残り約4.05ms。等速には約8.02ms/VBlankの短縮が必要になる。各区間の経過時間には同期や待機が含まれる。 基準の計測[^3]

| 構成 | ゲーム速度（中央値） | 上画面のゲーム更新/秒 | 先頭60仮想VBlank | PCM補完率 |
| --- | ---: | ---: | ---: | ---: |
| 基準・仮想ARM11 100% | 78.71% | 45.74 | 24.74 ms/VBlank | 0% |
| 単眼・仮想ARM11 75% | 75.37% | 43.97 | 25.23 ms/VBlank | 0.381% |
| 単眼・仮想ARM11 60%・固定描画領域と送信集約オフ | 74.11% | 43.44 | 25.30 ms/VBlank | 0% |
| 単眼・仮想ARM11 40%・固定描画領域と送信集約オフ・低画質 | 75.89% | 44.33 | 25.38 ms/VBlank | 0.281% |

単眼は立体視の右目表示を省き、上下の物理LCDへの出力は両方保持した。すべての再計測でステート読み込み後の指定倍率をログで確認した。空白画面は0件だった。固定画像との差分を検出した条件も、抽出画像では上下が入れ替わる現象は見られなかった。試した組み合わせに等速の構成はなく、仮想ARM11 40%の条件でも固定区間のゲストCPU時間は14.19ms/VBlank、PICAは7.23ms/VBlankだった。 再計測の集計[^4] · 40%条件の上下LCDのサンプル[^5]

試験後は通常のtest37に復帰した。元のステート2件と確認対象ROM2本のSHA-256、SD上のROM1,740件の一覧は試験前後で一致した。 保存データの照合[^6]

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: ADB計測（`output/rgds-3ds-independent/benchmark-speed-combinations.py`）
[^2]: タイマーの保存項目（`output/rgds-3ds/source/src/core/core_timing.h:237`）
[^3]: 基準の計測（`output/rgds-3ds-independent/speed-combinations-kart/reference/kart-report.json`）
[^4]: 再計測の集計（`output/rgds-3ds-independent/speed-combinations-confirmed-kart/summary.json`）
[^5]: 40%条件の上下LCDのサンプル（`output/rgds-3ds-independent/speed-combinations-confirmed-kart/mono40-standard-submissions-low-quality/kart-lower-suspect.png`）
[^6]: 保存データの照合（`output/rgds-3ds-independent/speed-combinations-confirmed-kart/preserved-after.json`）
