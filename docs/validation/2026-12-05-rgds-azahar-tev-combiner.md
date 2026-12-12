# RGDS Azahar SAのTEV色合成と範囲制限

MaliSX2で動くAzahar SAを使用し、日本版『ゼルダの伝説 神々のトライフォース2』のリンクの寝室をADBで測定した。グリの最初のセリフを表示した状態で、内部解像度1倍、CPU 1.992 GHz、GPU 800 MHz、DMC 920 MHzに揃えた。FPSは上下の物理LCDに対するDRMフリップ完了イベントから求めた。

## 残っている負荷の比較

| 診断条件 | 上LCD | 下LCD |
|---|---:|---:|
| test22相当の通常処理 | 57.112 fps | 57.121 fps |
| 色とアルファの合成演算を簡略化 | 58.708 fps | 58.717 fps |
| RGBの合成演算を簡略化 | 58.379 fps | 58.385 fps |
| ステージ出力の範囲制限を省略 | 58.296 fps | 58.305 fps |
| 通常処理に戻して再測定 | 56.913 fps | 56.921 fps |

合成演算の診断では、演算が読む入力を保持して最小値演算に置換した。RGBだけを簡略化する試験ではアルファと、同じ演算結果をアルファへ渡すDot3_RGBAを保持した。診断はアルファテストが常時通る描画に適用した。合成の短縮でFPS改善幅が最大だった。診断で色と画面の明るさが変わるため、差分はこの場面の負荷を比較する目安。 通常処理[^1] · 色とアルファ[^2] · RGBのみ[^3] · 範囲制限[^4]

## 描画を保つ色合成の最適化

寝室で生成された45件のフラグメントシェーダー設定を調べた。RGBAの一部に任意の値がある一方、TEVの乗算で使うRGBやアルファだけが0または255という組み合わせが繰り返し現れた。TEVが実際に読む成分の値を抽出し、その成分が0または255ならシェーダー生成時に0または1へ展開する。動的な成分は従来のユニフォームから読み出す。ドライバーが乗算のゼロや恒等演算を省ける。定数マスクと値は既存のシェーダーキャッシュキーに含めた。 寝室のシェーダー設定[^5] · [最適化の差分](../../scripts/3ds/native-tev-combiner.patch)

成分別の定数化は上LCDが初回57.546 fps、再試験57.626 fpsだった。ゼロからの補間を乗算に短縮した版は57.459 fps、範囲制限を丸めより前に移した版は55.041 fpsだった。加算のバイアスをFMAにまとめた版は2回平均57.628 fpsだった。 試作の計測[^6] · 補間の計測[^7] · FMAの計測[^8]
配布用test23には成分別の定数化を採用した。
照明ルーチンはtest20のソースと一致した。 照明処理の照合[^9]

## 配布用バイナリのADB実測

| 配布用実行ファイル | 上LCD | 下LCD |
|---|---:|---:|
| test22の2回平均 | 57.043 fps | 57.049 fps |
| test23の1回目 | 57.743 fps | 57.702 fps |
| test23の2回目 | 57.645 fps | 57.651 fps |
| test23の2回平均 | 57.694 fps | 57.677 fps |

同じ寝室を20秒ずつ2回測定した。上LCDはtest22より0.65 fps向上し、60 fpsの96.2%に達した。内部解像度1倍で、上の物理LCDには400×240の寝室とセリフ、下には320×240の地図を表示した。ALSA PCMは1回目が984回、2回目が984回すべて `RUNNING` だった。 1回目[^10] · 2回目[^11] · 上LCD[^12] · 下LCD[^13] · KMSの割り当て[^14]

## 更新後とSD上のROM

署名付きtest23を実機に適用し、再起動後のAzahar実行ファイルが測定したバイナリと同じSHA-256であることを確認した。上下の物理LCDへのタイトル表示、ALSA再生、SELECT＋STARTでのFE復帰も確認した。SD上のROMディレクトリにあった1,740件のパスはすべて残り、3DSの3本はSHA-256も一致した。 署名・再起動・ROM照合[^15] · 再起動後の起動と操作[^16]

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: 通常処理（`output/rgds-3ds-tev23-probe/bedroom-standard.json`）
[^2]: 色とアルファ（`output/rgds-3ds-tev23-probe/bedroom-combiner-short.json`）
[^3]: RGBのみ（`output/rgds-3ds-tev23-probe/bedroom-combiner-sample-preserving.json`）
[^4]: 範囲制限（`output/rgds-3ds-tev23-probe/bedroom-clamp-short.json`）
[^5]: 寝室のシェーダー設定（`output/rgds-3ds-tev23-probe/stage-profile.txt`）
[^6]: 試作の計測（`output/rgds-3ds-tev23-probe/variants.log`）
[^7]: 補間の計測（`output/rgds-3ds-tev23-probe/endpoint-mix.log`）
[^8]: FMAの計測（`output/rgds-3ds-tev23-probe/bias.log`）
[^9]: 照明処理の照合（`output/rgds-3ds-tev23-final/lighting-crosscheck.log`）
[^10]: 1回目（`output/rgds-3ds-tev23-final/bedroom-installed.json`）
[^11]: 2回目（`output/rgds-3ds-tev23-final/bedroom-repeat.json`）
[^12]: 上LCD（`output/rgds-3ds-tev23-final/bedroom-installed-before-upper-panel.png`）
[^13]: 下LCD（`output/rgds-3ds-tev23-final/bedroom-installed-before-lower-panel.png`）
[^14]: KMSの割り当て（`output/rgds-3ds-tev23-final/bedroom-installed-before-kms.txt`）
[^15]: 署名・再起動・ROM照合（`output/rgds-3ds-tev23-final/deploy.log`）
[^16]: 再起動後の起動と操作（`output/rgds-3ds-tev23-final/smoke.log`）
