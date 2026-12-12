# plumOS-RGDS 基本設計

初版は2026年12月3日です。開発中の試作と検証結果を含みます。v0.1.0の設定は[対応システム](user/supported-systems.ja.md)、現行の保存先は[ゲームとセーブ](user/storage.ja.md)を参照してください。

対象はAnbernic RG DSの外部SD起動です。公式IMGではAnbernicのBusyBox initがPID 1です。plumOS-RGDSではAnbernicのローダー、U-Boot、カーネル、DTBを起動基盤とし、カーネルが最初に実行するユーザー空間のプロセスを **plumOSの `/sbin/init`（PID 1）** とします。最初の試作からルートファイルシステムをplumOSのビルドで新規作成し、実行ファイル、ライブラリ、スクリプト、設定の出所をplumOSとそのビルド依存に限定します。以下の公式IMGの記述は静的調査の結果です。

## 公式IMGのブート方式

| 段階 | IMGで確認した内容 |
| --- | --- |
| SD先頭のローダー領域 | 512バイトセクタ。GPTの先頭パーティションより前にRockchipの `RKNS` ヘッダーがあり、LBA 64、1088、2112、3136、4160で確認できる。 |
| p1 `uboot` | LBA 16384からのFITにAArch64のU-Boot、ARM Trusted Firmware、OP-TEE、U-Boot用DTBを収録。U-Boot内蔵環境には `boot_android`、`boot_fit`、`bootrkp`、`distro_bootcmd` の順の既定コマンドがある。実機での選択はシリアルログで確認する。 |
| p3 `boot` | 生のFITにLinux 6.1.141のARM64 `Image`、カーネル用DTB、Rockchipリソースを収録。FITの既定構成は `conf`。外部ramdiskの項目はなく、カーネルの `CONFIG_INITRAMFS_SOURCE=""` と埋め込みcpioにも `/init` は見当たらない。 |
| p4 `recovery` | 別のFITにカーネル、DTB、Gzip圧縮のramdisk、Rockchipリソースを収録。ramdiskには `/init` がある。 |
| p6 `rootfs` | ext4。DTBの `/chosen/bootargs` には `root=PARTUUID=614e0000-0000 rw rootwait` と `console=ttyFIQ0` がある。p6の完全なPARTUUIDは `614e0000-0000-4b53-8000-1d28000054a9`。通常起動ではカーネルがp6を直接マウントし、そこからinitを起動する構成と判断する。稼働時の引数は `/proc/cmdline` で採取する。 |

FIT内の各ペイロードは、IMG内のSHA-256値と一致した。FITにはRSAの署名設定ノードがある。実機の検証ポリシーと起動時の認証結果は未確認のため、試作ではFITを元のバイト列のまま使う。p3のリソースに入っている `logo.bmp`、`logo_kernel.bmp`、充電画像もこの範囲に含める。 [U-Boot FITの署名検証](https://docs.u-boot.org/en/latest/usage/fit/signature.html) · [Linuxの初期ユーザー空間とルートマウント](https://docs.kernel.org/driver-api/early-userspace/early_userspace_support.html)

カーネル用DTBのモデル名は `Rockchip RK3568 DEEP LP3 V10 Board` で、`compatible` に `rockchip,rk3568` がある。新規の製品名、イメージ名、機種ID、内部パスはそれぞれ `plumOS-RGDS`、`plumOS-RGDS-<version>.img.gz`、`rgds`、`plumos-rgds` を使う。ベンダーDTBの互換文字列、ドライバーが参照する名前、ブート用GPT名は元の値を使用する。

## 公式IMGのストレージ構成

| 番号・GPT名 | 開始LBA | 終了LBA（含む） | 容量 | 内容・公式OSでのマウント先 |
| --- | ---: | ---: | ---: | --- |
| p1 `uboot` | 16,384 | 24,575 | 4 MiB | 生のU-Boot FIT |
| p2 `misc` | 24,576 | 32,767 | 4 MiB | 生領域。提供IMGでは全ゼロ |
| p3 `boot` | 32,768 | 163,839 | 64 MiB | 生の通常起動FIT |
| p4 `recovery` | 163,840 | 425,983 | 128 MiB | 生のリカバリーFIT |
| p5 `backup` | 425,984 | 491,519 | 32 MiB | 生領域。提供IMGでは全ゼロ |
| p6 `rootfs` | 491,520 | 10,977,279 | 5 GiB | ext4、`/` |
| p7 `ports` | 10,977,280 | 12,025,855 | 512 MiB | ext4、`/mnt/ports`。PortMaster関連 |
| p8 `vendor` | 12,025,856 | 14,123,007 | 1 GiB | ext4、`/mnt/vendor`。メニュー、起動スクリプト、各種エミュレータ |
| p9 `oem` | 14,123,008 | 20,414,463 | 3 GiB | ext4、`/oem`。RetroArch関連など |
| p10 `userdata` | 20,414,464 | 22,511,615 | 1 GiB | ext4、`/userdata`。IMG内のファイルシステム自体は8 MiB |

展開後は11,525,947,392バイト（22,511,616セクタ）。保護MBR、プライマリGPTヘッダーとエントリのCRCは確認できた。バックアップGPTの指定先はLBA 4,294,967,294で、IMGの範囲外にある。IMG最終セクタはp10の末尾と一致する。plumOSのビルドでは、このIMGをブート資材の取り出し元とし、出力イメージの実容量に合ったプライマリGPTとバックアップGPTを生成する。

提供IMGにはp11がない。公式OSの `S60launch` はSD起動の判定後、空きがあれば `userdata` の次にFAT32の `ROMS` を作り、ディスク末尾に約500 MiBを残す。ROM領域のマウント先は `/mnt/mmc`。同スクリプトには `userdata` のマウント失敗時に再フォーマットする分岐もある。plumOSの検証カードでは、公式OSの初回処理が動いたカードと新規配布用の複製を区別する。

## 公式OSのカーネル起動後

1. p6のBuildroot 2024.02環境に入り、`/sbin/init` からBusyBox initを実行する。`/etc/inittab` が仮想ファイルシステムなどを準備して `/etc/init.d/rcS` に進み、`rcS` がS番号順に起動スクリプトを実行する。
2. `S00mountall.sh` が `mount-helper` を呼び、`fstab` にあるp7〜p10をマウントする。その後、udev、Wi-Fi/Bluetooth、ネットワーク関連、Westonなどを起動する。Westonの設定はDRMバックエンドと `DSI-1`、`DSI-2` を指定する。
3. `S60launch` がデータ領域とROM領域を準備し、`tinymix` で音声経路を設定する。`/mnt/vendor/ctrl/loadapp.sh` はWestonのソケットを待ち、`dmenu_ln` がメニューを選ぶ。IMGにある `res2.ini` は `muos2.bin` を選ぶ条件に該当する。

DTBでは両方のDSI出力が有効で、パネル記述は各640×480。Goodixタッチ、GPIOキー、RK817音声・電源、Maliのノードもある。公式の `nnddss` ランチャーはWaylandを選び、タッチと画面状態を `anbernic_misc` 経由で扱う。上下画面とDRMコネクタの対応、実際に列挙されるタッチ・ゲームパッド・ALSAデバイスは実機で記録する。

## plumOSの起動とランタイム

| 段階 | RGDSでの設計 |
| --- | --- |
| 電源投入からカーネル | 公式IMGのGPT外ローダー領域、`uboot` FIT、通常起動用の `boot` FITを取り出して使う。通常起動時のFIT選択と充電時の挙動を公式SDで先に記録する。 |
| 引き渡し | カーネルが `root=PARTUUID=…` でplumOSのext4を直接マウントし、そこにある `/sbin/init` をPID 1として起動する。新規SystemにはplumOSのinitと独立にビルドした静的リンクのAArch64 BusyBoxを入れ、最小試作ではこの2つと初期化・診断用の設定を起点にする。 |
| PID 1 | plumOS initが `/proc`、`/sys`、`/dev`、`/run`、`/tmp` を確認・準備する。カーネルによる初期 `rw` マウントから、サービス起動前にルートを `ro` へ再マウントする。設定やセーブの永続書き込み先は `/storage` に集約する。 |
| ロゴとFE | 公式ブートロゴの後、初期ユーザー空間でplumOS共通ロゴをDRM/KMSで描く。通常起動は、利用可能なキャッシュまたは空のカタログでFEを描画し、内蔵ボタンを受け付けてからreadyを記録する。 |
| 背景処理 | Wi-Fi、時計同期、転送サービス、全ROM走査はFEの起動条件から外す。開発版ではUSB ADBまたはシリアルで診断できるようにする。 |
| 監視と電源処理 | PID 1がFEの終了を監視する。短時間の失敗には上限付きで再試行し、繰り返す場合はログを残して診断状態へ移る。再起動・電源断はゲームと書き込みを行うサービスを止め、同期し、利用者領域とRuntimeを安全に閉じてから実行する。 |

公式IMGから流用する範囲はブート資材とカーネル側のハードウェア対応です。必要に応じて、対応するカーネルモジュールとデバイスにロードするファームウェアを使います。GPUのユーザー空間ライブラリ、公式のWeston、起動スクリプト、FE、エミュレータ、リカバリーramdiskは、その範囲から外します。機種固有の初期化は観測したカーネルインターフェースを使ってplumOS側で実装します。

### 表示・入力・音声の引き渡し

- 公式カーネルは `CONFIG_FB` が無効。シリーズ共通のロゴと全画面のセットアップ素材を使い、DRM/KMSのコネクタとモードに合わせて描画する。FEは上画面から立ち上げる案とし、下画面は黒表示とする。物理パネルとコネクタの対応を確定してから既定値を固定する。
- 公式の表示設定では、下LCDの起動画面にU-BootとLinuxカーネルが `logo_kernel.bmp` を使う。IMG生成時に `boot` FIT内のこのBMPを黒で塗りつぶし、リソースのSHA-1とFITのSHA-256を更新する。上LCD用の `logo.bmp` は元の画素を使う。plumOSのPID 1はDRMの初期化後に下LCDを黒に更新し、上LCDにplumOSの起動画面を描く。
- 直接KMSで動くFEとエミュレータは、ロゴ → FE → ゲーム → FE の順にDRMの所有権を渡す。Waylandが必要と分かった場合は、plumOS側でビルドしたコンポジタを使い、FEがDRMを解放してから起動し、終了後にFEへ返す。上下一画面ずつの表示、二画面、タッチ座標・回転、スリープ復帰を個別に検証する。
- ゲームパッド、音量キー、画面ごとのバックライト、内蔵スピーカー・ヘッドホン、充電・サスペンドの設定をRGDSの機種プロファイルで管理する。公式p6の3本の無線関連モジュールは `vermagic=6.1.141 SMP mod_unload aarch64` を確認した。
- `test44` では、FEと並行して動く音量キーのサービスが、RGDSのゲームパッドから `KEY_VOLUMEUP` と `KEY_VOLUMEDOWN` を受け取る。FEとゲームで共通のRK817 ALSA DACを20段階で調整し、変更した音量をシステム設定に保存する。
- `test45` では、STARTを押しながら十字キーの左右を押すと上下LCDの輝度が1段階変わる。輝度は1〜20の範囲でシステム設定に保存する。FEではこの組み合わせを輝度変更に使い、START単押しでSTARTメニューを開く。

### フロントエンドとエミュレータ

- plumOSのFE、カタログ、テーマ、操作、アプリ・ゲームのランチャー、セーブの配置を引き継ぐ。RetroArchの代表コアとPicoArchで基本の起動・メニュー・終了を先に通し、PPSSPPやその他の単体エミュレータを順に確認する。
- Nintendo DSはplumOS側の既存ランチャーから始め、二画面とタッチに必要な修正を実機で見極める。PSPはプラットフォーム対応済みのGLES経路で起動・入出力・セーブを確認し、その後にVulkan経路を検証する。
- 公式カーネルは `CONFIG_DRM_ROCKCHIP=y` と `CONFIG_MALI_BIFROST=y` で、`CONFIG_DRM_PANFROST` は無効。まずRockchip DRM/KMSでCPU描画バッファの表示を確認する。FEやエミュレータがGLを要求する場合は、plumOSでビルドしたMesaのソフトウェア描画を起動確認に使う候補とする。高速化でPanfrostを採る場合は対応するカーネル側ドライバーとDTB・GPUの整合、起動用FITの要件を先に検証する。二画面を含む描画性能とGLES/Vulkanの利用可否は実機測定で決める。 [Mesa Panfrost](https://docs.mesa3d.org/drivers/panfrost.html) · [Mesa LLVMpipe](https://docs.mesa3d.org/drivers/llvmpipe.html)
- エミュレータはplumOSのビルド経路を使い、新しいSystemのABIに合わせる。ELFクラス、インタープリター、必要なシンボル版・共有ライブラリを照合し、32ビット版が必要な場合は対応するローダーと依存ライブラリを別途用意する。

`test3` は参考版の98システムをFEに登録し、DSの既定としてmelonDSを追加する。エミュレータとカタログは `emulators.squashfs` にまとめる。公式カーネルで利用できるLZOで圧縮し、plumOSのinitから `/run/plumos-rgds/emulators` に読み取り専用でマウントする。ADBで更新した実機では、Runtimeの `/storage/plumos-rgds/emulators.squashfs` を優先する。FEの設定とセーブはRuntimeに、ROMとBIOSは同じSDの `PLUMOS` に置く。

RetroArchの終了操作はSELECT＋STARTの同時押しとする。RGDSの内蔵スピーカーはRK817の `Playback Path=SPK` を選び、ALSAの知覚音量換算で `DAC` を起動時に35%にする。エミュレータは `plumos_output` を経由してカード0、デバイス0に再生する。GLESが必要な経路は参考版のMaliライブラリを使用する。 [melonDSコアの配布元](https://buildbot.libretro.com/nightly/linux/aarch64/latest/)

`test4` のmelonDSはCPUで縦積みした256×384のフレームを出力する。RGDS用RetroArchは上半分と下半分をそれぞれDSI-1とDSI-2のプレーンに指定し、1回のDRM atomic commitで更新する。Goodixのタッチ座標は下画面に対応するlibretroのポインター座標へ変換する。RetroArchのメニューは上LCDを使用し、ゲーム復帰後は両面を更新する。

DraSticのARMHFプロセスでは、エミュレートされたRAM用の固定マッピングとヒープが重ならないよう、glibcが割り当てに `mmap` を使うようにする。PPSSPP VulkanはMaliSX2と参考版のRockchip GBMを使って表示を初期化する。TI-83のNumeroは、ファームウェアを読み込んだ場合に終了時の状態を保存する。 [MaliSX2のLinux表示経路](https://github.com/bmdhacks/malisx2#readme) · [Numeroのソース](https://github.com/nbarkhina/numero)

test7のNintendo DSでは、DraStic 64ビット版とDSperateを既存のコア選択へ登録する。DraSticはSuperDrasticを使い、DSネイティブ解像度のフレームをDRM/KMSで各LCDへ送る。DSperateはKMSの二画面を開き、Goodixタッチを下LCDへ割り当てる。両方とも既存のALSA出力とCPUガバナーの設定を引き継ぎ、SELECT＋STARTでFEへ戻る。設定、バッテリーセーブ、ステートはエミュレーター別にRuntimeへ保存する。 [SuperDrasticのソース](https://github.com/JorreFog/SuperDrastic/tree/930c4c5bb3e904557cd8cc42a01a4e27834f5ba1) · [DSperateのソース](https://github.com/beebono/DSperate/tree/47057892061017ea46c0d82c4c75cfd77b3e5ca9)

test8で追加した `SA: DSPERATE-MALISX2` は、PPSSPPと共通のVulkanローダーとMaliSX2 ICDを使用し、DSの3Dをネイティブ解像度で描画する。上下LCDの出力経路、下画面へのタッチ、ALSA、設定とセーブはDSperateのCPU描画プロファイルと共通。各LCDへの出力はKMSが担う。test54から、このプロファイルをDSのplumOS既定とする。

### PlayStation 2のゲームパッチ

v0.1.0の配布候補IMGには、ARMSX2の `patches.zip` を `emulators.squashfs` 内の `emulator/standalone/armsx2/resources/patches.zip` に同梱した。採用したのは、ARMSX2のコミット `c727c2d13c973a8144cf5abfb553b060d0c90d01` に収録されたAndroid版のアーカイブ。ZIPは2,180,232バイトで、4,437件の `.pnach` を含む。配布候補IMGから取り出したZIPのSHA-256は `b8ab00d2d68376cc15b792d5776a150c678a2c0ea8fd896ed20492aecc6643db`。[採用元のアーカイブ](https://github.com/ARMSX2/ARMSX2/blob/c727c2d13c973a8144cf5abfb553b060d0c90d01/platforms/android/app/src/main/assets/resources/patches.zip)

ARMSX2本体にはGPL-3.0のライセンス文がある。ゲームパッチの配布元である `PCSX2/pcsx2_patches` は、PCSX2のビルドに収録するパッチを管理し、個々のパッチの問い合わせ先として原作者を案内している。2026年12月9日の確認時点で、同リポジトリ、ARMSX2のLinuxビルドが参照するフォーク、採用するZIP内に、第三者のIMGへの再配布を明示的に許可する共通ライセンスは見つかっていない。公開時の権利確認と、必要な許諾や著作者表示への対応はリリース担当者が行う。[ARMSX2のGPL-3.0ライセンス文](https://github.com/ARMSX2/ARMSX2/blob/c727c2d13c973a8144cf5abfb553b060d0c90d01/COPYING.GPLv3) · [PCSX2のパッチ集](https://github.com/PCSX2/pcsx2_patches/blob/main/README.md) · [ARMSX2のLinuxビルド手順](https://github.com/ARMSX2/ARMSX2/blob/c727c2d13c973a8144cf5abfb553b060d0c90d01/.github/workflows/linux_build_qt.yml) · [Linuxビルドの参照先](https://github.com/isztldav/pcsx2_patches)

test62の検証用ルートファイルシステムを再梱包し、既存の864 MiBの領域に収まることと、取り出したZIPが取得元のファイルと一致することを確認した。実機ではZIPを一時配置すると読み込み警告が消え、既存のキャッシュを使った『コラムス』（SLPM-62425）が約20秒でメモリーカード確認画面まで進んだ。

### Nintendo 3DS

FEのNintendo 3DSは同じSDの `Roms/3ds` と `Roms/n3ds` をスキャンする。既定はPocket NativeのOpenGL ES版。公開用IMGと更新パッケージでは、利用者がROMと同じ場所に用意するAArch64変換コード `title.so` を使う。対応するファイルがなければ単体版Azaharに渡す。Pocket Nativeは内部解像度1倍で上下の物理LCDへ60 Hzで出力し、シェーダーキャッシュはSDに保持する。[Nintendo 3DSの遊び方](3ds-play.ja.md)

開発用の `test40` では、日本版『マリオカート7』の変換済みコードとタイトル別データを同梱し、ROMのサイズと先頭64 KiBのSHA-256で照合した。公開用ランタイムの組み立てでは、この試験プロファイルとROM照合表を除去する。共通の置換フォントとMii素材はAzaharの `externals/open_source_archives` に由来する。

`test41` では、ゲームごとのサブフォルダに置かれた `.cci` または `.3ds` を選ぶと、同じフォルダ内のAArch64版 `title.so` を優先して読み込む。セーブ先にはカートリッジヘッダーのタイトルIDを使用する。

`test42` では、ROMと同じフォルダに置いたシェーダー記録 `shaders.txt` と頂点プログラム `shaders.txt.vertex/` を、起動前にタイトルID別の保存領域へ取り込む。既存の記録を優先し、重複行を省いて追加する。OpenGL ESのプログラムバイナリはRGDS側のキャッシュに保持する。

コア選択には単体版AzaharとAzahar 2127.1のARM64 libretroコアも用意する。libretro版はMaliSX2のVulkan、内部解像度1倍、ARM64 JIT、初代3DSモデルを使用し、セーブはRetroArchのRuntime領域に置く。 [Azahar 2127.1](https://github.com/azahar-emu/azahar/releases/tag/2127.1)

3DS用RetroArchはAzaharの縦積みフレームから、上画面の400×240をDSI-1、下画面の320×240をDSI-2へ送る。同じVulkanフレームバッファの各領域をKMSの別々のプレーンに指定し、1回のatomic commitで更新する。Vulkan側へ表示完了を返すのは両パネルの更新後とする。RGボタンで開くRetroArchメニューは上LCDに表示し、ゲームへ戻ると両LCDの表示を再開する。

`test16` ではNintendo 3DSのコア選択に `SA: Azahar` を追加する。単体版はAzaharのネイティブのエミュレーションループに、RGDS用のevdev入力、SDL2のALSA出力、MaliSX2の `VK_KHR_display` を接続する。ネイティブ解像度の400×480のフレームをパネル用バッファへコピーし、RetroArch版と同じKMS処理で上LCDと下LCDに振り分ける。SA版のセーブを `saves/azahar-standalone` に置く。両プロファイルがゲーム中にCPU、GPU、メモリコントローラーの定格上限を使用し、終了時に元のクロック設定へ戻す。

`test18` のAzahar SAでは、PICAの包含シザーをVulkanのシザー矩形に移し、フラグメントから深度を書き換える必要のない描画でその出力を省く。恒等変換のZバッファはラスタライザーの深度を使う。これらの処理はRGDSのネイティブ表示に適用する。 [実機検証](validation/2026-12-04-rgds-azahar-fragment.md)

`test19` では、RGDSのAzahar SAでライティングテーブルのアドレスと補間係数の計算を簡略化し、LODが0に固定された2Dテクスチャ参照とフォグのないTEV色出力で冗長な処理を省く。内部解像度は1倍とし、上下の物理LCDへそれぞれ出力する。 [実機検証](validation/2026-12-04-rgds-azahar-lighting.md)

`test20` では、鏡面反射の分布を決める照明テーブルの値が一定の区間をCPU側で検出する。区間内の座標にはフラグメントシェーダーが同じ値を返し、区間外の座標はテーブルを参照して補間する。 [実機検証](validation/2026-12-05-rgds-azahar-lighting-lut.md)

`test21` では、Azahar SAのTEVでRGBAの8ビット丸めをまとめ、倍率の適用と値の正規化を一つの乗算にする。各成分が0または255の定数色を読み出す場合は、対応する0または1の定数をシェーダーに埋め込む。照明テーブルにはtest20の処理を使う。 [実機検証](validation/2026-12-05-rgds-azahar-tev-residual.md)

## plumOSのストレージと初回セットアップ

外部SD 1枚にブート2領域と、シリーズ共通のSystem・Runtime・利用者領域を置く。以下の5パーティションを目標とする。配布seedではp1〜p4を生成し、p5は初回起動時に作る。

| 目標番号・GPT名 | 割り当て |
| --- | --- |
| p1 `uboot` | 生の公式U-Boot FIT。元の開始LBA 16,384、容量4 MiBを使う。 |
| p2 `boot` | 生の公式通常起動FIT。元の開始LBA 32,768、容量64 MiBを使う。 |
| p3 `rootfs` | 新規のplumOS System。ext4を `/` として読み取り専用で運用する。出荷時のFE・エミュレータ資材は `/usr/lib/plumos-rgds/` に置く。 |
| p4 `storage` | ext4を `/storage` にマウント。test39以降の新規IMGでは4 GiBを割り当て、`/storage/plumos-rgds/` に設定、セーブ、キャッシュ、ログ、初回設定の状態を保存する。 |
| p5 `PLUMOS` | FAT32を `/storage/user` にマウント。GPT名とボリュームラベルを `PLUMOS` とし、`Roms/`、`BIOS/`、`Images/` を置く。 |

元の `uboot` と `boot` のLBA、サイズ、GPT名を固定し、GPTと重ならないローダー領域を照合する。`rootfs` は公式DTBの `root=` と整合する完全なPARTUUIDを割り当てる。試作では公式p6のPARTUUIDを引き継ぎ、短縮指定が内蔵ストレージなどと競合せず、実際にSD上のSystemを選ぶことを確認する。重複する場合は、SDのSystemを一意に指すブート引数を決めてから進める。

公式の `recovery`、`backup`、`ports`、`vendor`、`oem`、`userdata` は削除対象とする。Portsの資材はplumOSのSystem、Runtime、利用者領域に役割ごとに置く。`misc` も削除候補とし、抜いた状態でコールドブート・再起動・充電からの起動を試す。Rockchipの参考U-Bootでは `misc` は起動モード判定の入力の一つ。RGDSの実機で必要と判明した場合は、公式と同じLBAの小さな生領域を追加する。番号変更や `rootfs` の移動で起動できない場合は、GPTのエントリ番号や開始LBAを一つずつ公式に戻して条件を絞る。 [Rockchip U-Bootの起動モード判定](https://raw.githubusercontent.com/rockchip-linux/u-boot/next-dev/arch/arm/mach-rockchip/boot_mode.c)

公式カーネルの `CONFIG_OVERLAY_FS` は無効。出荷資材はSystemから読み込み、書き込みが必要な初期設定だけをRuntimeへ展開する。実行ファイル、設定、セーブを混在させる既存ランチャーはこのパスに合わせる。RGDSのSDスロットは1つです。ROM・BIOS・画像は同じカードのFAT32、多くのセーブは同じカードの `/storage/plumos-rgds/frontend/` に置きます。Pocket NativeのセーブとAzahar単体版のステートは `PLUMOS/Saves/` 以下に保存します。

### 初回の処理順

1. ビルド時に `storage` 用のext4を用意してseed識別子を置き、プライマリとバックアップのGPTを検証する。
2. 初回起動ではロゴに続けてセットアップ開始画面を表示する。ルートの実デバイスから親ディスクを特定し、同じディスク上のSystemとRuntimeのPARTUUID、seed識別子、実機確認済みのSDコントローラを照合する。
3. カード容量に合わせてバックアップGPTを末尾へ移し、Runtimeの後ろに利用者領域を置ける空きを検査する。領域と新規PARTUUIDをRuntimeに永続化してから `PLUMOS` のGPTエントリを作る。カーネルの再読み込みに再起動が要る場合は記録から再開する。
4. 利用者領域のPARTUUIDと範囲を照合し、作成中として記録した未初期化の領域をFAT32にする。既存のファイルシステムは種類とラベルを確認し、一致するセットアップ済み領域は再利用する。PARTUUIDの不一致、認識できない領域、容量不足を検出した場合は自動処理を止める。
5. Runtimeと利用者領域が利用できること、必要なディレクトリが作成されたことを確認して完了を記録する。完了画面からFEへ進む。中断、再試行、エラーは画面とログで工程を特定できるようにする。描画できない場合も処理結果をログから確認できるようにする。

## 実装と実機検証の順序

| 段階 | 進む条件 |
| --- | --- |
| 1. 公式SDの基準採取 | 保管用と分けた公式SDでコールドブートと通常再起動を記録する。シリアル、`/proc/cmdline`、`/proc/1/exe`、`/proc/1/mountinfo`、`lsblk`、DRMコネクタ、入力、ALSA、充電と電源断を採取する。p11の作成とリカバリーの入り方を確認する。 |
| 2. 最小の引き渡し | 新規イメージで両GPTを検証し、GPT外ローダー領域、`uboot`、`boot` のハッシュを公式IMGと照合する。Systemのファイル一覧で由来を確認する。予備SDで `/proc/cmdline`、`/proc/1/exe`、`/proc/1/cmdline`、`/proc/1/mountinfo` を採取し、plumOSが直接PID 1を持ち、SD上の新規Systemをルートにしていることを確認する。PID 1がBusyBoxのスクリプトなら、実行ファイルとスクリプトの両方を照合する。コールドブート、再起動、充電からの起動で削除できるブート領域を確定する。 |
| 3. ロゴとFE | DRMでロゴを描画し、FEの初回描画と内蔵ボタン応答を確認する。電源投入、plumOSロゴ、PID 1到達、初回描画、最初の入力応答を別々に記録する。ネットワークなしでFEが使用できることを確認する。 |
| 4. 初回セットアップ | 複製ファイルでGPTの整合性、`PLUMOS` 作成、容量不足、既存データ保持、処理中断からの再開、別ディスクの除外を検証する。実機では初回の表示と2回目以降の通常起動、PCでの `PLUMOS` 認識を確認する。 |
| 5. エミュレータと機種機能 | 代表コアと単体版で表示、操作、音声、セーブの再読み込み、ゲーム終了後のFE復帰を確認する。Nintendo DSの二画面・タッチ、音量・輝度、Wi-Fi/Bluetooth、USB、充電、スリープ復帰の結果を記録する。 |

plumOSの復旧手段は、plumOSの検証済みイメージを予備SDに書き戻して起動する経路とする。公式SDは比較と公式環境への復帰に使う独立した媒体として保管する。内蔵ストレージの起動優先順位と公式リカバリーの選択条件は基準採取時に確認する。ランタイムの署名付き更新や試験起動の仕組みは、SystemとRuntimeの境界が実機で安定してから設計する。

## 調査入力

- `rgds_sdcard_20261009.img.gz`。SHA-256 `7dc75bd27a83c427bc9d6240784b5b2bf5f650e189f2ea08da2c017be4d149b8`。展開後のSHA-256 `bc85bb9e5de338d70e0025b5e0b41257ceb65170bcca72f248e804da7abc6636`。複製からGPT、FIT、DTB、カーネルの埋め込み設定、p6〜p10のext4を読み取り、各ext4を `e2fsck -fn` で確認した。
- `RGDSUpdatedV1.1.txt` の版表記は `RG DS-V1.1-20261008-Linux`。nnddss 1.0.2、PSP Vulkan、単画面・二画面切替が記載されている。同梱の `mod_20261022.zip` は `Ports/` から起動する更新ツールとデータで、起動設計の基準は未適用の公式IMGとした。
- 参考実装はplumOS-RK3566のコミット `8cee812`。 [基本設計](https://github.com/game-de-it/plumOS-RK3566/blob/HEAD/docs/plumos-rk3566-design.md) · [システム構成](https://github.com/game-de-it/plumOS-RK3566/blob/HEAD/docs/developer/architecture.ja.md) · [FEとエミュレータ](https://github.com/game-de-it/plumOS-RK3566/blob/HEAD/docs/developer/frontend-emulators.ja.md) · [利用者ストレージ](https://github.com/game-de-it/plumOS-RK3566/blob/HEAD/docs/user/storage.ja.md)

## STARTメニューと保守

通常起動のFEは、UI Settings、System Settings、Network Settings、Performance Settings、Apps、Help、Reboot、Shutdownを表示する。AppsにはScraping、File Manager、Music Player、RetroArch、Pyxel Setup、PortMaster、Update PortMaster、Game Gear、PPSSPP 2.0、PPSSPP 1.20.4を登録する。AppsのPPSSPPは選んだ版をMaliSX2で単独起動し、PSPゲーム一覧の既定は2.0 MaliSX2とする。2.0と1.20.4の設定・ステートは版ごとの領域に置き、ゲーム内セーブは共有する。 [PPSSPPの保存先](user/storage.ja.md#ppsspp)

音量の1段階をRK817 DACのALSA知覚音量5%に割り当てる。Brightnessは上下2つのバックライトを同じ段階で設定する。Lumination、Contrast、Color Temp、Saturationは各DSIコネクターのDRMプロパティへ反映する。Lid SuspendはRGDSカーネルのホールセンサーで開状態から閉状態への遷移を検出して、Linuxのサスペンドを要求する。

Wi-Fiは公式IMGのカーネルと同じABIのRTL8821CSモジュールを読み込み、plumOS側のwpa_supplicantとDHCPで接続する。NW Serviceの接続仕様はplumOS-RK3566に合わせる。SSH・SFTPの初期ログインは `root` / `plumos`、TCP 22。SFTPを開始するとSSHも有効になり、SSHを停止するとSFTPも停止する。SDの `Network/authorized_keys` に公開鍵を置いた場合は有効化時に取り込む。FTPはTCP 21の匿名接続。Sambaは共有名 `SDCARD` と初期ログイン `plumos` / `plumos` を使う。FTP・SFTP・SambaではSDの利用者領域を開く。USB ADBの設定は起動時に読み込む。

### 下画面のコントロールパネル

Rマーク右のコントロールボタンを短く押すと、下画面のパネルを開閉する。CPU・GPU・メモリ使用率は表示中に2秒ごとに更新する。上下それぞれの輝度は、対応するバーの好きな位置をタップして設定する。両方の輝度は再起動後も復元する。約0.75秒長押しすると下画面のバックライトを消灯する。消灯中に同じボタンを押すと下画面が点灯し、OSの再起動時にも点灯する。

パネルは下画面（DSI-2）の空きDRMプレーンを使う。RetroArchのmelonDSは起動時に下画面の起動フレームを解放し、オーバーレイプレーンでゲームを表示する。パネルには空いたプライマリプレーンを使い、閉じると元の重なり順に戻す。ゲームの描画を停止せず、パネル表示中の下画面タッチはパネルの操作に使う。消灯時もゲームが描画を続けられるよう、DSI-2の表示タイミングは維持する。消灯状態は起動ごとに初期化し、輝度の値だけを保存する。

Storage CheckはFAT32を一時的に読み取り専用で再マウントして検査し、元のマウント状態へ戻す。Factory Resetはエミュレーター設定のバックアップをRuntime ext4へ作成し、収録した既定設定を書き戻す。セーブ、ステート、BIOS、ROMはそれぞれの利用場所に残る。

System UpdateはSDの `Updates` に置く `plumOS-RGDS-runtime.squashfs`、`plumOS-RGDS-runtime.sha256`、`plumOS-RGDS-runtime.sig` を使う。マニフェストの1行は `<SHA-256> rgds-plumos-v1` とし、Ed25519で署名する。公開鍵はRuntimeに同梱し、ビルド用の秘密鍵はホストの `output/rgds-update-signing` に保管する。更新前のRuntimeをSDへ保全してから起動先を切り替え、次の起動で検証済みファイルをRuntime ext4に移す。
