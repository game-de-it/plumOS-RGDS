# RGDS Azahar SAのTEV丸め境界と精度を保つ最適化

MaliSX2で動くAzahar SAを使用した。日本版『ゼルダの伝説 神々のトライフォース2』でグリの最初のセリフを表示したリンクの寝室をADBで測定した。内部解像度1倍で、上下の物理LCDに対するDRMフリップ完了イベントを計数した。

## 次段の8ビット丸めが変わる条件

前段の整数値 `n` を `n × (1/255)` でfloat32へ正規化する。次段で係数 `c` を掛けた後、再度255を掛けて8ビットへ丸めるとき、範囲制限を省くことでMaliSX2の最適化が3つの乗算をまとめられる。中間のfloat32の丸めが消え、ちょうど半整数に近い値は丸め先が変わりうる。

Mali-G52で前段のコードが125、係数が0.5の例を再現した。正規化を経由した次段の値は62.500003815、乗算をまとめた場合は62.5になり、8ビット出力は63と62に分かれた。最初の数値試験で比較した7,340,032成分のうち、前段の範囲外は0件、次段の丸め差は373件だった。SPIR-Vの命令に直接指定を追加した試験では、次段の乗算だけに `NoContraction` を付けても差が残った。前段の正規化への指定、上限のみ、下限のみの3条件はそれぞれ5,242,880成分で次段の差が0件だった。 再現例[^1] · SPIR-V命令単位の照合[^2] · [Khronos SPIR-VのNoContraction](https://registry.khronos.org/SPIR-V/specs/unified1/SPIRV.html)

## GPUとメモリのクロック比較

| クロック条件 | 上LCD |
|---|---:|
| CPU 1.992 GHz・GPU 800 MHz・DMC 920 MHz | 58.844 fps |
| CPUだけ1.800 GHz | 58.629 fps |
| GPUだけ700 MHz | 54.624 fps |
| DMCだけ780 MHz | 54.617 fps |

CPUの小幅な変更よりGPUとメモリコントローラーの変更に大きく反応した。すべての測定で3DSの2画面を物理LCDへ出力した。

## 丸め差を防ぐ版の比較

| 条件 | 上LCD | 下LCD |
|---|---:|---:|
| 前段の正規化をすべて保護 | 57.546 fps | 57.551 fps |
| 上限だけを残す | 57.380 fps | 57.301 fps |
| 下限だけを残す | 57.879 fps | 57.888 fps |
| 後続の演算が利用する前段の正規化を保護 | 56.880 fps | 56.889 fps |
| 上限を残し、初期バッファの端点を定数化 | 57.372 fps | 57.381 fps |
| 上下限を両方適用 | 57.296 fps | 57.381 fps |
| 後続が利用する正規化だけ保護し、初期バッファの端点を定数化 | 57.463 fps | 57.388 fps |
| 後続で使う出力だけに下限を残す | 58.629 fps | 58.634 fps |
| 丸め直す出力だけに下限を残す | 58.712 fps | 58.721 fps |
| 丸め直しと後段への依存がある出力だけに下限を残す | 57.963 fps | 57.969 fps |

採用した処理は「丸め直す出力だけに下限を残す」。0〜1に収まると判定できる場合、新しく8ビットへ丸めて正規化した結果には下限0を残す。丸め済みの値を引き継ぐ場合は制限を重ねず、範囲が未知の結果には従来の制限を適用する。照明ルーチンはtest20のソースと一致する。 [最適化差分](../../scripts/3ds/native-tev-precision.patch) · 照明処理の照合[^3]

上下限を適用した試作と、丸め済み値の引き継ぎを使った試作をMaliのカウンターでも比較した。DRMフリップ数で正規化したフレーム当たりのフラグメントサイクルは約1,043万から約1,011万、命令数は約981万から約958万に下がった。DMCを780 MHzに下げた試験では、通常時と比べてフレーム当たりのL2読み込み・書き込み待ちが増えた。 上下限のカウンター[^4] · 引き継ぎを省略した版のカウンター[^5] · DMC 780 MHzのカウンター[^6]

## 配布用バイナリのADB実測

| 配布用実行ファイル | 上LCD | 下LCD |
|---|---:|---:|
| test24の2回平均 | 58.819 fps | 58.828 fps |
| test25の1回目 | 58.794 fps | 58.804 fps |
| test25の2回目 | 59.045 fps | 59.054 fps |
| test25の2回平均 | 58.919 fps | 58.929 fps |

同じ寝室を20秒ずつ2回測定した。上LCDはtest24より0.10 fps向上し、60 fpsの98.2%に達した。内部解像度1倍で、上の物理LCDには400×240の寝室とセリフ、下には320×240の地図を表示した。ALSA PCMは1回目が984回、2回目が984回すべて `RUNNING` だった。 1回目[^7] · 2回目[^8] · 上LCD[^9] · 下LCD[^10] · KMSの割り当て[^11]

## 更新後とSD上のROM

署名付きtest25を実機に適用し、再起動後のAzahar実行ファイルが測定したバイナリと同じSHA-256であることを確認した。上下の物理LCDへのタイトル表示、ALSA再生、SELECT＋STARTでのFE復帰も確認した。SD上のROMディレクトリにあった1,740件のパスはすべて残り、3DSの3本はSHA-256も一致した。 署名・再起動・ROM照合[^12] · 再起動後の起動と操作[^13]

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: 再現例（`output/rgds-3ds-tev25-probe/round-examples.txt`）
[^2]: SPIR-V命令単位の照合（`output/rgds-3ds-tev25-probe/direct-guards-device.log`）
[^3]: 照明処理の照合（`output/rgds-3ds-tev25-final/lighting-crosscheck.log`）
[^4]: 上下限のカウンター（`output/rgds-3ds-tev25-probe/bedroom-full-clamp-hwcnt.csv`）
[^5]: 引き継ぎを省略した版のカウンター（`output/rgds-3ds-tev25-probe/bedroom-lower-forward-hwcnt.csv`）
[^6]: DMC 780 MHzのカウンター（`output/rgds-3ds-tev25-probe/bedroom-clock-dmc-780-hwcnt.csv`）
[^7]: 1回目（`output/rgds-3ds-tev25-final/bedroom-installed.json`）
[^8]: 2回目（`output/rgds-3ds-tev25-final/bedroom-repeat.json`）
[^9]: 上LCD（`output/rgds-3ds-tev25-final/bedroom-installed-before-upper-panel.png`）
[^10]: 下LCD（`output/rgds-3ds-tev25-final/bedroom-installed-before-lower-panel.png`）
[^11]: KMSの割り当て（`output/rgds-3ds-tev25-final/bedroom-installed-before-kms.txt`）
[^12]: 署名・再起動・ROM照合（`output/rgds-3ds-tev25-final/deploy.log`）
[^13]: 再起動後の起動と操作（`output/rgds-3ds-tev25-final/smoke.log`）
