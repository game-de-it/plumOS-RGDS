# RGDSのAzahar SAで30 FPSモードが25 FPSに落ちる場面の対策

## 再現と原因

新しいスロット1からゼルダの水辺を再現した。USB ADBで20秒間、ユーザーの稼働セッションのDRMフリップ完了を読み取ると、上下LCDとも平均25.4 fpsだった。CPUは1.992 GHz、Azaharの主スレッドは1コアの95.6%を使用し、GPU負荷は43%だった。主スレッドの実行位置をサンプリングすると、音声ループの残りを毎DSP周期に読み直すPCM16デコードでCPU時間を消費していた。ライブ計測[^1] · CPUサンプル[^2]

## 修正と同じ場面での計測

既存のPCM16キューを再利用し、再生位置、補間の位相と出力フレームの長さから、そのDSP周期に必要なサンプルを求めてエミュレートされたRAMから読み直す。モノラルとステレオ、不整列のアドレス、複数の補間率と位相を含む12,000件で、全範囲を読み直す処理とPCM出力、消費数、補間後の位相・履歴が一致した。 [Azaharのループ音声対応](https://github.com/azahar-emu/azahar/pull/2454) PCM比較ログ[^3]

MaliSX2 Vulkan、内部解像度1倍、上下の物理LCD、`Game 30 FPS: On` で、新しいスロット1の複製を読み込んだ。更新後のHUDは `LCD 30.0 DRAW 30.0 100%`。音声補完はバッファ不足時に直前のサンプルを再利用した回数を示す。

| バージョン | 計測秒数 | 上LCD FPS | 下LCD FPS | 最長フリップ間隔 (ms) | 音声補完 / 出力フレーム |
|---|---:|---:|---:|---:|---:|
| test30 | 12.0 | 24.970 | 24.974 | 66.65 | 576 / 393,216 |
| test31用45秒検証ビルド | 45.0 | 29.978 | 29.982 | 66.61 | 0 / 1,474,560 |
| 配布するtest31 | 12.0 | 30.022 | 30.027 | 33.36 | 0 / 393,216 |

更新前のDRM計測[^4] · 45秒DRM計測[^5] · 配布用ビルドのDRM計測[^6] · HUDの取得画像[^7]

## 実機反映とセーブデータ

試験用領域で30 FPS有効中のステート保存・ロードを確認し、署名付きtest31をUSB ADBで適用して再起動した。ユーザーのスロット1は前後のSHA-256が一致した。元のSD上のROM 1,740件を確認し、3DSの3本はSHA-256も一致した。実機テスト[^8] · 反映ログ[^9]

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: ライブ計測（`output/rgds-3ds-25fps/player-live.json`）
[^2]: CPUサンプル（`output/rgds-3ds-25fps/player-live-profile.txt`）
[^3]: PCM比較ログ（`output/rgds-3ds-25fps/prefix/equivalence.log`）
[^4]: 更新前のDRM計測（`output/rgds-3ds-25fps/installed-30.json`）
[^5]: 45秒DRM計測（`output/rgds-3ds-25fps/prefix-30-drm.json`）
[^6]: 配布用ビルドのDRM計測（`output/rgds-3ds-25fps/production-30-drm.json`）
[^7]: HUDの取得画像（`output/rgds-3ds-25fps/production-30-end-frame-upper-panel.png`）
[^8]: 実機テスト（`output/rgds-3ds-25fps/prefix.log`）
[^9]: 反映ログ（`output/rgds-3ds-25fps/final/deploy.log`）
