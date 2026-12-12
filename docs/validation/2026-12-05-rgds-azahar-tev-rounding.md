# RGDS Azahar SAのTEV丸め

MaliSX2を使うAzahar SAで、test21と同じ日本版『ゼルダの伝説 神々のトライフォース2』を実行した。グリの最初のセリフが表示されたリンクの寝室で、内部解像度1倍、CPU 1.992 GHz、GPU 800 MHz、DMC 920 MHzに揃えた。上下の値は物理LCDへ完了したDRMフリップの頻度。

## TEVの負荷比較

| 診断条件 | 上LCD | 下LCD |
|---|---:|---:|
| test21相当の通常処理 | 55.708 fps | 55.716 fps |
| 8ビット丸めを省略 | 59.212 fps | 59.302 fps |
| 出力の範囲制限を省略 | 58.379 fps | 58.388 fps |
| 合成演算を軽い演算に置換 | 58.877 fps | 58.886 fps |
| 通常処理に戻して再測定 | 55.641 fps | 55.650 fps |

丸めの変更で上LCDの改善幅が最大だった。診断の3条件はアルファテストが常に通る描画に適用した。色合成の置換は各演算で使う入力を残して最小値演算で代用したため、描画内容とGPUカウンターも変わる。すべての診断でtest20の照明テーブルを使用した。 通常処理[^1] · 丸め[^2] · 範囲制限[^3] · 色合成[^4]

## 丸めの最適化

TEVの色とアルファそれぞれについて、浮動小数点値がすでに8ビットに揃っていると判断できる場合に再丸めを省く。対象は前段の出力、丸め済みの頂点色、0または1に特殊化した定数、実際に前段の出力が書き込まれたバッファ成分。0の加減算や1の乗算などで丸め済みの値を保つ場合も再利用する。倍率と範囲制限は引き続き適用し、一般の色の反転や一般の合成では従来の丸めを使う。シェーダーキャッシュは追加フラグで区別した。 [差分](../../scripts/3ds/native-tev-rounding.patch) · test20からの照明処理の照合[^5]

置換の再利用だけでは上LCDが57.130 fps、バッファと値を保つ演算まで広げると57.376 fpsだった。後者の範囲制限も一部省略した試作は57.126 fps、丸めを8ビットパック命令に置き換えた試作は48.203 fpsだった。0.5を足して切り捨てる代替は、Mali-G52の照合で丸め境界を含む1,048,576件中66,560件の8ビット値が異なった。丸め済みの頂点色と前段値の再利用では倍率1・2・4を含む36,882件で従来の出力と同じビット列を確認した。 再利用の拡張[^6] · Mali-G52での数値照合[^7] · 丸め済み値の照合[^8]

## 配布用バイナリのADB実測

| 配布用実行ファイル | 上LCD | 下LCD |
|---|---:|---:|
| test21の2回平均 | 55.716 fps | 55.728 fps |
| test22の1回目 | 57.095 fps | 57.101 fps |
| test22の2回目 | 56.992 fps | 56.998 fps |
| test22の2回平均 | 57.043 fps | 57.049 fps |

同じ寝室を20秒ずつ2回測定した。上LCDはtest21より1.33 fps向上し、60 fpsの95.1%に達した。内部解像度1倍で、上の物理LCDには400×240の寝室とセリフ、下には320×240の地図を表示した。ALSA PCMは1回目が984回、2回目が984回すべて `RUNNING` だった。 1回目[^9] · 2回目[^10] · 上LCD[^11] · 下LCD[^12] · KMSの割り当て[^13]

## 更新後とSD上のROM

署名付きtest22を実機に適用し、再起動後のAzahar実行ファイルが測定したバイナリと同じSHA-256であることを確認した。上下の物理LCDへのタイトル表示、ALSA再生、SELECT＋STARTでのFE復帰も確認した。SD上のROMディレクトリにあった1,740件のパスはすべて残り、3DSの3本はSHA-256も一致した。 署名・再起動・ROM照合[^14] · 再起動後の起動と操作[^15]

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: 通常処理（`output/rgds-3ds-tev-residual/bedroom-standard.json`）
[^2]: 丸め（`output/rgds-3ds-tev-residual/bedroom-round-short.json`）
[^3]: 範囲制限（`output/rgds-3ds-tev-residual/bedroom-clamp-short.json`）
[^4]: 色合成（`output/rgds-3ds-tev-residual/bedroom-combiner-short.json`）
[^5]: test20からの照明処理の照合（`output/rgds-3ds-tev22-final/lighting-crosscheck.log`）
[^6]: 再利用の拡張（`output/rgds-3ds-tev-residual/bedroom-expanded-reuse.json`）
[^7]: Mali-G52での数値照合（`output/rgds-3ds-tev-checks/numerical-device.log`）
[^8]: 丸め済み値の照合（`output/rgds-3ds-tev-checks/reuse.c`）
[^9]: 1回目（`output/rgds-3ds-tev22-final/bedroom-installed.json`）
[^10]: 2回目（`output/rgds-3ds-tev22-final/bedroom-repeat.json`）
[^11]: 上LCD（`output/rgds-3ds-tev22-final/bedroom-installed-before-upper-panel.png`）
[^12]: 下LCD（`output/rgds-3ds-tev22-final/bedroom-installed-before-lower-panel.png`）
[^13]: KMSの割り当て（`output/rgds-3ds-tev22-final/bedroom-installed-before-kms.txt`）
[^14]: 署名・再起動・ROM照合（`output/rgds-3ds-tev22-final/deploy.log`）
[^15]: 再起動後の起動と操作（`output/rgds-3ds-tev22-final/smoke.log`）
