# RGDS Azahar SAの共通低画質モード

## 設定と描画

RGメニューの `Low quality` は既定でオフ。SDのAzahar共通ステートディレクトリに `.low-quality` を保存し、ゲームごとの設定には分けない。通常のAzahar SAではRGメニューから復帰した後の描画に反映する。従来のAArch64キャッシュ付き実行経路では設定を保存し、次回起動時に低画質対応の実行経路を選ぶ。 [ランチャー](../../scripts/3ds/plumos-azahar-launch) · [RGメニュー](../../scripts/menu/standalone.c)

VulkanのSPIR-V生成経路では、対応する描画の鏡面反射RGBとスポットライト減衰の参照を省く。拡散光・環境光・距離減衰・Fresnelのアルファ計算は継続する。アルファテストがある描画、影の生成、SPIR-V非対応の描画には通常のシェーダーを使う。画質の選択はシェーダーキャッシュのキーに含める。 [実装](../../scripts/3ds-rgds-new/low-quality.py)

## マリオカート7のADB比較

日本版マリオカート7の同じコースで、スロット20のコピーを各起動で1回読み込む。内部解像度1倍、MaliSX2、上下の物理LCD各60 Hz、同一の試験用バイナリで比較する。ゲーム速度は仮想VBlankが59.8261回/秒で100%。上画面の更新はゲスト側の更新数から求め、PCM補完率とALSAの状態を音声の指標とする。 ADB計測[^1]

| 画質 | 試行 | ゲーム速度 | 上画面のゲーム更新/秒 | 最初の60仮想VBlank | GPU使用率 | PCM補完率 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 通常 | 1 | 74.61% | 43.79 | 24.63 ms/VBlank | 52% | 0.023% |
| 通常 | 2 | 72.21% | 43.02 | 25.48 ms/VBlank | 52% | 0% |
| 低画質 | 1 | 72.99% | 43.50 | 25.01 ms/VBlank | 52% | 0.174% |
| 低画質 | 2 | 74.77% | 43.70 | 24.75 ms/VBlank | 52% | 0% |

低画質は各レース区間で20,480件以上の描画に適用された。ゲーム速度の試行間変動に対して画質設定の差は小さく、速度の改善は確認できなかった。上下とも物理LCDの空白サンプルは0件で、下LCDの画像照合で地図・順位欄の差分は各試行0件だった。ALSA状態は各試行42サンプルすべて `RUNNING` だった。スピーカーの実音は録音していない。 全4試行の集計[^2] · 通常画質の連続画像[^3] · 低画質の連続画像[^4]

RGメニューでオン、オフ、オンと切り替え、エミュレーターがそれぞれの設定を受け取ることを確認した。オンのままFEへ戻り、次の起動の環境にも共通設定が引き継がれた。 メニューの実機画像[^5] · 再起動試験[^6]

試験用の一時マウントを解除してFEをtest37に戻した。元のステート2件と対象ROM2本のSHA-256、SD上のROM1,740件の一覧が試験前後で一致した。 保存データの照合[^7]

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: ADB計測（`output/rgds-3ds-independent/benchmark-low-quality.py`）
[^2]: 全4試行の集計（`output/rgds-3ds-independent/low-quality-kart-v2/summary.json`）
[^3]: 通常画質の連続画像（`output/rgds-3ds-independent/low-quality-kart-v2/normal/repeat/kart-lcd-contact.png`）
[^4]: 低画質の連続画像（`output/rgds-3ds-independent/low-quality-kart-v2/low/repeat/kart-lcd-contact.png`）
[^5]: メニューの実機画像（`output/rgds-3ds-independent/low-quality-kart-v2/menu/quality-menu-low-menu-upper.png`）
[^6]: 再起動試験（`output/rgds-3ds-independent/low-quality-kart-v2/menu/settings.json`）
[^7]: 保存データの照合（`output/rgds-3ds-independent/low-quality-kart-v2/preserved-after.json`）
