# RGDS Azahar単体版の実機検証

Azahar 2127.1の単体実行ファイルに、RGDSのevdev入力、SDL2のALSA出力、MaliSX2の `VK_KHR_display` を接続した。実機のプロセスマッピングで `libvulkan_malisx2.so` を確認した。KMSではDSI-1のプレーンを3DSの上画面、DSI-2のプレーンを下画面へ割り当てた。描画先を400×480に絞り、パネル向けバッファには中央の該当領域だけをコピーする。 エミュレーターのログ[^1] · KMS状態[^2]

## 同じ場面での比較

日本版『ゼルダの伝説 神々のトライフォース2』の同一イメージを使用した。両版とも内部解像度1倍、AArch64 CPU JIT、ハードウェアシェーダー、CPU 1.992 GHz、GPU 800 MHz、メモリコントローラー920 MHzで測定した。各場面の計測時間は20秒。FPSは上LCDへのDRMフリップ完了から算出し、ALSAのXRUNは約20 ms間隔のサンプル数を記載した。

| 場面 | RetroArch版のFPS | SA版のFPS | RetroArch版のXRUNサンプル | SA版のXRUNサンプル |
|---|---:|---:|---:|---:|
| ファイル選択 | 31.2 | 30.2 | 43 | 0 |
| リンクの寝室の同一セリフ | 36.0 | 33.3 | 14 | 0 |

SA版では両区間ともALSAストリームの再開や、エミュレーター内部で旧サンプルを保持して出力する補完が発生しなかった。SA版はSDL2のALSA経路とAzaharのタイムストレッチを使用する。測定はデジタル出力経路とバッファの観測で行った。 RetroArch版のファイル選択[^3] · SA版のファイル選択[^4] · RetroArch版の寝室[^5] · SA版の寝室[^6]

SA版はパネル用全面を描く試作から、400×480のコピーを使う構成に変更した。ファイル選択は28.7から30.2 fps、寝室は31.9から33.3 fpsへ上がった。 変更前のファイル選択[^7] · 変更前の寝室[^8]

## 実機操作

SA版で物理下LCDのタッチ入力経路へイベントを入力し、新規ファイルの選択と確認画面への遷移を確認した。RGボタンでメニューが開き、再開できた。SELECT＋STARTでFEへ戻ると、CPU、GPU、メモリコントローラーのガバナーはそれぞれ `schedutil`、`simple_ondemand`、`dmc_ondemand` に戻った。 タッチで選択した下LCDの内容[^9] · SA版のRGメニュー[^10]

## test16の反映

署名付きruntimeをUSB ADBで更新し、再起動後のFEでNintendo 3DSのコアを `SA: AZAHAR` に切り替えてゼルダを起動した。MaliSX2のロード、上下LCDの出力、最高クロック設定の適用、SELECT＋STARTでの終了とガバナーの復元を本番ランチャーでも確認した。SD上の1,667 ROMパスは更新前後で一致し、3DSの3本はSHA-256も一致した。 コア選択画面[^11] · 実機起動ログ[^12] · 終了時のログ[^13] · 更新検証ログ[^14]

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: エミュレーターのログ（`output/rgds-3ds-native/sa-compact-engine.log`）
[^2]: KMS状態（`output/rgds-3ds-native/sa-compact-bedroom-before-kms.txt`）
[^3]: RetroArch版のファイル選択（`output/rgds-3ds-native/ra-file-select.json`）
[^4]: SA版のファイル選択（`output/rgds-3ds-native/sa-compact-file-select.json`）
[^5]: RetroArch版の寝室（`output/rgds-3ds-native/ra-bedroom.json`）
[^6]: SA版の寝室（`output/rgds-3ds-native/sa-compact-bedroom.json`）
[^7]: 変更前のファイル選択（`output/rgds-3ds-native/sa-file-select.json`）
[^8]: 変更前の寝室（`output/rgds-3ds-native/sa-bedroom.json`）
[^9]: タッチで選択した下LCDの内容（`output/rgds-3ds-native/sa-compact-touch-first-file-lower-panel.png`）
[^10]: SA版のRGメニュー（`output/rgds-3ds-native/sa-quick-menu-upper.png`）
[^11]: コア選択画面（`output/rgds-3ds-native/test16-sa-selected-upper.png`）
[^12]: 実機起動ログ（`output/rgds-3ds-native/fe-test16-launch.log`）
[^13]: 終了時のログ（`output/rgds-3ds-native/fe-test16-exit.log`）
[^14]: 更新検証ログ（`output/rgds-3ds-native/deploy-test16.log`）
