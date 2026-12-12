# RGDS Azahar SAのテクスチャ・照明・色合成の検証

MaliSX2を使うAzahar SAで、日本版『ゼルダの伝説 神々のトライフォース2』のリンクの寝室を測定した。グリの最初のセリフを表示し、内部解像度1倍、400×480合成、CPU 1.992 GHz、GPU 800 MHz、DMC 920 MHzを共通にした。FPSは上下LCDそれぞれの完了したDRMフリップから算出した。 基準値[^1]

## フラグメント処理の切り分け

| 診断条件 | 上LCDのFPS |
|---|---:|
| 通常表示 | 41.9 |
| テクスチャ参照を軽い補間色に置換 | 50.5 |
| ライティングを軽い頂点色に置換 | 57.4 |
| TEV色合成を軽い演算に置換 | 54.0 |

アルファテストが無条件で通る描画を対象に、各処理を個別に簡略化した。TEVの試験では通常の演算が参照する入力を残し、色の計算と8ビット丸めを簡略化した。テクスチャ参照を軽くした条件では、フレームあたりのテクスチャ要求が約66.9万クワッドから約35.8万クワッドに減った。ライティングを軽くした条件では、テクスチャ要求は約63.9万クワッドを保ったまま、フラグメント処理のGPUサイクルが約1,568万から約1,065万に減った。効果は処理間の依存関係を含む。診断時の画像は色や質感が異なる。 テクスチャ[^2] · ライティング[^3] · TEV色合成[^4]

## 描画を保った変更

サンプラーの最小LODと最大LODがともに0の2Dテクスチャは、Vulkanで参照先レベルが0に決まるため、従来の微分とLOD計算を省き、既存のサンプラーとLOD 0で参照する。フォグを適用していないSPIR-Vシェーダーでは、TEVの出力がすでに8ビットの色値に丸められているので、最終出力の再丸めを省く。通常表示でLODの変更は45.0 fps、丸めの変更は43.9 fps、両方を含む試作は47.5 fpsだった。 [LODの仕様](https://docs.vulkan.org/spec/latest/chapters/textures.html#textures-level-of-detail-operation) · LOD単独[^5] · 再丸め単独[^6] · 両方[^7]

ライティング用のテーブルでは、補間係数を求めるために乗算済みの座標と整数変換前のクランプ値を再利用し、符号付きインデックスを8ビットのマスクで折り返す。照明テーブルの内容と参照回数を維持する。方向光のベクトル計算をCPUに移す処理も含む試作は41.9 fpsで、通常表示との差は0.2 fps程度だった。座標を複数のテーブルで共有する方法や、色が黒の鏡面反射項を省く方法も、今回の場面では明確なFPS改善を確認できなかった。採用した照明処理の変更はLUT補間とアドレス計算の簡略化。テストデータで、色の再丸め768ケース、照明用LUTのアドレスと補間係数200万ケースが一致した。 [最適化パッチ](../../scripts/3ds/native-tev.patch) · 方向光を含む試作[^8] · 同じ測定の通常表示[^9] · 数値照合[^10]

## 同じ場面の実機測定

| 配布用実行ファイル | 上LCD | 下LCD |
|---|---:|---:|
| test18 | 41.781 fps | 41.787 fps |
| test19 | 47.446 fps | 47.453 fps |

test19の配布用バイナリを通常の実行パスに一時マウントし、ADBで同じ寝室を20秒計測した。上LCDのFPSは13.6%向上し、60 fpsの79.1%に達した。計測中のGPU負荷の中央値は99%だった。KMSでは上の物理LCDに400×240の寝室とセリフを、下の物理LCDに320×240の地図を割り当てた。計測区間のALSA PCM状態は985回すべて `RUNNING` で、`XRUN` は0回だった。SELECT＋STARTでFEに戻り、クロック設定の復元を確認した。 test18[^11] · test19[^12] · 上LCD[^13] · 下LCD[^14] · KMSの表示領域[^15] · 操作とクロック復元[^16]

## 更新後とSD上のROM

署名付きのtest19を反映し、再起動後のAzaharのSHA-256が寝室を計測したバイナリと一致することを確認した。再起動後は上下の物理LCDへのタイトル表示、ALSA再生、SELECT＋STARTによるFE復帰も確認した。SD上のROMファイル1,667件のパスが更新前後で一致し、3DSの3本はSHA-256も一致した。 署名・再起動・ROM照合[^17] · 再起動後の確認[^18]

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: 基準値（`output/rgds-3ds-tev/bedroom-standard.json`）
[^2]: テクスチャ（`output/rgds-3ds-tev/bedroom-texture-replaced.json`）
[^3]: ライティング（`output/rgds-3ds-tev/bedroom-lighting-bypassed.json`）
[^4]: TEV色合成（`output/rgds-3ds-tev-detail/bedroom-tev-cheap.json`）
[^5]: LOD単独（`output/rgds-3ds-tev/bedroom-const-lod.json`）
[^6]: 再丸め単独（`output/rgds-3ds-tev/bedroom-final-round.json`）
[^7]: 両方（`output/rgds-3ds-tev/bedroom-combined.json`）
[^8]: 方向光を含む試作（`output/rgds-3ds-lighting/bedroom-lighting-constant.json`）
[^9]: 同じ測定の通常表示（`output/rgds-3ds-lighting/bedroom-standard.json`）
[^10]: 数値照合（`output/rgds-3ds-tev/verify-arithmetic.c`）
[^11]: test18（`output/rgds-3ds-final/bedroom-installed.json`）
[^12]: test19（`output/rgds-3ds-tev-final/bedroom-installed.json`）
[^13]: 上LCD（`output/rgds-3ds-tev-final/bedroom-installed-before-upper-panel.png`）
[^14]: 下LCD（`output/rgds-3ds-tev-final/bedroom-installed-before-lower-panel.png`）
[^15]: KMSの表示領域（`output/rgds-3ds-tev-final/bedroom-installed-before-kms.txt`）
[^16]: 操作とクロック復元（`output/rgds-3ds-tev-final/verify.log`）
[^17]: 署名・再起動・ROM照合（`output/rgds-3ds-tev-final/deploy.log`）
[^18]: 再起動後の確認（`output/rgds-3ds-tev-final/smoke.log`）
