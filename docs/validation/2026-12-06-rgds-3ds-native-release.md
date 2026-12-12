# RGDS test36のAzahar AArch64キャッシュ

Nintendo 3DSのFE既定プロファイルをAzahar SAに設定した。既存のプロファイル選択、RGメニュー、整数スケーリング、LCD更新上限、FPS表示、ステートの保存先を使用する。日本版『ゼルダの伝説 神々のトライフォース2』は「Nintendo 3DS」のゲーム一覧から通常どおり起動できる。 [FEの登録](../../scripts/3ds/install-native.py) · [Azaharランチャー](../../scripts/3ds/plumos-azahar-launch)

初回スクロールの固定区間で35.15ms/仮想VBlankを測定した実行ファイルと、そのビルドで事前に記録した56,645ブロックのキャッシュを採用した。測定時と同じ独自レンダラーとCPU配置を使い、PICAの実行は同期のまま。ランチャーは署名済みランタイムに入れたサイズとROM先頭4KiBのSHA-256が一致した場合にキャッシュ経路を選ぶ。エミュレータは実行ファイルのビルドID、変換設定とゲスト命令を検証してから各ブロックを再利用する。キャッシュが付属しないROMは従来のAzahar SAで起動する。 [採用構成の測定](../../docs/validation/2026-12-06-rgds-3ds-native-cache-pica-worker.md)

キャッシュと実行ファイルは、署名済みの読み取り専用SquashFSに収録した。root所有のキャッシュディレクトリは0700、キャッシュは0600。test35のアップデートイメージは更新機構の前バージョンとして保持する。 [パッケージの生成](../../scripts/3ds-rgds-new/pack-native-release.sh) · インストール対象ファイルのハッシュ[^1]

## 実機の通常起動

署名とハッシュを本体のアップデーターで検証して更新を適用し、再起動後のtest36とマウント済みのファイルを照合した。通常のFE操作で日本版ゼルダを起動し、キャッシュ56,645ブロックの読み込みと実行時のキャッシュヒットをログで確認した。既存のスロット1を読み込むと、上の物理LCDにゲーム画面、下の物理LCDに地図が表示された。マリオカート7も従来のAzaharで起動し、元のスロット20を読み込めた。 更新ログ[^2] · ゼルダの起動ログ[^3] · マリオカート7の起動経路[^4]

目視確認用にFEへ戻し、ゼルダを選んだ状態にした。FEでAを押すと起動できる。前回と同じ区間から確認するには、起動後にRGメニューからスロット1を読み込む。 実機FEの選択状態[^5] · 既存ステートの上画面[^6] · 既存ステートの下画面[^7]

更新前、更新後、FEで2本を起動した後で、元のステート2件と対象ROM2本のSHA-256およびSD上のROM1,740件の一覧が一致した。 FE検証後の照合[^8]

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: インストール対象ファイルのハッシュ（`output/rgds-3ds-native-release/installed-files.sha256`）
[^2]: 更新ログ（`output/rgds-3ds-native-release/deploy.log`）
[^3]: ゼルダの起動ログ（`output/rgds-3ds-native-release/zelda-fe-launch.log`）
[^4]: マリオカート7の起動経路（`output/rgds-3ds-native-release/kart-fe-route.json`）
[^5]: 実機FEの選択状態（`output/rgds-3ds-native-release/fe-selection-upper.png`）
[^6]: 既存ステートの上画面（`output/rgds-3ds-native-release/zelda-installed-frame-upper-panel.png`）
[^7]: 既存ステートの下画面（`output/rgds-3ds-native-release/zelda-installed-frame-lower-panel.png`）
[^8]: FE検証後の照合（`output/rgds-3ds-native-release/preserved-after-fe.json`）
