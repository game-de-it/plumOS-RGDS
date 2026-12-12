# RGDS Azahar SAの照明テーブル残存負荷の検証

日本版『ゼルダの伝説 神々のトライフォース2』のリンクの寝室で、グリの最初のセリフを表示した状態をADBで測定した。MaliSX2、内部解像度1倍、CPU 1.992 GHz、GPU 800 MHz、DMC 920 MHzを共通にした。FPSは上下の物理LCDで完了したDRMフリップを数えた。

## アドレス計算・読み出し・補間の切り分け

各診断で変更する描画はアルファテストを無条件で通るものに限定し、test20の一定区間を使う処理も有効にした。アドレス計算の試験では範囲制限を簡略化し、読み出しと補間を実行した。読み出しの試験ではアドレスと補間係数に依存する軽い計算でテクセルを置き換えた。補間の試験ではテーブルのアドレスと読み出しを維持して傾きの適用を省いた。診断時には照明結果が変わる。実測の差には、参照分布やドライバーの命令スケジューリングの影響が含まれる。 [ArmのMaliカウンター解説](https://developer.arm.com/community/arm-community-blogs/b/mobile-graphics-and-gaming-blog/posts/mali-bifrost-family-performance-counters)

| 診断条件 | 1回目の上LCD | 再試験の上LCD |
|---|---:|---:|
| 通常表示 | 47.62 fps | 48.44 fps |
| アドレス計算を簡略化 | 48.77 fps | 49.10 fps |
| テーブルを読み出す代わりに軽い値を生成 | 49.13 fps | 49.72 fps |
| 補間を簡略化 | 48.46 fps | 49.12 fps |
| 通常表示に戻した測定 | 48.25 fps | 48.52 fps |

基準[^1] · アドレス計算[^2] · 読み出し[^3] · 補間[^4] · 通常表示に戻した測定[^5]

再試験では読み出しとアドレス計算の試験順を入れ替えた。読み出しの簡略化が両方の試験で最大のFPS改善を示した。再試験の初回起動では下LCDのKMS出力が無効だった。再起動して上下LCDの割り当てを確認してから測定をやり直した。 再試験の基準[^6] · アドレス計算[^7] · 読み出し[^8] · 補間[^9] · 復旧後の測定ログ[^10]

## 通常表示を保つ読み出し最適化の試作

テーブルの両端にある一定値の区間を使う試作では、鏡面反射の分布を決めるD0とD1に適用した条件が47.44 fpsで、D1だけの条件が47.94 fpsだった。区間境界も含む830,976ケースのうち、読み出しを省いた342,489ケースすべてで通常の処理と値が一致した。 D0とD1[^11] · D1[^12] · 数値照合[^13]

32ビット浮動小数点値2個の代わりに16ビット整数値2個を読み出し、シェーダーで値と傾きを復元する試作は47.94 fpsだった。D1の読み出しを早める試作は48.30 fpsだった。D1に両端の一定区間を使い、GPUドライバーに分岐の実装を任せる試作は48.70 fpsだった。同じ試験の終了時に通常処理に戻すと48.52 fpsだった。 詰めたテーブル[^14] · 先行読み出し[^15] · D1の両端を使う試作[^16] · 測定終了時の通常処理[^17]

鏡面反射のRGB係数がすべてゼロの項に対するD0・D1と反射色のテーブル読み出しを、シェーダー生成時に省いた試作は48.80 fpsだった。同じ試験の通常処理は開始時48.44 fps、終了時48.50 fpsだった。D1の両端を使う処理との組み合わせは48.20 fpsだった。 ゼロ係数の試作[^18] · 組み合わせ[^19] · 開始時の通常処理[^20] · 終了時の通常処理[^21]

## 配布用と同じ設定でのD1候補のADB実測

| 実行ファイルと区間 | 上LCD | 下LCD |
|---|---:|---:|
| test20の前回実測 | 48.686 fps | 48.744 fps |
| D1候補の1回目 | 48.386 fps | 48.343 fps |
| D1候補の2回目 | 48.646 fps | 48.593 fps |
| ゼロ係数候補の1回目 | 48.646 fps | 48.643 fps |
| ゼロ係数候補の2回目 | 48.646 fps | 48.643 fps |

診断処理を含まないD1候補をAzaharの実行パスに一時マウントした。test20と同じクロックと内部解像度1倍で、各20秒を測った。上の物理LCDに400×240の寝室とセリフ、下の物理LCDに320×240の地図を表示した。D1候補で測った二つの区間のALSA PCMはそれぞれ984回すべて `RUNNING` で、`XRUN` は0回だった。GPU負荷の中央値はいずれも99%だった。 test20[^22] · 1回目[^23] · 2回目[^24] · 上LCD[^25] · 下LCD[^26] · KMSの割り当て[^27] · 候補の差分[^28]

ゼロ係数の候補も診断処理を外して2回測った。上下LCDのソース領域は同じで、各20秒のALSA PCMは984回すべて `RUNNING` だった。2種類の候補からtest20を上回るFPSは得られなかった。候補を終了してFEへ戻し、実機のAzaharが以前に計測したtest20と同じSHA-256であることを確認した。test20の上LCDは60 fpsの81.1%に相当する。 ゼロ係数候補の1回目[^29] · 2回目[^30] · KMSの割り当て[^31] · 候補の差分[^32] · 終了とFE復帰[^33] · 実機の最終状態[^34]

## SD上のROMの保持確認

試験前後のファイル一覧で、ゲームROMのパスがすべて残っていることを確認した。使用したゼルダのSHA-256も既知の値と一致した。監査した範囲のファイル数は1,735件から1,740件になった。見当たらなかった4件は `ports/yakohyo` の予備Runtimeとスモークテスト用のファイルで、追加9件は同ポートのブラウザー保存データなどだった。今回の試験ではROMディレクトリへ書き込みや削除を行っていない。 開始時の一覧[^35] · 終了時の一覧[^36] · 差分とゼルダのハッシュ照合[^37]

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: 基準（`output/rgds-3ds-lut-residual/bedroom-standard.json`）
[^2]: アドレス計算（`output/rgds-3ds-lut-residual/bedroom-address-short.json`）
[^3]: 読み出し（`output/rgds-3ds-lut-residual/bedroom-fetch-short.json`）
[^4]: 補間（`output/rgds-3ds-lut-residual/bedroom-interpolate-short.json`）
[^5]: 通常表示に戻した測定（`output/rgds-3ds-lut-residual/bedroom-standard-return.json`）
[^6]: 再試験の基準（`output/rgds-3ds-lut-layout/bedroom-standard.json`）
[^7]: アドレス計算（`output/rgds-3ds-lut-layout/bedroom-address-short.json`）
[^8]: 読み出し（`output/rgds-3ds-lut-layout/bedroom-fetch-short.json`）
[^9]: 補間（`output/rgds-3ds-lut-layout/bedroom-interpolate-short.json`）
[^10]: 復旧後の測定ログ（`output/rgds-3ds-lut-layout/sweep.log`）
[^11]: D0とD1（`output/rgds-3ds-lut-residual/bedroom-dual-edges.json`）
[^12]: D1（`output/rgds-3ds-lut-residual/bedroom-dual-edges-d1.json`）
[^13]: 数値照合（`output/rgds-3ds-lut-final/verify-edges.c`）
[^14]: 詰めたテーブル（`output/rgds-3ds-lut-layout/bedroom-packed-read.json`）
[^15]: 先行読み出し（`output/rgds-3ds-lut-layout/bedroom-early-d1.json`）
[^16]: D1の両端を使う試作（`output/rgds-3ds-lut-layout/bedroom-dual-d1-default-control.json`）
[^17]: 測定終了時の通常処理（`output/rgds-3ds-lut-layout/bedroom-standard-return.json`）
[^18]: ゼロ係数の試作（`output/rgds-3ds-lut-zero/bedroom-zero-specular.json`）
[^19]: 組み合わせ（`output/rgds-3ds-lut-zero/bedroom-zero-specular-and-d1.json`）
[^20]: 開始時の通常処理（`output/rgds-3ds-lut-zero/bedroom-standard.json`）
[^21]: 終了時の通常処理（`output/rgds-3ds-lut-zero/bedroom-standard-return.json`）
[^22]: test20（`output/rgds-3ds-lighting-final/bedroom-installed.json`）
[^23]: 1回目（`output/rgds-3ds-lut-final/bedroom-installed.json`）
[^24]: 2回目（`output/rgds-3ds-lut-final/bedroom-repeat.json`）
[^25]: 上LCD（`output/rgds-3ds-lut-final/bedroom-installed-before-upper-panel.png`）
[^26]: 下LCD（`output/rgds-3ds-lut-final/bedroom-installed-before-lower-panel.png`）
[^27]: KMSの割り当て（`output/rgds-3ds-lut-final/bedroom-installed-before-kms.txt`）
[^28]: 候補の差分（`output/rgds-3ds-lut-final/d1-auto-preview.patch`）
[^29]: ゼロ係数候補の1回目（`output/rgds-3ds-lut-release/bedroom-installed.json`）
[^30]: 2回目（`output/rgds-3ds-lut-release/bedroom-repeat.json`）
[^31]: KMSの割り当て（`output/rgds-3ds-lut-release/bedroom-installed-before-kms.txt`）
[^32]: 候補の差分（`output/rgds-3ds-lut-release/scripts/native-lut-specular.patch`）
[^33]: 終了とFE復帰（`output/rgds-3ds-lut-release/verify.log`）
[^34]: 実機の最終状態（`output/rgds-3ds-lut-release/device-final.log`）
[^35]: 開始時の一覧（`output/rgds-3ds-lut-residual/roms-before.txt`）
[^36]: 終了時の一覧（`output/rgds-3ds-lut-release/roms-final.txt`）
[^37]: 差分とゼルダのハッシュ照合（`output/rgds-3ds-lut-final/device-audit.log`）
