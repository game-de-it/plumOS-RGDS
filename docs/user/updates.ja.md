# アップデート

[English](updates.md) · [ガイド目次](README.ja.md)

**v0.1.0を初めて導入する方は[SDカードへの書き込み](install.ja.md)に進んでください。** 初回リリースに更新ZIPはありません。`.img.gz.sha256` はPCで圧縮イメージを照合するためのファイルです。

## 署名付きランタイムの更新

1. 今後、[Releases](https://github.com/game-de-it/plumOS-RGDS/releases) に **RG DS用の署名付きランタイム更新ZIP** が提供されたときに使う手順です。ゲームを終了して[セーブをバックアップ](storage.ja.md#セーブとバックアップ)し、PCで更新ZIPを展開します。
2. ZIPの `Updates` フォルダにある次の3ファイルを、SDカードの `PLUMOS/Updates/` の直下に置きます。`Updates` がなければ `Roms` と同じ階層に作ります。`Updates/Updates/` と二重にせず、ファイル名は変更しません。

   ```text
   plumOS-RGDS-runtime.squashfs
   plumOS-RGDS-runtime.sha256
   plumOS-RGDS-runtime.sig
   ```

3. カードを取り出して転送した場合はRG DSに戻して起動します。**START → System Settings → System Update** を選びます。ファイル検証、更新の準備、自動再起動が終わるまで電源を維持してください。更新直後の起動はランタイムの切り替えで時間がかかる場合があります。
4. **System Settings → Information** でSystemとランタイムのバージョンを確認します。ランタイム更新はFEとエミュレーターの一式が対象です。Systemには書き込んだ元のIMGのバージョンが表示されます。

## 新しいSystem IMGの書き込み

カーネル・ブート・Systemを更新する場合はカードをバックアップしてから、[IMGの書き込み手順](install.ja.md)に従います。
