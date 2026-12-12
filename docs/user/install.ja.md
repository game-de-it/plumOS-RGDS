# SDカードへの書き込みと初回起動

[English](install.md) · [ガイド目次](README.ja.md)

## 1. 書き込み前に用意するもの

- 8 GB以上の予備microSDカードとカードリーダー。OSとゲームを1枚に保存します。**書き込み先のカードは全消去されます。** 今使っているカードは保管してください。
- パソコンでSDカードにディスクイメージを書き込めるソフト（例：balenaEtcher）。
- [GitHub Releases](https://github.com/game-de-it/plumOS-RGDS/releases) の **v0.1.0 → Assets** にある次の2ファイル。両方をPCの同じフォルダに保存します。

| ファイル名 | 用途 |
| --- | --- |
| `plumOS-RGDS-v0.1.0.img.gz` | SDカードに書き込む圧縮イメージ |
| `plumOS-RGDS-v0.1.0.img.gz.sha256` | ダウンロードした圧縮イメージの照合用。PCで開きます。 |

`Source code` は開発用です。初回リリースに更新ZIPはありません。

## 2. ダウンロードを確認する

2ファイルを保存したフォルダでPowerShellまたはターミナルを開き、**展開前に**お使いのOSのコマンドを実行します。

| OS | コマンド |
| --- | --- |
| Windows（PowerShell） | `Get-FileHash .\plumOS-RGDS-v0.1.0.img.gz -Algorithm SHA256` |
| macOS | `shasum -a 256 -c plumOS-RGDS-v0.1.0.img.gz.sha256` |
| Linux | `sha256sum -c plumOS-RGDS-v0.1.0.img.gz.sha256` |

Windowsでは `Hash` 欄の64桁と、メモ帳で開いた `.sha256` ファイルの先頭64桁を比較します。英字の大文字・小文字は区別しません。macOS・Linuxでは `OK` が表示されれば一致です。不一致なら書き込まず、同じリリースから再ダウンロードしてください。

## 3. 書き込んで初回起動する

1. 書き込みソフトで `.img.gz` を選びます。圧縮形式に対応しない場合は、展開した `plumOS-RGDS-v0.1.0.img` を選びます。書き込み先の容量と名前を確認し、カード全体にイメージを書き込みます。通常のファイルコピーでは起動できません。
2. 書き込みが完了したらカードを安全に取り外します。PCがフォーマットを求めた場合は**キャンセル**します。
3. 電源を切ったRG DSにカードを入れて起動します。初回は利用者用の `PLUMOS` 領域を作成するため、ゲームを選ぶ画面（フロントエンド、以下FE）が表示されるまで電源を切らずに待ちます。ゲーム一覧は空で正常です。
4. **START → System Settings → Information** で `PLUMOS: 0.1.0` を確認します。
5. カードリーダーを使う場合は **START → Shutdown** で電源が切れてからカードを取り出し、PCで `PLUMOS` を開きます。カードを挿したまま[ネットワークやUSBで転送](network.ja.md)することもできます。

次は[ゲームとセーブ](storage.ja.md)で、ゲームを1本追加してみましょう。
