# ストレージ・更新試験・復旧

[English](storage-and-updates.md) · [ガイド目次](README.ja.md)

## 試験パッケージの適用と起動

対象のRG DS用IMGを書き込んだ予備カードを使います。正しいパッケージを用意し、**System Update**で次回起動用に準備します。[更新の操作手順](../user/updates.ja.md)

## 更新後の確認

ADBで `/etc/os-release`、`/run/plumos-rgds/emulators/VERSION`、FEの起動状態を確認し、適用済み・退避済みのランタイムのハッシュを照合します。PLUMOSと検証用の保存データが読み出せることも確認します。

## 復旧

準備済みの更新ファイルが破損している場合は旧ランタイムで起動できます。カードが起動しない場合はセーブ回収用に保管し、別のカードに検証済みIMGを書き込みます。カーネル・ブート資材・Systemの変更には新しいIMGを使用します。
