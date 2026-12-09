# RG DSの未確認システムの起動試験

2026年12月9日（JST）。test60の実機表で起動済みの記録がなかったシステムを過去の記録と照合した。DOS、EasyRPG、ScummVM、Ports、MSX、Cannonball、Cave Storyには、以前のRG DSで起動した記録があった。

今回はPyxel音声修正を適用したRG DSで、カタログの既定コアを使った。FEのROM読み込み結果に試験データが載ることを確認し、FEが実行する起動コマンドに試験対象を順番に渡した。ADBで上画面を捕捉し、短時間のDRM更新とALSAの状態を記録した。ALSAの再生位置が進んだ場合も、ゲーム音の有無や聴感上の音飛びは別に確認が必要。DRM更新頻度をゲーム内FPSとして評価していない。

| システム | 試験データ | 実機で確認した範囲 |
| --- | --- | --- |
| Mega Duck | Max Pirate | タイトル画面とALSAの再生位置を確認。 [配布元](https://github.com/bbbbbr/MaxPirate_megaduck/tree/megaduck/build/duck) |
| WonderSwan Color | Final Fantasy | タイトル画面とALSAの再生位置を確認。 |
| TIC-80 | 表示用の自作カートリッジ | 画面の描画と更新、ALSAの再生位置を確認。 |
| Vectrex | E-SRG | 起動画面のベクター描画とALSAの再生位置を確認。 [配布元](https://github.com/emmulator/vectrex-e-srg/releases) |
| Arduboy | Hello, Commander | タイトル後の表示とALSAの再生位置を確認。 [配布元](https://github.com/felipemanga/HelloCommander/releases/tag/v0.5) |
| Dreamcast VMU | SoundDemo | アプリの選択画面を確認。再試験でもALSAの再生位置は進まず、デモ音声は未確認。 [配布元](https://github.com/gyrovorbis/sound-demo) |
| PuzzleScript | 箱押しの自作パズル | タイトル画面とALSAの再生位置を確認。 |
| Wolfenstein 3D | 公式シェアウェア v1.4 | システムファイル不足で起動時に終了した。`ecwolf.pk3` をSDの `BIOS/` に追加した後、タイトル画面とALSAの再生位置を確認。 [必要ファイル](../user/bios.ja.md) |
| X68000 | Human68k 3.02 | BIOSを配置し、OSの起動表示を確認。ゲームは今回の範囲外。 [試験ディスクの出所](https://github.com/uraraworks/WebX68k) |
| ZX81 | Basic.p、WRX.p | コアは動作し、ALSAの再生位置も進んだ。捕捉した画面は黒のまま。 |
| Elektronika BK | BIOS起動用の自作ファイル | BIOSの読み込みとALSAの再生位置を確認。捕捉の終盤は黒画面で、プログラムの動作は未確認。 |
| Rick Dangerous | XRickの配布データ | タイトル画面とALSAの再生位置を確認。 |
| Sharp X1 | MINI-DOS X1 | BIOSを配置し、OSの起動とプロンプト表示を確認。ゲームは今回の範囲外。 [配布元](https://github.com/autumn009/mini-dos) |
| Palm OS | HardBall.prc | Palm OSの標準アプリ画面とALSAの再生位置を確認。HardBallのプレイは未確認。 |
| Super Bros War | Super Cat Wars LITE | `.game` を `gfx/` やマップと同じディレクトリに置いたところ、メニュー表示とALSAの再生位置を確認した。起動直後にALSAのXRUNを1回記録した。 [Libretro配布データ](https://bot.libretro.com/assets/cores/Super%20Bros%20War/Super%20Cat%20Wars%20LITE.zip) |

Daphneは対応する映像とゲームROMの組、FlashbackはREminiscence用のゲームデータを確保できず、実機起動は未試験。既存ROMとセーブのファイル一覧・サイズを保持し、今回追加した検証用データはSDに残した。
