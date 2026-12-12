# RGDS Azahar SAのテクスチャ参照とTEV色合成

MaliSX2を使うAzahar SAで、日本版『ゼルダの伝説 神々のトライフォース2』のリンクの寝室をADBで測定した。グリの最初のセリフを表示した状態で、内部解像度1倍、CPU 1.992 GHz、GPU 800 MHz、DMC 920 MHzを共通にした。FPSは上下の物理LCDで完了したDRMフリップから求めた。

## 残っている負荷の比較

| 診断条件 | 上LCD |
|---|---:|
| 通常処理 | 48.84 fps |
| TEVに入るテクスチャ参照を簡略化 | 52.87 fps |
| TEV色合成を簡略化 | 59.88 fps |
| TEVの8ビット丸めを省略 | 58.79 fps |
| 通常処理に戻した測定 | 48.62 fps |

アルファテストを無条件で通る描画を対象にした。テクスチャの試験はTEVに渡すサンプルを軽い頂点色に置換した。TEV色合成を簡略化する試験は、通常の合成演算で使う各入力を保持し、合成と丸めを軽い演算に置換した。すべての試験で照明テーブルの処理はtest20と同じ。診断では色の見え方が変わる。テクスチャ要求の推定値は、通常処理で約66.8万クワッド/フレーム、テクスチャを置換した試験で約39.3万、TEV色合成を簡略化した試験で約66.9万だった。 基準[^1] · テクスチャ参照[^2] · TEV色合成[^3] · TEV丸め[^4] · Mali GPUカウンター[^5]

再試験では、法線マップなど照明に使うテクスチャ参照も含めて簡略化すると54.87 fpsだった。同じ再試験でTEV色合成の簡略化は58.96 fps、通常処理は48.62 fpsだった。 通常処理[^6] · 全テクスチャ参照の簡略化[^7] · TEV色合成の再試験[^8]

## 描画を保つTEVの変更

各TEVステージは、色を0〜1に制限し、8ビットに丸め、設定倍率を適用してから改めて範囲を制限していた。倍率が1・2・4のいずれかであることを利用し、範囲制限を出力側の一度にまとめ、倍率と8ビット値を正規化する乗算もまとめた。RGBとアルファはそれぞれの倍率で処理する。8ビットに丸め済みの頂点色や前段出力を反転なしで置換するステージでは、丸め済みの値を直接利用する。丸め境界、倍率、既存の8ビット値について950,688ケースを照合し、数値が一致した。 [丸め演算の仕様](https://registry.khronos.org/SPIR-V/specs/unified1/GLSL.std.450.html) · 数値照合[^9]

範囲制限をまとめた試作は51.05 fpsで、丸め済みの置換値を再利用する処理を合わせると52.46 fpsだった。通常のテクスチャサンプルをシェーダー内で再利用する試作は48.85 fpsだった。 範囲制限[^10] · 丸め済み値の再利用も適用[^11] · テクスチャサンプルの再利用[^12]

採用したのは、範囲制限をまとめたうえでRGBAを一つのベクトルとして丸め、TEVが読む定数色の4成分がそれぞれ0または255の場合に、対応する0または1の定数をシェーダーへ埋め込む組み合わせ。各チャネルの合成演算、倍率と丸めの順序は従来どおり。RGBAの丸めをまとめる処理は51.30 fps、定数の埋め込みだけでは53.12 fps、両方を組み合わせると55.63 fpsだった。test20と配布用ビルドの照明ルーチンのソースを比較し、一致することをビルド時に確認した。 RGBAの丸め[^13] · 定数の埋め込み[^14] · 組み合わせ[^15] · [TEVの差分](../../scripts/3ds/native-tev-stage.patch) · 配布用ビルド[^16]

## 配布用バイナリのADB実測

| 配布用実行ファイル | 上LCD | 下LCD |
|---|---:|---:|
| test20の既存測定 | 48.686 fps | 48.744 fps |
| test21の1回目 | 55.742 fps | 55.753 fps |
| test21の2回目 | 55.691 fps | 55.703 fps |
| test21の2回の平均 | 55.717 fps | 55.728 fps |

配布用バイナリをAzaharの実行パスに一時マウントして、同じ寝室を20秒ずつ2回測った。上LCDの平均はtest20から約7.03 fps、14.4%向上し、60 fpsの約92.9%に達した。内部解像度1倍で、上の物理LCDには400×240の寝室とセリフ、下には320×240の地図を表示した。ALSA PCMは測定ごとに984回すべて `RUNNING` だった。SELECT＋STARTでFEに戻り、クロック設定の復元を確認した。 test20[^17] · test21の1回目[^18] · 2回目[^19] · 上LCD[^20] · 下LCD[^21] · KMSの割り当て[^22] · 終了操作[^23]

## 更新後とSD上のROM

署名付きtest21を適用して再起動した。実機のAzaharのSHA-256は、寝室を測定した配布用バイナリと一致した。再起動後にも上下の物理LCDへのタイトル表示、ALSA再生、SELECT＋STARTによるFE復帰を確認した。SD上のROMディレクトリにあった1,740件のパスはすべて残り、3DSの3本はSHA-256も一致した。 署名・再起動・ROM照合[^24] · 再起動後の表示と操作[^25]

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: 基準（`output/rgds-3ds-color-balance/bedroom-standard.json`）
[^2]: テクスチャ参照（`output/rgds-3ds-color-balance/bedroom-textures-short.json`）
[^3]: TEV色合成（`output/rgds-3ds-color-balance/bedroom-tev-short.json`）
[^4]: TEV丸め（`output/rgds-3ds-color-balance/bedroom-tev-round-short.json`）
[^5]: Mali GPUカウンター（`output/rgds-3ds-color-balance/bedroom-tev-short-hwcnt.csv`）
[^6]: 通常処理（`output/rgds-3ds-color-variants/bedroom-standard.json`）
[^7]: 全テクスチャ参照の簡略化（`output/rgds-3ds-color-variants/bedroom-all-textures-short.json`）
[^8]: TEV色合成の再試験（`output/rgds-3ds-color-variants/bedroom-tev-short.json`）
[^9]: 数値照合（`output/rgds-3ds-color-final/test-tev-stage.c`）
[^10]: 範囲制限（`output/rgds-3ds-color-balance/bedroom-tev-one-clamp.json`）
[^11]: 丸め済み値の再利用も適用（`output/rgds-3ds-color-balance/bedroom-tev-one-clamp-replace.json`）
[^12]: テクスチャサンプルの再利用（`output/rgds-3ds-color-balance/bedroom-texture-reuse.json`）
[^13]: RGBAの丸め（`output/rgds-3ds-color-variants/bedroom-rgba-round.json`）
[^14]: 定数の埋め込み（`output/rgds-3ds-color-variants/bedroom-tev-literal.json`）
[^15]: 組み合わせ（`output/rgds-3ds-color-variants/bedroom-rgba-and-literal.json`）
[^16]: 配布用ビルド（`output/rgds-3ds-color-final/build.log`）
[^17]: test20（`output/rgds-3ds-lighting-final/bedroom-installed.json`）
[^18]: test21の1回目（`output/rgds-3ds-color-final/bedroom-installed.json`）
[^19]: 2回目（`output/rgds-3ds-color-final/bedroom-repeat.json`）
[^20]: 上LCD（`output/rgds-3ds-color-final/bedroom-installed-before-upper-panel.png`）
[^21]: 下LCD（`output/rgds-3ds-color-final/bedroom-installed-before-lower-panel.png`）
[^22]: KMSの割り当て（`output/rgds-3ds-color-final/bedroom-installed-before-kms.txt`）
[^23]: 終了操作（`output/rgds-3ds-color-final/verify.log`）
[^24]: 署名・再起動・ROM照合（`output/rgds-3ds-color-final/deploy.log`）
[^25]: 再起動後の表示と操作（`output/rgds-3ds-color-final/smoke.log`）
