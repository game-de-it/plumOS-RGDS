# RGDSでNintendo 3DSを遊ぶ

[English](user/3ds.md) · [利用者向けガイド](user/README.ja.md)

FEのNintendo 3DSに設定されている既定のコアは **Pocket Native** です。SDカードにゲームごとのフォルダを作り、元のROMと変換済みコードを一緒に置けます。

## Pocket Native用の `title.so` を作る

`title.so` はゲームのプログラムをRGDSのCPU向けに変換したファイルです。**ゲームごとにPCで一度だけ作ります。** 元のROMは起動時にも使います。作成済みの方は[SDカードへの配置と起動](#sdカードへの配置と起動)に進んでください。

自分のカートリッジから吸い出した**復号済みの `.cci` または `.3ds`** を、PC上のゲーム専用フォルダに入れてください。地域やバージョンが異なるROMには同じ `title.so` を使い回さず、実際に遊ぶROMから作ります。RGDSはこのファイルを実行するため、自分で作ったものを使い、ROMと変換結果は公開しないでください。

[Windowsで作る](#windowsで作る) · [Macで作る](#macで作る)

### Windowsで作る

1. [Pocket Native v0.6.6の配布ページ](https://github.com/whovian64/pocket-native/releases/tag/v0.6.6)の **Assets** から `pocket-native-kit.exe` をダウンロードして起動します。初回は変換ツールのダウンロードにインターネット接続が必要です。
2. **Add games…** でROMを1本選びます。ウィンドウにドラッグ＆ドロップしても追加できます。復号済みのROMでは **Console keys** は空欄で構いません。
3. **Build into** で出力先を確認します。初めての方は **Change…** で空のフォルダを選ぶと、変換結果を見つけやすくなります。
4. **Build games only** にチェックを入れ、**Build 1 game** を押します。**Precache shaders** は任意です。
5. 完了したら **Open the build folder** を押し、開いたフォルダから次の順にたどります。

   ```text
   Pocket Native\pocket-native\games\<16桁のタイトルID>\title.so
   ```

6. その `title.so` を元のROMと同じフォルダにコピーします。plumOSにはPocket Native本体が入っているため、Kitが作ったフォルダ全体をSDカードへコピーする必要はありません。

変換が完了しない場合は、**Build into** で指定したフォルダの `pocket-native-kit-log.txt` を確認してください。[Kitの使い方とトラブル対処（英語）](https://github.com/whovian64/pocket-native/blob/v0.6.6/START_HERE.md)も参照できます。

### Macで作る

Macでは[Docker Desktop for Mac](https://docs.docker.com/desktop/setup/install/mac-install/)を使い、LinuxのAArch64向けに変換します。以下はAppleシリコン搭載Macでの手順です。ROMのほかに変換環境と一時ファイル用に数GBの空き容量を確保してください。

1. Docker Desktopをインストールし、起動が完了するまで待ちます。
2. [build-title-macos.sh](../scripts/3ds/build-title-macos.sh) を開き、GitHubの **Download raw file** で「ダウンロード」フォルダに保存します。
3. 「ターミナル」を開き、次のコマンドを入力します。例では「ダウンロード」の `MyGame` フォルダに `Game.cci` を置いています。

   ```bash
   bash "$HOME/Downloads/build-title-macos.sh" "$HOME/Downloads/MyGame/Game.cci"
   ```

   実際のパスを入力するには、`bash "$HOME/Downloads/build-title-macos.sh"` の後ろに半角スペースを入れ、FinderからROMをターミナルへドラッグしてReturnを押します。

4. 初回はインターネットから変換環境とPocket Native v0.6.6のソースを取得します。変換中はネットワークを切ったコンテナでROMを読み取り専用で開きます。`compiled … of …` は変換の進み具合です。
5. `Machine:` の右に `AArch64` が表示され、最後に `Created:` が出たら、元のROMと同じフォルダに `title.so` ができています。

同じフォルダに `title.so` がある場合は、上書きを防ぐため `Already exists` と表示して停止します。作り直すときは、以前のファイルを別のフォルダへ移してから再実行してください。

## SDカードへの配置と起動

1. 元のROMと変換した `title.so` が同じフォルダにあることを確認します。
2. 起動用SDカードの `PLUMOS` パーティションに、1ゲームにつき1フォルダを作って2ファイルを置きます。

   ```text
   PLUMOS/Roms/3ds/
   └── ゲーム名/
       ├── ゲーム.cci
       └── title.so
   ```

3. FEで **Nintendo 3DS → ゲーム名のフォルダ** を開き、一覧に表示されたROMを選んで **A** を押します。`SA: POCKET-NATIVE` は同じフォルダの `title.so` を読み込みます。

配布IMGでは、ROMと同じフォルダに置いた `title.so` をPocket Nativeで使います。`title.so` がない場合やLinux用のAArch64共有ライブラリとして認識できない場合は、単体版Azaharで起動します。コア選択でAzaharを指定した場合も、一覧からROMを選んで起動します。

**起動時の確認** — ゲーム中にRGボタンを押してPocket Nativeのメニューが開けば成功です。Azaharが開いたら、コア選択とファイルの配置を確認してください。変換に成功してもゲームによっては正常に動作しないことがあります。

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

**別端末の記録を使う場合（任意）** — これから初めて遊ぶ場合は、ROMと `title.so` の2ファイルだけで始められます。別のRG DSから移す場合は、元のカードの `PLUMOS/Saves/pocket-native/<タイトルID>/` を開きます。`<タイトルID>` はゲームに対応する16桁の英数字です。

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
