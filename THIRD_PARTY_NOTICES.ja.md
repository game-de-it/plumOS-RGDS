# plumOS-RGDSの第三者ライセンス

[English](THIRD_PARTY_NOTICES.md) · [README](README.ja.md)

[MITライセンス](LICENSE)の対象は、plumOS-RGDSが独自に作成したコードと文書です。既存のソースやその改変部分、移植したコード、バイナリ、ライブラリ、フォント、画像、ロゴ、ゲーム画面などは、それぞれの権利者の条件に従います。ファイル内に個別の著作権表示や `SPDX-License-Identifier` がある場合は、その表示を参照してください。配布IMG全体をMITの条件だけで再配布できるわけではありません。

## v0.1.0でライセンスを確認する方法

[本体へSFTPで接続](docs/user/network.ja.md)し、リモート側のパス欄に `/run/plumos-rgds/emulators/` を入力します。表のパスはこのフォルダからの相対パスです。例えばRetroArchの本文は `/run/plumos-rgds/emulators/licenses/RetroArch-COPYING` です。リンクはGitHubで開けます。

| 主なコンポーネント | 同梱文書または参照先 |
| --- | --- |
| RetroArch / PicoArch | `licenses/RetroArch-COPYING` · `licenses/RetroArch-Assets-COPYING` · `licenses/picoarch-LICENSE` |
| MAME 2010 | `licenses/mame2010.LICENSE` · [MAME 0.139](https://github.com/libretro/mame2010-libretro/blob/9c8fd0918d20fabcd0d9697a3b7adc92a46b1628/docs/license.txt) |
| Nintendo DS | `licenses/melonds.LICENSE` · `licenses/dsperate-LICENSE` · `licenses/drastic-upstream-NOTICE.txt` · `licenses/drastic64-LICENSE.txt` · `licenses/superdrastic-LICENSE` · `licenses/superdrastic-THIRD_PARTY.md` |
| Nintendo 3DS | `licenses/azahar-LICENSE` · `licenses/pocket-native-LICENSE` · [Pocket Native v0.6.6](docs/licenses/pocket-native-0.6.6.txt) · [Pocket Native credits](https://github.com/whovian64/pocket-native/blob/v0.6.6/CREDITS.md) |
| YabaSanshiro-Pirry | `emulator/standalone/yabasanshiro-pirry/COPYING.txt` |
| PPSSPP 1.20.4 / 2.0 | `licenses/ppsspp-LICENSE.txt` · `emulator/standalone/ppsspp-2.0/licenses/` |
| ARMSX2 | `emulator/standalone/armsx2/licenses/` · `emulator/standalone/armsx2/resources/` |
| MaliSX2 / Vulkan | `emulator/standalone/ppsspp/vulkan/licenses/` |
| Arm Mali (Pocket Native) | `emulator/standalone/pocket-native/gles/END_USER_LICENCE_AGREEMENT.txt` |
| CRT-Pi / GBA Native LCD / MGB Native LCD | `share/retroarch/shaders/crt/LICENSE` · `share/retroarch/shaders/gba-native-lcd/LICENSE` · `share/retroarch/shaders/mgb-native-lcd/LICENSE` |
| PortMaster / Python / Pyxel | `apps/portmaster/upstream/PortMaster/licenses/` · `apps/python/lib/python3.11/LICENSE.txt` · `apps/pyxel/site/` |
| SSH / SFTP / FTP / Samba | `share/rgds-network/licenses/` |

## その他のコンポーネントと再配布

- 各コアの条件は異なります。[対応システム](docs/user/supported-systems.ja.md)でコア名を確認し、同梱の `licenses/` と、使用した版の配布元のライセンスを参照してください。MAME 2010には商用利用の制限があります。
- Anbernic公式IMG由来のブートローダー、カーネル、デバイスツリー、ドライバー、ファームウェアについては[基本設計](docs/plumos-rgds-design.md)で出所を確認し、各配布元の条件を参照してください。
- [Pocket Native v0.6.6のロゴ条項](docs/licenses/pocket-native-0.6.6.txt)では、ロゴとアイコンにコードとは別の条件を定めています。派生版での使用には作者の書面承認が必要です。承認がない場合は、実行ファイルに組み込まれたロゴも独自のものに差し替えてください。plumOS-RGDS v0.1.0のシェーダー準備画面にはplumOSのロゴを使用しています。
- DraSticの実行ファイルと連携用コードには別々の条件があります。ARMSX2のゲームパッチ集 `patches.zip` については、第三者のIMGへの再配布を一括で許諾する条件を確認できていません。[収録版の出所と確認状況](docs/plumos-rgds-design.md#playstation-2のゲームパッチ)
- 表にないものも含め、再配布の前に各版のライセンス本文と、著作権表示・対応ソースの提供・個別許諾などの条件を確認してください。この一覧は配布許諾の代わりにはなりません。
