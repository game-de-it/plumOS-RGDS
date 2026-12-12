# トラブル時

[English](troubleshooting.md) · [ガイド目次](README.ja.md)

## PCでカードを開けない

- **`PLUMOS` が見えない** — 初回起動時に本体が作成します。FEが表示されたら **START → Shutdown** で電源を切り、カードをPCに接続し直します。フォーマットを求められたらキャンセルします。
- **大きなゲームだけコピーできない** — `PLUMOS` はFAT32のため、1ファイルが4 GiB以上だと保存できません。[対応システム](supported-systems.ja.md)で、その機種が対応する圧縮形式を確認します。

## ゲームを追加したのに遊べない

- **一覧に出ない** — [対応システム](supported-systems.ja.md)のフォルダと拡張子を確認します。例として `Sample.nes` は `PLUMOS/Roms/nes/` に置き、**START → UI Settings → Refresh TOP** で一覧を更新します。
- **一覧に出るが起動できない** — ゲーム一覧で **SELECT → CORES** を開き、選択中のコアに必要な[BIOS](bios.ja.md)を確認します。CDゲームでは `.cue` の各 `FILE` 行に記載されたファイル名と実際のトラック名を[照合](storage.ja.md#cdゲームと複数枚組の例)します。
- **3DSでAzaharが開く** — **SELECT → CORES** で `SA: POCKET-NATIVE` を選び、ゲーム専用フォルダに復号済みROMと[同じROMから作った `title.so`](../3ds-play.ja.md) があるか確認します。
- **セーブが見つからない** — 前回と同じエミュレーター・版を選び、[保存先の一覧](storage.ja.md#セーブとバックアップ)を確認します。設定やデータの削除は避けてください。

## 更新や起動ができない

- **更新を拒否される** — [更新用の3ファイル](updates.ja.md)が同じZIPから展開され、`PLUMOS/Updates/` 直下にあることを確認します。同じランタイムは再適用できません。
- **電源を入れてもFEが開かない** — セーブのあるカードは保管します。ログがあれば `PLUMOS/Logs/plumOS-RGDS-boot.log` を確認し、別のカードで[チェックサムを照合して書き込み](install.ja.md)を試します。
