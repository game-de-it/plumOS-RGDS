# plumOS-RGDS 実機起動試験

対象はRG DSのmicroSDスロット1基です。参照のRG ARC（IP末尾151）では、BusyBox上のplumOS initがPID 1、ルートが読み取り専用、`/storage` がext4、`/storage/user` がFAT32で、フロントエンドの初回描画完了を記録していました。RGDSもこの状態を試験の基準にします。

## 初回起動

1. 同梱のチェックサムと照合し、`plumOS-RGDS-v0.1.0-test4.img` を予備のmicroSDに書き込みます。圧縮イメージを受け付ける書き込みツールでは `.img.gz` も使えます。
2. RG DSに挿入して電源を入れます。初回はPLUMOS領域の作成後にフロントエンドが表示されます。
3. `NES → plumOS RGDS Test` を開きます。画面は緑で、Aを押している間は青と短いトーンが出ます。RetroArchはSELECTを押しながらSTARTを押すと終了します。PicoArchは本体のMenuボタンでメニューを開き、終了項目からFEへ戻ります。
4. FEのSTARTメニューから電源を切り、カードをPCに挿します。FAT32の `PLUMOS` に `Roms/`、`BIOS/`、`Images/` があることを確認します。同じカードで再起動し、作成済みの領域と設定が使われることを確認します。

## 起動状況の確認

`PLUMOS/Logs/plumOS-RGDS-boot.log` に初回セットアップとFEの起動ログが出ます。ログが作られる前の段階で止まった場合は、本体で最後に見えたロゴや画面と、USB ADBの接続可否を確認します。USBデータケーブルで接続し、最初に `adb devices -l` を実行します。状態が `device` なら、次のコマンドで起動の段階を確認できます。ADBサービスはFEより先に起動し、USB通信の切断やプロセスの終了を検知すると起動し直します。FEが起動した場合は `PLUMOS/Logs/plumOS-RGDS-adb.log` にその時点のADBログも保存されます。

```sh
adb shell 'tr "\000" " " </proc/1/cmdline; echo; cat /proc/cmdline'
adb shell 'findmnt -n /; findmnt -n /storage; findmnt -n /storage/user'
adb shell 'cat /tmp/plumos-fe-ready; tail -n 45 /storage/plumos-rgds/logs/frontend.log'
adb shell 'tail -n 45 /run/plumos-rgds/adb.log'
```

初回はplumOSのPID 1、PLUMOSの作成、USB ADB、FEからのゲーム起動と終了を確認します。PSPの既定はPPSSPP GLESで、コア選択からPPSSPP Vulkanも起動できます。Nintendo DSの既定は `test54` から `SA: DSPERATE-MALISX2` です。DSの上画面を上LCD、タッチ画面を下LCDに表示します。下LCDのタッチとRGボタンから開くメニューの操作も確認項目に含めます。

test7ではNintendo DSのゲームにカーソルを合わせてSELECTを押し、コア欄を左右に切り替えると `SA: DRASTIC64` または `SA: DSPERATE` を選べます。Bでゲーム一覧に戻り、Aで起動します。終了はSELECT＋STARTの同時押しです。DraStic 64ビット版では約0.5秒押し続けます。

test8では `SA: DSPERATE-MALISX2` を選ぶと、DSperateの3D描画をMaliSX2のVulkanで実行します。設定とセーブは `SA: DSPERATE` と共有します。

test40から、Nintendo 3DSの既定はPocket Nativeです。ゲームの入れ方、起動手順、操作は[Nintendo 3DSの遊び方](3ds-play.ja.md)を参照してください。

test55から、Atari 5200の既定はA5200です。実機の『Bounty Bob Strikes Back!』では、A5200で最初のステージに進み、音声出力のアンダーランは発生しませんでした。Atari800では起動直後にクラッシュ画面が表示されました。

test55から、Saturnの既定はYabaSanshiro-Pirryです。Pirryと通常版YabaSanshiroは、実行中にRGDSのメモリクロック下限を920 MHzに設定し、終了時に元に戻します。test56ではPirryのSH-2入力キャプチャ処理を修正しました。入力キャプチャ割り込みが無効な間はキャプチャ値とフラグを更新し、相手のSH-2は通常の実行順で進めます。RGDSで『Fighting Vipers』のタイトル、キャラクター選択、最初の対戦と、『Burning Rangers』のオープニングを確認しました。

test59ではPirryのCD読み出しを修正しました。CD-DAとデータセクターをディスクの目次（TOC）で区別し、データ用バッファが満杯でもCD-DAを再生できます。『電脳戦機バーチャロン』では、音声セクターの先頭がデータ用の同期パターンと一致し、音声をデータ用バッファに蓄積してゲーム進行が止まっていました。

test60では、CD-ROM方式でスクランブルされた音声セクターを再生時に復号し、同期パターンで失われた先頭3ステレオフレームを前後の音声から補間します。CD音声バッファの読み出しと書き込みには独立した位置を使います。RGDSで『電脳戦機バーチャロン』の撃破後に進行してBGMが再生されることを確認しました。小さいノイズは復号済みのBGMをALSAに直接流しても聞こえ、同じ経路のテスト音では聞こえませんでした。元のゲームイメージとステートは保持しました。

### macOSでSaturnのCDを吸い出す

ターミナルで `drutil status` を実行し、光学ドライブの `Name` を確認します。たとえば `/dev/diskN` と表示された場合は、次の例の `/dev/rdiskN` に同じ番号を入れます。CDを別のアプリで取り込んでいる場合は、その処理が終わってから実行します。

```sh
cc -std=c11 -D_DARWIN_C_SOURCE -O2 -Wall -Wextra \
  scripts/saturn/rip-cd-macos.c -o saturn-cd-rip
./saturn-cd-rip /dev/rdiskN "Virtual On CD"
```

出力先はまだ存在しないフォルダを指定します。作成された `disc.cue` と `disc.bin` を同じフォルダに入れたままRGDSの `Roms/SATURN` に置き、FEからCUEを開きます。このツールは単一セッションのMode 1データトラックと後続のCD-DAを、2352バイトのセクターとして読み出します。データセクターはEDCで検証し、確認できたプリギャップはCUEに記録します。

FEでCUEとBINが両方表示される場合は、RGDS側のBINを `.img` に変更し、CUEの `FILE` 行もそのファイル名に合わせます。イメージの内容は同じです。

『電脳戦機バーチャロン』の実ディスクから27トラック、163,823セクターを読み出し、Mode 1のデータ領域が旧イメージとバイト単位で一致することを確認しました。新しいイメージの音声領域にはCD-ROMの同期パターンがなく、RGDSの再生バッファから取得した150セクターは新しいイメージとすべて一致しました。FEの `Saturn → Virtual On CD Rip` から起動し、同じステートで戦闘BGMにノイズがなく、撃破後も進行することを確認しました。

## ランタイム更新のリリース試験

配布対象のIMGで最初に起動し、そのIMGに収録した公開鍵と更新処理を使う。SDの `PLUMOS/Updates` に次の3ファイルを置き、`START → System Settings → System Update` で更新する。

| ファイル | 用途 |
| --- | --- |
| `plumOS-RGDS-runtime.squashfs` | 更新するランタイム |
| `plumOS-RGDS-runtime.sha256` | ランタイムのSHA-256とABIを記載したマニフェスト |
| `plumOS-RGDS-runtime.sig` | マニフェストのEd25519署名 |

RK3566では、出荷済みの公開鍵と次版の署名鍵が一致しないケースと、出荷済みの更新処理が新しい配布ファイル名を検出できないケースがあった。公開前に、利用者が手にするIMGと実際に配布する署名付きパッケージの組み合わせで試験する。メニューの案内にあるディレクトリ名と、配布する3ファイルの名前も照合する。[RK3566の署名鍵とファイル名の検証記録](https://github.com/game-de-it/plumOS-RK3566/blob/57822a5f88efcf9ff3ad768119d863393f9dd1a6/docs/validation/2026-11-27-v0.1.2-signed-update.md)

- 誤ったファイル名、不正な署名、署名付きマニフェストと異なるハッシュを拒否し、起動先を切り替えないことを確認する。
- 正しい更新を実機のFEから実行し、自動再起動、ADBとFEの復帰、実行中のランタイムの版と更新対象ファイルの一致を確認する。ROM、BIOS、セーブ、ステートの保持と、更新前ランタイムのバックアップも確認する。
- 同一パッケージの再適用は再起動せずに拒否する。IMGの複製では、更新予約後に更新イメージを破損させ、旧ランタイムで起動できることを確認する。

更新の対象はランタイム。カーネル、ブート領域、Systemに収録した起動処理を変更する場合は、新しいIMGで確認する。

### test63の更新試験

test62 IMGの複製を使い、署名付きtest63への更新と、更新予約後にステージ済みファイルを破損させたときの旧版起動を確認した。RGDS実機では、既存SDのtest60から同じtest63のパッケージを標準メニューで適用した。自動再起動後にFEとUSB ADBが復帰し、保全した旧ランタイムと、反映した `patches.zip`・更新ヘルパー・各言語のヘルプのSHA-256が一致した。ROM、BIOS、セーブ、ステート、メモリーカードを対象に採取した552ファイルのSHA-256も更新前後で一致した。

試験中に残っていたRK3566向けの説明と小文字の `updates` を各言語のヘルプで修正した。パッケージ生成時には、署名鍵に対応する公開鍵をランタイム内の公開鍵と照合する。適用済みの同一イメージを標準メニューから選ぶと再起動せず、更新前のバックアップも保持した。

### v0.1.0配布候補の更新試験

`plumOS-RGDS-v0.1.0.img` の複製を使い、初回セットアップと署名付きv0.1.1への更新を確認した。試験用のv0.1.1 ZIPには `Updates` フォルダと、上記3ファイルを収録した。IMG内の公開鍵で正しい署名を受理し、ファイル名・署名・SHA-256のいずれかが誤っている場合は拒否した。

更新予約後にステージ済みファイルを破損させると、v0.1.0で起動した。正しいv0.1.1を適用後、同一パッケージの再適用は拒否した。v0.1.1の更新処理では、破損した予約済みファイルを署名付き原本から修復しても、旧ランタイムのバックアップが保持されることを確認した。v0.1.0へ戻した後も、`/storage` の4 GiB、`PLUMOS` のPARTUUID、検証用ROMとステートの内容は一致した。

RGDS実機では、配布候補IMGを書き込んだ予備SDから起動し、Systemとランタイムがv0.1.0、`/storage` が4 GiBであることを確認した。初回セットアップで `PLUMOS` が生成され、FEとUSB ADBが起動した。`START → System Settings → System Update` から同じ署名付きパッケージを適用すると、自動再起動後にFEとUSB ADBが復帰した。Systemはv0.1.0、ランタイムはv0.1.1になった。

実機で稼働したv0.1.1のランタイムと、退避されたv0.1.0のランタイムは、それぞれ配布物とSHA-256が一致した。更新前後でブート領域のSHA-256、`PLUMOS` のPARTUUID、予備SD上の検証用NES ROMとステートのSHA-256が一致した。

公開前の内容検査で、Pocket Nativeにタイトル別の開発用プロファイルが残っていることを確認した。公開用のv0.1.0 IMGと検証用のv0.1.1更新パッケージを再作成し、試験に使ったROM由来の頂点シェーダーデータとROM照合表を除去した。配布IMGの利用者領域は初回起動時に生成され、検証用NES ROMはリポジトリのスクリプトから生成したものを同梱する。上の実機試験は再梱包前の組み合わせを対象とする。初回リリースの配布物はIMG、圧縮版、SHA-256一覧の3点で、更新試験のファイルは検証用に保管する。

再作成したv0.1.0のIMG複製でも、初回セットアップ、再署名したv0.1.1の適用、破損時の旧版起動、v0.1.0への復旧、検証用ROMとステートの保持を確認した。IMGとランタイムを展開して調べた範囲で、手元のROM・セーブ、開発機のパスやホスト名、個人のネットワーク設定、秘密鍵の混入は見つからなかった。作業ツリーとGitの全参照・履歴も確認し、公開予定のコミットの著者・コミッターは `game-de-it` とGitHubのnoreplyメールアドレスだった。

## ホストで確認した結果

- 公式ブート領域のハッシュ、seedの4パーティションのGPT、SystemとRuntimeのext4を確認しました。`test2` のSystemを読み取り専用でマウントし、PID 1、初回セットアップ、ADBなどが使う38コマンドの存在と、主要ツールの実行を確認しました。
- 8 GiBに拡張したSDイメージの複製で、p5の自動作成、FAT32への試験ROM配置、再マウント時のPARTUUIDと保存データの保持を確認しました。
- ARM64のSystem内でFEのテキスト表示、試験ROMの一覧への登録、QuickNES、FCEUmm、2048の各コアの120フレーム描画をヘッドレスで確認しました。実機のブート、DRM表示、操作、音声は本体で確認します。
- QEMUの仮想USBで実際の `test2` に同梱した `adbd` を起動し、`adb shell` でUID 0とSystemへの参照を確認しました。切断後はサービスが自動再起動し、新しいUSBトランスポートで `adb shell` が再び動きました。この試験はテスト用Linuxカーネルの `dummy_hcd` を使用しています。RG DSのUSB端子、OTGのロール切替、公式ブートチェーンからの起動は実機で確認します。 [Linux USB Gadgetの文書](https://docs.kernel.org/driver-api/usb/gadget.html)
