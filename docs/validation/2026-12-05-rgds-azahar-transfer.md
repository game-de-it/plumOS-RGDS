# RGDS Azahar SAの描画演算とメモリ転送

日本版『ゼルダの伝説 神々のトライフォース2』のリンクの寝室で、グリの最初のセリフを表示した状態をADBで計測した。内部解像度は1倍。CPUは1.992 GHz、GPUは800 MHz、DMCは920 MHz。上下の物理LCDにそれぞれ割り当てたDRMフリップ完了頻度からFPSを算出した。GPUカウンターはフリップ数で正規化した中央値を示す。Azaharのソースで定義されている3DS側の基準更新頻度は59.831 Hz。 [Azaharのタイミング定義](https://raw.githubusercontent.com/azahar-emu/azahar/b354888d38e94d3d0df487ffa8be5759b1741ff4/src/core/core_timing.h#L29-L37)

## GPUの描画演算とメモリ転送

| 診断 | 上LCD | 下LCD | フラグメントサイクル | L2読み出し | L2書き込み | L2読み出し待ち | L2書き込み待ち |
|---|---:|---:|---:|---:|---:|---:|---:|
| test25相当 | 58.911 fps | 58.853 fps | 10.124 M | 605.8 k | 311.5 k | 155.7 k | 413.1 k |
| TEVの上下限を両方適用 | 57.543 fps | 57.551 fps | 10.413 M | 603.1 k | 309.6 k | 155.9 k | 409.5 k |
| 表示コピーを2回実行 | 52.706 fps | 52.714 fps | 10.055 M | 649.0 k | 357.8 k | 164.0 k | 452.1 k |
| 通常の処理に戻して再測定 | 58.912 fps | 58.921 fps | 10.112 M | 603.6 k | 311.7 k | 155.4 k | 416.6 k |

上下限処理を増やした診断では、フラグメントサイクルが2.9%増えた。表示コピーを増やした診断では同サイクルが同程度で、L2読み出しが7.1%、書き込みが14.8%増えた。表示コピー試験には2回の書き込みの順序を保証する同期も含む。負荷の増やし方が異なるため、このFPS差から実行時間の内訳は算出できない。 診断の実測ログ[^1] · 通常時のカウンター[^2] · 演算追加のカウンター[^3] · コピー追加のカウンター[^4]

## 転送を減らす試作

| 同一起動・同一シェーダーキャッシュでの条件 | 上LCD | 下LCD |
|---|---:|---:|
| test25相当・3回平均 | 58.516 fps | 58.496 fps |
| コピー範囲を絞り、転送後の同期を限定・2回平均 | 59.087 fps | 59.053 fps |
| 転送元の可視性をセマフォで保証 | 58.462 fps | 58.471 fps |
| 転送前後の同期を限定 | 58.961 fps | 58.969 fps |
| コピー範囲を絞り、転送前後の同期を限定 | 59.461 fps | 59.387 fps |

上LCDの400×240と下LCDの320×240を1回のコピーコマンドで転送すると、1フレームのコピーは192,000画素から172,800画素に減る。転送元の可視性はレンダリング完了シグナルで保証し、スワップチェーン画像の遷移は画像取得セマフォが待機する転送ステージで行った。表示要求は描画完了用セマフォを待ち、WSIがシグナル前の書き込みを表示エンジンから参照できるようにする。配布形式の試作でもフラグメントシェーダーの生成ソースは、test25の丸めとtest20の照明を含めてバイト単位で一致した。 同一起動の比較ログ[^5] · 転送経路の差分[^6] · ビルド時の照合[^7] · [Vulkan WSIの同期仕様](https://docs.vulkan.org/spec/latest/chapters/VK_KHR_surface/wsi.html)

Vulkanの表示用画像へ直接描く試作では、コピーと中間表示画像を省き、従来の上下LCDの参照領域に直接描画した。同期的に表示要求を送る版はGPU使用率中央値が86〜87%に下がった一方、ホストの表示処理が約0.11 msから0.76〜0.77 msになった。表示FPSの2回平均は上・下の順に 57.676 fps、57.651 fps。 直接描画のADB実測[^8]

表示要求をVulkanワーカーへ渡す試作ではホストの表示処理が0.116 msになった。上下の表示FPSの2回平均は57.710 fps、57.752 fpsだった。 非同期の直接描画のADB実測[^9]

## MaliSX2側の検証

| 条件 | 上LCD | 下LCD |
|---|---:|---:|
| MaliSX2 0.6.2 ARM Linux | 58.510 fps | 58.519 fps |
| 0.6.1でAFBCを無効化 | 58.709 fps | 58.652 fps |
| 0.6.1で通常の色画像をAFBC圧縮可能にする | 58.110 fps | 58.119 fps |
| 0.6.1でAFBCを無効化し、コピー範囲と転送後の同期を限定 | 59.129 fps | 59.137 fps |

公式0.6.2のARM Linux版はtest25が使用する0.6.1と同じMesaリビジョンを使う。公式リリースに記載されたPGOはAndroid向け。Mali-G52の可変フォーマットやストレージ用途がAFBCを制限するため、それらを外せる通常の色画像を選ぶ試作を測った。L2読み出しは減ったが、この場面のFPSは低下した。 [MaliSX2 0.6.2リリースノート](https://github.com/bmdhacks/malisx2/releases/tag/v0.6.2) · [MaliSX2の画像配置実装](https://github.com/bmdhacks/armsx2-turnip/blob/b5f8787e44083b4840f605b595e79fcf61077175/src/panfrost/vulkan/panvk_image.c) · 0.6.2のADB実測[^10] · 色バッファの比較[^11]

## 配布形式の試作を再計測

| 実行ファイル・各20秒を2回 | 上LCD | 下LCD |
|---|---:|---:|
| test25（配布版） | 58.919 fps | 58.929 fps |
| コピー範囲と転送後の同期を限定 | 58.445 fps | 58.430 fps |
| コピー範囲と転送前後の同期を限定 | 59.219 fps | 59.203 fps |

従来のtest25実測[^12] · 転送後の同期のみ調整した試作[^13] · 転送前後の同期を調整した試作[^14] · 上LCDのキャプチャ[^15] · 下LCDのキャプチャ[^16] · 物理LCDの割り当て[^17]

## 採用したtest26の実測

| 配布用実行ファイル | 上LCD | 下LCD |
|---|---:|---:|
| test25の2回平均 | 58.919 fps | 58.929 fps |
| test26の1回目 | 59.594 fps | 59.553 fps |
| test26の2回目 | 58.844 fps | 58.854 fps |
| test26の2回平均 | 59.219 fps | 59.203 fps |

実機には上下LCDが読む領域だけを転送し、転送前後の同期を限定する版を採用した。同じ寝室の20秒の計測を2回平均すると、上LCDはtest25より0.30 fps向上し、60 fpsの98.7%に達した。内部解像度1倍で、上の物理LCDには400×240の寝室とセリフ、下には320×240の地図を表示した。ALSA PCMは各回984サンプルすべて `RUNNING` だった。Azaharの音声バッファでも2回合わせて1,310,720音声フレーム中、直前の音声で補ったフレームは0だった。 1回目[^18] · 2回目[^19] · 上LCD[^20] · 下LCD[^21] · KMSの割り当て[^22]

## 更新後とSD上のROM

署名付きtest26を実機に適用し、再起動後のAzahar実行ファイルが測定したバイナリと同じSHA-256であることを確認した。上下の物理LCDへのタイトル表示、ALSA再生、SELECT＋STARTでのFE復帰も確認した。SD上のROMディレクトリにあった1,740件のパスはすべて残り、3DSの3本はSHA-256も一致した。 署名・再起動・ROM照合[^23] · 再起動後の起動と操作[^24]

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: 診断の実測ログ（`output/rgds-3ds-test26/sweep.log`）
[^2]: 通常時のカウンター（`output/rgds-3ds-test26/bedroom-standard-hwcnt.csv`）
[^3]: 演算追加のカウンター（`output/rgds-3ds-test26/bedroom-arith-full-clamp-hwcnt.csv`）
[^4]: コピー追加のカウンター（`output/rgds-3ds-test26/bedroom-two-copies-hwcnt.csv`）
[^5]: 同一起動の比較ログ（`output/rgds-3ds-test26/paired.log`）
[^6]: 転送経路の差分（`output/rgds-3ds-test26-copy/present.diff`）
[^7]: ビルド時の照合（`output/rgds-3ds-test26-copy/build.log`）
[^8]: 直接描画のADB実測（`output/rgds-3ds-test26/direct-measure.log`）
[^9]: 非同期の直接描画のADB実測（`output/rgds-3ds-test26/direct-async-measure.log`）
[^10]: 0.6.2のADB実測（`output/rgds-3ds-test26/driver.log`）
[^11]: 色バッファの比較（`output/rgds-3ds-test26/afbc-measure.log`）
[^12]: 従来のtest25実測（`output/rgds-3ds-tev25-final/verify.log`）
[^13]: 転送後の同期のみ調整した試作（`output/rgds-3ds-test26-final/verify.log`）
[^14]: 転送前後の同期を調整した試作（`output/rgds-3ds-test26-copy/verify.log`）
[^15]: 上LCDのキャプチャ（`output/rgds-3ds-test26-copy/bedroom-installed-before-upper-panel.png`）
[^16]: 下LCDのキャプチャ（`output/rgds-3ds-test26-copy/bedroom-installed-before-lower-panel.png`）
[^17]: 物理LCDの割り当て（`output/rgds-3ds-test26-copy/bedroom-installed-before-kms.txt`）
[^18]: 1回目（`output/rgds-3ds-test26-copy/bedroom-installed.json`）
[^19]: 2回目（`output/rgds-3ds-test26-copy/bedroom-repeat.json`）
[^20]: 上LCD（`output/rgds-3ds-test26-copy/bedroom-installed-before-upper-panel.png`）
[^21]: 下LCD（`output/rgds-3ds-test26-copy/bedroom-installed-before-lower-panel.png`）
[^22]: KMSの割り当て（`output/rgds-3ds-test26-copy/bedroom-installed-before-kms.txt`）
[^23]: 署名・再起動・ROM照合（`output/rgds-3ds-test26-copy/deploy.log`）
[^24]: 再起動後の起動と操作（`output/rgds-3ds-test26-copy/smoke.log`）
