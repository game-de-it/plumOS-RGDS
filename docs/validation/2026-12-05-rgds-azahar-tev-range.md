# RGDS Azahar SAのTEV出力の範囲制限

MaliSX2で動くAzahar SAを使用し、日本版『ゼルダの伝説 神々のトライフォース2』のリンクの寝室をADBで測定した。グリの最初のセリフを表示した状態で、内部解像度1倍、CPU 1.992 GHz、GPU 800 MHz、DMC 920 MHzに揃えた。FPSは上下の物理LCDに対するDRMフリップ完了イベントから求めた。

## 省略条件の比較

| 条件 | 上LCD | 下LCD |
|---|---:|---:|
| test23の通常処理 | 57.640 fps | 57.588 fps |
| 定数色・照明色・前段出力に限って判定 | 58.796 fps | 58.804 fps |
| 頂点色と通常のテクスチャも含めて判定 | 58.627 fps | 58.638 fps |
| RGBとアルファの両方が収まるステージだけ省略 | 58.463 fps | 58.388 fps |
| 置換と乗算だけで省略 | 58.293 fps | 58.219 fps |
| test23の通常処理に戻して再測定 | 57.176 fps | 57.184 fps |

すべての試作で、0〜1に収まることをシェーダー生成時に判定できる出力だけ範囲制限を省いた。採用した条件は「定数色・照明色・前段出力に限って判定」。 実測ログ[^1] · 生成したステージの省略箇所[^2]

## 範囲制限を省ける条件

RGBとアルファの入力をそれぞれ追い、0〜1に収まることがわかる入力に対し、置換、乗算、補間など結果がその範囲に収まる演算を判定する。0の加算や、積または加算項が0になる積和も判定の対象。倍率が1の出力に適用する。8ビット丸めと倍率の順序は維持し、補間の浮動小数点誤差は既存の丸めで吸収される。範囲を証明できない演算、倍率2または4、Dot3_RGBAには範囲制限を適用する。Mali-G52で演算順序を固定して8,388,608入力を照合した。境界付近を含め、範囲外の値、制限前後の出力差、次段の8ビット出力差は0件だった。 [SPIR-Vの丸めと補間](https://registry.khronos.org/SPIR-V/specs/unified1/GLSL.std.450.html) · 数値照合[^3] · 演算順序を固定する前の照合[^4] · [範囲判定の差分](../../scripts/3ds/native-tev-range.patch)

演算順序を固定する前の数値試験でも、制限前後の値と範囲は一致した。同じシェーダー内で次段まで計算する一部のケースでは次段の8ビット出力だけに差が出た。配布用バイナリの表示はKMSのキャプチャでも照合した。

照明ルーチンはtest20のソースと一致する。 照明処理の照合[^5]

## 配布用バイナリのADB実測

| 配布用実行ファイル | 上LCD | 下LCD |
|---|---:|---:|
| test23の2回平均 | 57.694 fps | 57.677 fps |
| test24の1回目 | 58.744 fps | 58.754 fps |
| test24の2回目 | 58.894 fps | 58.903 fps |
| test24の2回平均 | 58.819 fps | 58.828 fps |

同じ寝室を20秒ずつ2回測定した。上LCDはtest23より1.12 fps向上し、60 fpsの98.0%に達した。内部解像度1倍で、上の物理LCDには400×240の寝室とセリフ、下には320×240の地図を表示した。ALSA PCMは1回目が984回、2回目が984回すべて `RUNNING` だった。 1回目[^6] · 2回目[^7] · 上LCD[^8] · 下LCD[^9] · KMSの割り当て[^10]

## 更新後とSD上のROM

署名付きtest24を実機に適用し、再起動後のAzahar実行ファイルが測定したバイナリと同じSHA-256であることを確認した。上下の物理LCDへのタイトル表示、ALSA再生、SELECT＋STARTでのFE復帰も確認した。SD上のROMディレクトリにあった1,740件のパスはすべて残り、3DSの3本はSHA-256も一致した。 署名・再起動・ROM照合[^11] · 再起動後の起動と操作[^12]

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: 実測ログ（`output/rgds-3ds-tev24-probe/sweep.log`）
[^2]: 生成したステージの省略箇所（`output/rgds-3ds-tev24-final/stage-counts.txt`）
[^3]: 数値照合（`output/rgds-3ds-tev24-probe/range-device.log`）
[^4]: 演算順序を固定する前の照合（`output/rgds-3ds-tev24-probe/range-fused-context-device.log`）
[^5]: 照明処理の照合（`output/rgds-3ds-tev24-final/lighting-crosscheck.log`）
[^6]: 1回目（`output/rgds-3ds-tev24-final/bedroom-installed.json`）
[^7]: 2回目（`output/rgds-3ds-tev24-final/bedroom-repeat.json`）
[^8]: 上LCD（`output/rgds-3ds-tev24-final/bedroom-installed-before-upper-panel.png`）
[^9]: 下LCD（`output/rgds-3ds-tev24-final/bedroom-installed-before-lower-panel.png`）
[^10]: KMSの割り当て（`output/rgds-3ds-tev24-final/bedroom-installed-before-kms.txt`）
[^11]: 署名・再起動・ROM照合（`output/rgds-3ds-tev24-final/deploy.log`）
[^12]: 再起動後の起動と操作（`output/rgds-3ds-tev24-final/smoke.log`）
