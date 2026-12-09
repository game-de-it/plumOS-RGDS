# RGDSでNintendo 3DSを遊ぶ

[English](user/3ds.md) · [利用者向けガイド](user/README.ja.md)

FEのNintendo 3DSに設定されている既定のコアは **Pocket Native** です。SDカードにゲームごとのフォルダを作り、元のROMと変換済みコードを一緒に置けます。

## ゲームを起動する

1. 自分のカートリッジから吸い出した復号済みの `.cci` または `.3ds` と、**そのROMからPocket Native用にAArch64へ変換した** `title.so` を用意します。`title.so` はRGDS上で実行されるコードなので、自分で変換したファイルを使ってください。
2. 起動用SDカードの `PLUMOS` パーティションに、1ゲームにつき1フォルダを作って2ファイルを置きます。

   ```text
   PLUMOS/Roms/3ds/
   └── ゲーム名/
       ├── ゲーム.cci
       └── title.so
   ```

3. FEで **Nintendo 3DS → ゲーム名のフォルダ** を開き、一覧に表示されたROMを選んで **A** を押します。`SA: POCKET-NATIVE` は同じフォルダの `title.so` を読み込みます。

配布IMGでは、ROMと同じフォルダに置いた `title.so` をPocket Nativeで使います。対応する `title.so` がない通常のROMは単体版Azaharで起動します。コア選択でAzaharを指定した場合も、一覧からROMを選んで起動します。

## 既定のコアを確認する

FEのトップ画面で **Nintendo 3DS** にカーソルを合わせ、**SELECT** を押します。`CORE SETTINGS` の `CORES` に `SA: POCKET-NATIVE`、`DEFAULT` に `PLUMOS DEFAULT` と表示されます。**B** でトップ画面に戻ります。

## Pocket Nativeの操作

| 操作 | 本体で使うボタン・画面 |
| --- | --- |
| ゲームを操作する | 十字キー、スティック、A/B/X/Y、L/Rなど |
| ゲームのタッチ操作 | 下の液晶をタップ |
| Pocket Nativeのメニューを開く | RGボタンを1回押す |
| フレームレートを表示する | Pocket Nativeメニューの `Display` で `Show fps` をオン |
| ゲームを終了して一覧へ戻る | SELECTを押しながらSTARTを押す |

内部解像度は1倍で、3DSの上画面と下画面をRGDSの対応する液晶に表示します。上下の物理液晶は60 Hzで動作します。

## セーブとシェーダーキャッシュ

ゲームの進行はゲーム内のセーブで保存します。Pocket Nativeのセーブは `PLUMOS/Saves/pocket-native/<タイトルID>/user/` にあり、Azaharのセーブとは保存先が別です。

初めて通るコースや初めて表示する効果でシェーダーが作られると、一時的に画面や音が引っかかることがあります。生成済みのキャッシュは `PLUMOS/Saves/pocket-native/cache-g29p1/` に保存され、終了後や本体の再起動後にも使われます。

別端末で同じゲームをプレイして作成した `shaders.txt` と `shaders.txt.vertex/` を、ROMと同じフォルダに置けます。

```text
PLUMOS/Roms/3ds/ゲーム名/
├── ゲーム.cci
├── title.so
├── shaders.txt
└── shaders.txt.vertex/
    └── … .pica
```

Pocket Nativeでゲームを起動すると、同じ形式のシェーダー記録を `Saves/pocket-native/<タイトルID>/` の既存の記録に追加し、RGDSのドライバーで起動時に準備します。生成した `.bin` は `Saves/pocket-native/cache-g29p1/` に保存します。`Roms` と `Saves` はどちらもSDカードの `PLUMOS` パーティションを使用します。

変換ツールが `vertex/vertex.txt` と関連データを生成した場合は、`vertex/` フォルダもROMと同じ場所に置けます。Pocket Nativeはこのデータを使って頂点シェーダーを事前準備します。
