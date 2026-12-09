# アップデート

[English](updates.md) · [ガイド目次](README.ja.md)

## 署名付きランタイムの更新

1. **RG DS用**の署名付き更新ZIPを入手して展開します。
2. ZIPの `Updates` フォルダにある次の3ファイルを、SDカードの `PLUMOS/Updates/` の直下に置きます。大文字・小文字を含め、ファイル名はそのままにします。

   ```text
   plumOS-RGDS-runtime.squashfs
   plumOS-RGDS-runtime.sha256
   plumOS-RGDS-runtime.sig
   ```

3. **START → System Settings → System Update** を選びます。ファイル検証、更新の準備、自動再起動が終わるまで電源を維持してください。更新直後の起動はランタイムの切り替えで時間がかかる場合があります。
4. **System Settings → Information** でSystemとランタイムのバージョンを確認します。ランタイム更新はFEとエミュレーターの一式が対象です。Systemには書き込んだ元のIMGのバージョンが表示されます。

## 新しいSystem IMGの書き込み

カーネル・ブート・Systemを更新する場合はカードをバックアップしてから、[IMGの書き込み手順](install.ja.md)に従います。
