# RGDS Azahar SAのタッチとコントローラー

## 実機から観測した入力

下の物理LCDのGoodixタッチパネルは `ABS_MT_POSITION_X/Y` で座標を、`ABS_MT_TRACKING_ID` で接触と離上を送信した。実機の左上と右下のタップはそれぞれ `(21, 36)` と `(601, 431)` だった。座標と接触をこの経路で受け取り、下LCDが表示する320×240の3DS画面へ変換した。リリースを受けるとAzaharへ離上を通知する。

左スティックが `ABS_Z` と `ABS_RX`、右スティックが `ABS_RY` と `ABS_RZ` を使うことを確認し、対応を修正した。両スティックの各軸を正負両方向に入力し、Azaharの入力デバイスが期待した軸だけを更新し、中立に戻ることを診断用ビルドで確認した。物理A/B/X/Yの入力コードは順に304、305、307、306。Azaharのボタン名ごとに対応を指定し、SELECT＋STARTの終了処理とゲーム内のSELECT/STARTは同じ物理ボタンを使う。 実ボタン・タッチのログ[^1] · スティックの診断ログ[^2] · [入力実装](../../scripts/3ds/native-main.cpp)

## ADBでの起動と操作

Nintendo 3DSのゲーム別設定で `SA: AZAHAR` を選んだ状態から、実機FEの通常経路でゼルダを起動した。Aでタイトル画面を進め、十字キーでファイル1と2を移動できた。下画面のファイル3をタップして開き、Bでファイル選択に戻った。上下の物理LCDへの表示、ALSAの再生状態、SELECT＋STARTでFEへ復帰できることも確認した。ゲーム内の試験は一時保存領域で行った。 ADBの操作ログ[^3] · ファイル選択画面[^4] · タップ直後の画面[^5]

## test27適用後とSD上のROM

署名付きのtest27をUSB ADBで適用した。再起動後に、実機のAzaharが試験済みの実行ファイルと同じSHA-256であることを確認した。描画経路はtest26の設定を使い、1倍と上下の物理LCDへの出力を維持した。SD上のROMは1,740件のパスが更新前後で一致し、3DSの3本はSHA-256も一致した。 更新後の照合[^6]

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: 実ボタン・タッチのログ（`output/rgds-3ds-input/physical-input.log`）
[^2]: スティックの診断ログ（`output/rgds-3ds-input/analog-device.log`）
[^3]: ADBの操作ログ（`output/rgds-3ds-input/candidate.log`）
[^4]: ファイル選択画面（`output/rgds-3ds-input/candidate-files-frame-lower-panel.png`）
[^5]: タップ直後の画面（`output/rgds-3ds-input/candidate-touch-file3-frame-lower-panel.png`）
[^6]: 更新後の照合（`output/rgds-3ds-input/deploy.log`）
