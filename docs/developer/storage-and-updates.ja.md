# ストレージ・更新試験・復旧

[English](storage-and-updates.md) · [ガイド目次](README.ja.md)

## 更新前に記録するもの

予備カードに検証対象のIMGを書き込み、初回起動を済ませます。検証用ゲームを起動し、ゲーム内でセーブしてFEへ戻ります。USB ADBで次を実行し、Systemとランタイムの版、出荷時のランタイムのSHA-256を記録します。検証用ROMとセーブも[保存先](../user/storage.ja.md)でファイルごとにSHA-256を記録してください。

```sh
adb shell 'cat /etc/os-release /run/plumos-rgds/emulators/VERSION'
adb shell 'sha256sum /usr/lib/plumos-rgds/emulators.squashfs'
```

## 署名付き試験版の適用と照合

同じ試験ビルドの `plumOS-RGDS-runtime.squashfs`、`plumOS-RGDS-runtime.sha256`、`plumOS-RGDS-runtime.sig` を [利用者向けの更新手順](../user/updates.ja.md)に従って `PLUMOS/Updates/` に置き、**START → System Settings → System Update** を実行します。再起動してFEが表示されたら、次のコマンドで確認します。

```sh
adb shell 'cat /etc/os-release /run/plumos-rgds/emulators/VERSION'
adb shell 'sha256sum /storage/plumos-rgds/emulators.squashfs /storage/plumos-rgds/emulators.squashfs.previous'
```

初回更新では、Systemは元の版、ランタイムは試験版になります。先頭のハッシュは試験版 `.sha256` の先頭64桁、`.previous` のハッシュは先ほど記録した出荷時の値と一致することを確認します。ゲームを再開する前にROMとセーブを再照合し、最後にセーブをロードします。

## 復旧

準備済みの更新ファイルが破損している場合は旧ランタイムで起動できます。カードが起動しない場合はセーブ回収用に保管し、別のカードに検証済みIMGを書き込みます。カーネル・ブート資材・Systemの変更には新しいIMGを使用します。
