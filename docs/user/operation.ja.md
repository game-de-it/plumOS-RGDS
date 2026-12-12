# 操作と音声

[English](operation.md) · [ガイド目次](README.ja.md)

| 操作 | 機能 |
| --- | --- |
| FEで十字キー、A、B | 十字キーで選択、Aで決定、Bで前の画面に戻ります。 |
| トップ画面でSELECT | 選んだ機種全体のコア設定を開きます。ゲーム単位の変更はゲーム一覧から行います。 |
| FEでSTART | システム設定、ネットワーク、アプリ、再起動、電源断のメニューを開きます。 |
| ゲーム一覧でSELECT | 選択中のゲームのコア設定を開きます。 |
| ゲーム中にRGボタン | 対応エミュレーターでエミュレーターのメニューを開きます。 |
| ゲーム中にSELECT＋START | 対応エミュレーターでゲームを終了します。DraStic 64では短く押し続けます。 |
| 音量ボタン | 本体の音量を変更します。 |
| START＋十字キー左右 | 画面の輝度を変更します。 |
| Rマークの右にあるボタンを短く押す | 下画面のコントロールパネルを開閉します。対応する二画面ゲームのプレイ中にも使えます。 |
| 同じコントロールボタンを長押し | 下画面のバックライトを消します。もう一度押すか、再起動すると点灯します。 |

## PSPのゲーム一覧から起動する

FEの **PSP** でゲームを選ぶと、既定では **PPSSPP 2.0 MaliSX2** で起動します。ゲームごとに変更するには、ゲーム一覧で **SELECT** を押し、**CORES** の行で十字キーの左右を押します。2.0のOpenGL ESと、1.20.4のMaliSX2・OpenGL ESも選べます。選択中の名前が表示幅を超えると、少し待ってから横にスクロールします。 [ゲームとセーブ](storage.ja.md#ppsspp)

## AppsからPPSSPPを開く

FEの **START → Apps** には **PPSSPP 2.0** と **PPSSPP 1.20.4** が別々に並びます。開きたい版を選ぶと、MaliSX2でその版のメインメニューが開きます。ここからPPSSPPの設定を開いたり、PPSSPP内の一覧からゲームを選んだりできます。

## 画面と音声

音量・音声出力・画面の項目は **System Settings** にあります。言語は **System Settings → Language**、テキスト／グラフィック表示は **UI Settings → UI Mode** で切り替えます。ゲーム一覧では **X** でギャラリーに切り替えられます。蓋連動のスリープは **Lid Suspend** で設定します。

**Performance Settings → CPU Governor** で、選んだシステムの設定を変更できます。ゲーム単位で変更するには、一覧の **SELECT** メニューを使います。**Performance** でゲームを起動すると、どのエミュレーターでもCPU、GPU、メモリに本体が許可する最高クロックを要求し、終了時に起動前の設定に戻します。温度によるクロック制限は引き続き有効です。

コントロールパネルはCPU・GPU・メモリの使用率を表示中に2秒ごとに更新します。上画面用・下画面用のバーをタップすると、それぞれの輝度を調整できます。輝度は再起動後も保持されます。

## RetroArchの表示とシェーダー

通常のソフトウェア描画コアでは、バイリニアフィルターがOFFでも、非整数倍率で拡大する軸の画素境界を補間します。整数倍率の軸は最近傍表示です。RetroArchのホットキーを設定した場合も、RGボタン単押しでQuick Menuを開けます。

**起動中のゲームで試す**

1. FEでゲームにカーソルを合わせ、**SELECT → CORES** で名前が **RA:** から始まるコアを選びます。**B** で一覧に戻り、**A** で起動してから **RG** を押します。
2. **Quick Menu → Shaders** を開き、**Video Shaders** をONにします。**Load Preset** が表示されます。
3. **Load Preset** を開き、下表のファイルを選びます。初期位置の `frontend/config/retroarch/shaders/` から **Parent Directory** を3回選ぶと `frontend/` に戻ります。共通プリセットはそこから **share → retroarch → shaders**、Game Gear用は **config → shaders** です。ファイルを選ぶと適用されます。パス数やフィルターを変更した場合は **Apply Changes** を選びます。
4. 同じ描画方式で次回も使うには **Manage Presets → Save Game Preset** を選びます。コア全体に適用する場合は **Save Core Preset** です。同じコアを使う別のシステムにも適用されるため、システム単位で使う場合は下記の `<システムID>.txt` を使います。

以下の2つは、RetroArchのファイルブラウザーに表示される本体内のフォルダです。

- 共通プリセットは `/storage/plumos-rgds/frontend/share/retroarch/shaders/`。
- Game Gear専用プリセットは `/storage/plumos-rgds/frontend/config/shaders/`。ゲーム一覧からRetroArchで起動すると配置されます。

| 効果 | フォルダ | プリセット |
| --- | --- | --- |
| CRT-Pi | 共通 | `crt/crt-pi.slangp` |
| GBAの反射型LCD | 共通 | `gba-native-lcd/gba-reflective-v2.glslp` または `.slangp` 版 |
| ゲームボーイのLCD | 共通 | `mgb-native-lcd/mgb-grain-fade.glslp` または `.slangp` 版 |
| Game GearのLCD | Game Gear専用 | `gamegear-lcd.glslp` または `gamegear-lcd-panel-only.glslp` |

**GLSL（`.glslp`）はOpenGL ES用、Slang（`.slangp`）はVulkan用です。** 開いているゲームの描画方式に合う形式が **Load Preset** に表示されます。例えば、OpenGL ESで起動したゲームでCRT-Piを使う場合は、下記の起動時設定を作ってFEから起動し直します。対応コアではランチャーがMaliSX2 Vulkanを選びます。

**システムごとに起動時に適用する**

SDカードの `PLUMOS` ボリュームで、`Roms` と同じ階層に `Shaders` フォルダを作ります。[対応システム](supported-systems.ja.md)で機種名の下にあるIDを調べ、`Shaders` の中にプレーンテキストで `<システムID>.txt` を作り、プリセットへの相対パスを1行だけ書きます。例えば `Shaders/sfc.txt` に `crt/crt-pi.slangp`、`Shaders/gb.txt` に `mgb-native-lcd/mgb-grain-fade.glslp`、`Shaders/gba.txt` に `gba-native-lcd/gba-reflective-v2.glslp` と書くと、同梱プリセットを読み込みます。設定の反映にはFEからゲームを起動し直します。起動時の指定を解除するには、そのテキストファイルを削除します。

**外部シェーダーを追加する**

配布アーカイブを展開し、プリセットと参照先のシェーダー・画像を、ディレクトリ構成ごと `PLUMOS/Shaders/` へコピーします。例えば `PLUMOS/Shaders/CustomLCD/screen.glslp` と、そのプリセットが参照するファイルを置きます。ゲーム中に試す場合は **Load Preset** から `/storage/user/Shaders/CustomLCD/` を開きます。SFCの起動時に適用する場合は `PLUMOS/Shaders/sfc.txt` に `CustomLCD/screen.glslp` と書きます。フォルダ名とファイル名には半角英数字、ハイフン、アンダースコア、ピリオドを使い、配布物が参照する相対パスを維持します。
