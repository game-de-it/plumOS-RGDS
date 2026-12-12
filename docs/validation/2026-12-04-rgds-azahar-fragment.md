# RGDS Azahar SAのフラグメント処理最適化

MaliSX2を使うAzahar SAで、日本版『ゼルダの伝説 神々のトライフォース2』のリンクの寝室を測定した。グリの最初のセリフを表示し、内部解像度1倍、400×480合成、CPU 1.992 GHz、GPU 800 MHz、DMC 920 MHzを共通にした。FPSは上下の物理LCDのDRMフリップ完了で数えた。 標準時の計測[^1]

## 処理の切り分け

| 診断条件 | 上LCDのFPS |
|---|---:|
| 標準 | 33.2 |
| 主なフラグメントシェーダーを簡略化 | 59.7 |
| 固定機能の深度テストと深度書き込みを省略 | 33.3 |
| 固定機能のブレンドをソース色のコピーに変更 | 33.5 |
| レンダーパス終了時の色添付の内容を `DONT_CARE` に変更 | 33.2 |

シェーダー簡略化では、通常のアルファ合否を変えないよう、アルファテストが常に通る描画だけを軽い色計算に置き換えた。頂点処理、描画範囲、深度出力と添付画像を保持した。深度の省略は描画対象になるピクセル数も変えうる。`DONT_CARE` はレンダーパス終了時の色添付の保存をVulkan実装の判断に任せる。これらの条件では画像の一部が変化するため、FPSは切り分けに使用した。 シェーダー[^2] · 深度[^3] · ブレンド[^4] · 色添付[^5] · [Vulkanの添付画像仕様](https://docs.vulkan.org/spec/latest/chapters/renderpass.html)

## 表示を保った最適化

| 変更 | 上LCD / 下LCDのFPS |
|---|---:|
| 標準 | 33.18 / 33.18 |
| PICAの包含シザー矩形をVulkan固定機能へ移動 | 38.98 / 38.98 |
| 不要または同値のフラグメント深度出力を省略 | 35.04 / 35.00 |
| 両方を適用 | 41.59 / 41.60 |

シェーダーの矩形範囲判定を、描画領域と交差させたVulkanシザー矩形に置き換えた。深度比較と書き込みに値が必要な描画は、PICA Zバッファの変換が恒等になる場合だけラスタライザーの深度をそのまま使う。範囲判定の除外モード、シャドウ描画、変換を要する深度では既存の処理経路を通る。 [最適化パッチ](../../scripts/3ds/native-fragment.patch) · シザー矩形単独[^6] · 深度出力単独[^7] · 両方適用[^8]

Arm libGPUCountersで取得したGPUカウンターをゲストフレーム数で正規化したところ、GPU命令数の概算は約1,650万件/フレームから約1,330万件/フレームに減った。早期深度・ステンシルテストを使うクワッドは約0から約11.5万/フレームに増え、タイルの書き出しは約18万ビート/フレームで同程度だった。 変更前のGPUカウンター[^9] · 変更後のGPUカウンター[^10]

レベル0に固定され、拡大・縮小のフィルター条件が同じテクスチャのLOD計算を省く案も比較した。主要な最適化と組み合わせた際は41.76 fpsから41.70 fpsとなり、この案の採用は見送った。 追加案なし[^11] · 追加案あり[^12]

## test18の配布用バイナリ

診断用の切り替えを削除した配布用バイナリを実機のAzahar実行パスに一時マウントし、MaliSX2と通常のALSA設定で同じ場面を20秒計測した。上LCDは41.781 fps、下LCDは41.787 fpsだった。上の物理LCDは寝室とセリフ、下の物理LCDは地図を表示した。PCMの985サンプルすべてが `RUNNING` で、`XRUN` は0だった。SELECT＋STARTでFEに戻り、クロック範囲とガバナーの復元を確認した。 実測値[^13] · 上LCD[^14] · 下LCD[^15] · KMSの表示領域[^16] · 操作とクロック復元[^17]

初回の配布ビルドでは、GNU patchの自動反転判定により最適化の適用を飛ばしていた。パッチの向きを固定し、再適用時に内容が変化しないことと、コンパイル後に変更済みシェーダー経路のシンボルが存在することを確認してtest18を作成した。 test18のビルド[^18] · バイナリのシンボル[^19]

署名付きtest18で再起動し、インストール後のAzaharのSHA-256が寝室を計測したバイナリと一致することを確認した。再起動後も上下の物理LCDへのタイトル表示、ALSA再生、SELECT＋STARTによるFE復帰を確認した。SD上の1,667 ROMパスが更新前後で一致し、3DSの3本のSHA-256も一致した。 署名・起動・ROM照合[^20] · 再起動後の確認[^21]

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: 標準時の計測（`output/rgds-3ds-fast/bedroom-standard-return.json`）
[^2]: シェーダー（`output/rgds-3ds-fast/bedroom-shader-cheap.json`）
[^3]: 深度（`output/rgds-3ds-fast/bedroom-depth-disabled.json`）
[^4]: ブレンド（`output/rgds-3ds-fast/bedroom-blend-copy.json`）
[^5]: 色添付（`output/rgds-3ds-fast/bedroom-color-store-discard.json`）
[^6]: シザー矩形単独（`output/rgds-3ds-fast/bedroom-fixed-scissor.json`）
[^7]: 深度出力単独（`output/rgds-3ds-fast/bedroom-fixed-depth.json`）
[^8]: 両方適用（`output/rgds-3ds-fast/bedroom-optimized.json`）
[^9]: 変更前のGPUカウンター（`output/rgds-3ds-fast/bedroom-standard-return-hwcnt.csv`）
[^10]: 変更後のGPUカウンター（`output/rgds-3ds-fast/bedroom-optimized-hwcnt.csv`）
[^11]: 追加案なし（`output/rgds-3ds-texture/bedroom-optimized.json`）
[^12]: 追加案あり（`output/rgds-3ds-texture/bedroom-combined-lod-zero.json`）
[^13]: 実測値（`output/rgds-3ds-final/bedroom-installed.json`）
[^14]: 上LCD（`output/rgds-3ds-final/bedroom-installed-before-upper-panel.png`）
[^15]: 下LCD（`output/rgds-3ds-final/bedroom-installed-before-lower-panel.png`）
[^16]: KMSの表示領域（`output/rgds-3ds-final/bedroom-installed-before-kms.txt`）
[^17]: 操作とクロック復元（`output/rgds-3ds-final/verify.log`）
[^18]: test18のビルド（`output/rgds-3ds-final/build.log`）
[^19]: バイナリのシンボル（`output/rgds-3ds-final/verified-symbols.txt`）
[^20]: 署名・起動・ROM照合（`output/rgds-3ds-final/deploy.log`）
[^21]: 再起動後の確認（`output/rgds-3ds-final/smoke.log`）
