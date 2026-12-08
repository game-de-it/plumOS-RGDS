# RGDSにおけるAzahar SAのJITペア化とコンテキスト再利用の組み合わせ

## 比較条件

test32を基準に、ゲスト汎用レジスタの連続した読み書きをARM64の`LDP`／`STP`にまとめる変更と、同じページテーブルを選ぶときにJITコンテキストを保存・復元せず使い続ける変更を組み込んだ。1本の比較用実行ファイルから、両方無効、ペア化のみ、再利用のみ、両方有効を環境変数で選んだ。各条件を2回起動し、2巡目は条件の順番を逆にした。[比較用ビルド](../../output/rgds-3ds-cpusplit/build-jit-combined.sh) · [実機試験の順番と切り替え](../../output/rgds-3ds-cpusplit/run-jit-combined.sh)

『ゼルダの伝説 神々のトライフォース2』のスロット1を一時領域に複製した。各起動で一度だけ読み込み、同じプロセス内で川沿いの境界を左右交互に7回通過した。MaliSX2 Vulkan、内部解像度1倍、上下の物理LCD、`Game 30 FPS: On`を使用した。FPSは入力中の両LCDのDRMフリップ数、ゲーム速度は仮想VBlankと59.8261 Hzの比率から算出した。再通過は各起動の3〜7回目を集計した。[実機計測スクリプト](../../output/rgds-3ds-cpusplit/traverse.py)

## FPSとゲーム速度

各条件の2回起動分を平均した。

| 設定 | 再通過 上／下LCD | 再通過 ゲーム速度 | 初回 上／下LCD | 初回 ゲーム速度 |
|---|---:|---:|---:|---:|
| 両方無効 | 23.60／23.55fps | 78.37% | 11.61／11.46fps | 32.43% |
| ペア化のみ | 23.30／23.35fps | 78.59% | 10.08／9.93fps | 33.45% |
| コンテキスト再利用のみ | 23.53／23.53fps | 78.11% | 10.40／10.25fps | 35.02% |
| 両方有効 | 23.80／23.80fps | 79.52% | 10.85／10.85fps | 34.75% |

両方有効の再通過は、両方無効に比べて上LCDが平均0.20fps、下LCDが0.25fps、ゲーム速度が1.16ポイント上がった。各巡の上LCDの差は+0.06fpsと+0.33fps。無効時の2試行にも0.37fpsの差があり、今回の単独条件では前回のFPS向上を再現できなかった。両方有効の平均は四条件で最も高いものの、前回の改善が加算される効果は確認できなかった。[起動ごとの測定値](../../output/rgds-3ds-cpusplit/jit-combined/comparison.txt) · [集計JSON](../../output/rgds-3ds-cpusplit/jit-combined/comparison.json)

両方有効時には各起動で1,007組の読み出しと7,543〜7,547組の書き出しがペア化され、再通過では393,776〜396,003回のコンテキスト保存・復元を省いた。仮想VBlankあたりの主スレッドCPU時間は、両方無効から両方有効にするとゲストCPU実行が13.12msから13.05msへ、ゲスト実行やPICAなどを除いた処理が2.07msから1.91msへ短縮した。初回のJIT生成時間は両方無効で平均1.63秒、両方有効で平均1.64秒だった。[両方有効の1回目の記録](../../output/rgds-3ds-cpusplit/jit-combined/jit-combined-both-a-summary.txt) · [2回目の記録](../../output/rgds-3ds-cpusplit/jit-combined/jit-combined-both-b-summary.txt)

## 上下LCDと保存データ

両方有効時の上下LCDを連続取得し、上にゲーム画面、下に地図が出ることを確認した。8試行の計56区間で取得した17,183件の画像を照合し、既知の上LCDへの地図混入は0件だった。再通過の全区間で内部30 FPSの計測フラグが有効だった。試験後はtest32のFEに戻し、元のスロット1のSHA-256、SD上の既存ROM 1,740件のパス、検証対象の3DS ROM 3本のSHA-256を照合した。試験版はホストに保存し、実機の一時ファイルを削除した。[両方有効時の上下LCD](../../output/rgds-3ds-cpusplit/jit-combined-both-a-5-overview.png) · [保存データとROMの照合](../../output/rgds-3ds-cpusplit/jit-combined/preservation.log) · [試験版のSHA-256](../../output/rgds-3ds-cpusplit/jit-combined/build.sha256)
