# RGDS Azahar SAの照明テーブル参照の検証

MaliSX2を使うAzahar SAで、日本版『ゼルダの伝説 神々のトライフォース2』のリンクの寝室を測定した。グリの最初のセリフを表示し、内部解像度1倍、400×480合成、CPU 1.992 GHz、GPU 800 MHz、DMC 920 MHzを共通にした。上下の物理LCDそれぞれで完了したDRMフリップを数えた。

## 法線・光ベクトル計算と照明テーブルの切り分け

| 診断条件 | 上LCDのFPS | フラグメント処理のGPUサイクル/フレーム |
|---|---:|---:|
| 通常表示 | 47.44 | 約1,335万 |
| 法線・光ベクトル計算を簡略化 | 51.44 | 約1,203万 |
| 照明テーブルのメモリ読出しを簡略化 | 50.54 | 約1,250万 |
| 照明テーブルのアドレス・読出し・補間を簡略化 | 52.79 | 約1,175万 |

アルファテストに無条件で通る描画を対象とした。ベクトルの診断では、座標に応じた変化と照明テーブル参照を維持し、法線の回転と光ベクトルの正規化を軽い演算に置き換えた。テーブルの診断では元のベクトルを使い、メモリ読出しだけを省く条件と、テーブル座標と補間まで省く条件を比較した。診断の変更で照明の見え方が変わる。各FPSの改善幅には、参照先の分布など処理間の影響が含まれる。 通常表示[^1] · ベクトル[^2] · メモリ読出し[^3] · アドレス・読出し・補間[^4] · [Arm Maliのカウンター解説](https://developer.arm.com/community/arm-community-blogs/b/mobile-graphics-and-gaming-blog/posts/mali-bifrost-family-performance-counters)

## 通常表示で比較した実装

照明テーブルをストレージバッファで読み出す試作は40.78 fpsだった。同一の参照位置を使う二つの鏡面反射テーブルをまとめる試作は47.53 fpsだった。調べたシェーダーでは、主な二つのテーブルがそれぞれ法線とハーフベクトルの内積、法線と視線の内積で参照位置を求めていた。 ストレージバッファ[^5] · 二つのテーブルの一括読出し[^6]

内容の一致するテーブルを固定GPUアドレスに置く試作は47.70 fpsで、同じ測定の通常表示も47.70 fpsだった。非負の参照座標で浮動小数点の床関数と下限クランプを省く試作は47.79 fpsだった。 測定内の通常表示[^7] · アドレスの再利用[^8] · 非負座標の整数化[^9]

## 採用した照明テーブルの最適化

鏡面反射の分布を決めるPICAの照明テーブルD0とD1をアップロードするとき、すべての項目が同じ値で補間の傾きがゼロになる連続区間を検出する。12項目以上続く区間を対象とし、符号付きの座標では非負側を含む区間を優先する。フラグメントシェーダーは座標がその区間内なら同じ定数を返し、区間外では通常どおりテーブルを参照して補間する。この選び方は同じ試作の基準47.55 fpsに対して48.62 fpsで、最長の区間を選ぶ試作の48.02 fpsを上回った。符号付きと非負の座標で、境界付近も含む210,432ケースで計算結果が一致した。 [リリースパッチ](../../scripts/3ds/native-lighting.patch) · 基準[^10] · 最長区間[^11] · 非負側を優先[^12] · 数値照合[^13]

## 配布用バイナリのADB実測

| 配布用実行ファイル | 上LCD | 下LCD |
|---|---:|---:|
| test19 | 47.446 fps | 47.453 fps |
| test20 | 48.686 fps | 48.744 fps |

通常の実行パスに配布用バイナリを一時マウントし、同じ寝室を20秒測定した。上LCDでは約2.6%向上し、60 fpsの約81%に達した。GPU負荷の中央値は99%だった。KMSの映像ソースは上の物理LCDが400×240で、下の物理LCDが320×240だった。上に寝室とセリフ、下に地図が出た。計測区間のALSA PCM状態は984回すべて `RUNNING` で、`XRUN` は0回だった。SELECT＋STARTでFEに戻り、クロック設定の復元を確認した。 test19[^14] · test20[^15] · 上LCD[^16] · 下LCD[^17] · KMSの割り当て[^18] · 終了操作[^19]

## 更新後とSD上のROM

署名付きtest20を適用して再起動した。実機で稼働するAzaharのSHA-256は、計測した配布用バイナリと一致した。再起動後に上下の物理LCDへのタイトル表示、ALSA再生、SELECT＋STARTによるFE復帰を確認した。SDのROMツリーについては、当初の1,667件のパスをすべて確認した。3DSの3本はSHA-256も一致した。一覧の差分は、追加されたポート用の `Roms/ports/yakohyo/runtime.squashfs` 1件で、実機に残した。 署名の検証[^20] · 再起動後の照合[^21] · 表示と操作確認[^22]

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: 通常表示（`output/rgds-3ds-lighting-cost/bedroom-standard.json`）
[^2]: ベクトル（`output/rgds-3ds-lighting-cost/bedroom-vectors-short.json`）
[^3]: メモリ読出し（`output/rgds-3ds-lighting-cost/bedroom-lut-fetch-short.json`）
[^4]: アドレス・読出し・補間（`output/rgds-3ds-lighting-cost/bedroom-lut-full-short.json`）
[^5]: ストレージバッファ（`output/rgds-3ds-lighting-lut/bedroom-lut-storage-buffer.json`）
[^6]: 二つのテーブルの一括読出し（`output/rgds-3ds-lighting-lut/bedroom-lut-distribution-pair.json`）
[^7]: 測定内の通常表示（`output/rgds-3ds-lighting-cache/bedroom-standard.json`）
[^8]: アドレスの再利用（`output/rgds-3ds-lighting-cache/bedroom-lut-persistent.json`）
[^9]: 非負座標の整数化（`output/rgds-3ds-lighting-cache/bedroom-lut-int-address.json`）
[^10]: 基準（`output/rgds-3ds-lighting-ranges/bedroom-standard.json`）
[^11]: 最長区間（`output/rgds-3ds-lighting-ranges/bedroom-lut-constant-run.json`）
[^12]: 非負側を優先（`output/rgds-3ds-lighting-ranges/bedroom-lut-positive-run.json`）
[^13]: 数値照合（`output/rgds-3ds-lighting-final/verify-range.c`）
[^14]: test19（`output/rgds-3ds-tev-final/bedroom-installed.json`）
[^15]: test20（`output/rgds-3ds-lighting-final/bedroom-installed.json`）
[^16]: 上LCD（`output/rgds-3ds-lighting-final/bedroom-installed-before-upper-panel.png`）
[^17]: 下LCD（`output/rgds-3ds-lighting-final/bedroom-installed-before-lower-panel.png`）
[^18]: KMSの割り当て（`output/rgds-3ds-lighting-final/bedroom-installed-before-kms.txt`）
[^19]: 終了操作（`output/rgds-3ds-lighting-final/verify.log`）
[^20]: 署名の検証（`output/rgds-3ds-lighting-final/deploy.log`）
[^21]: 再起動後の照合（`output/rgds-3ds-lighting-final/post-reboot.log`）
[^22]: 表示と操作確認（`output/rgds-3ds-lighting-final/smoke.log`）
