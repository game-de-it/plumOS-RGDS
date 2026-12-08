# RGDS test33のAzahar SAメニュー

## ステートセーブ20スロット

3DSの `SA: AZAHAR` を起動して、RGボタンを単押しする。`Save state` または `Load state` の行で十字キーの左右を押すと、01〜20の共通スロット番号を変更できる。端では01と20を行き来する。Aで実行し、画面上の通知に対象スロットを表示する。

新規または更新したステートはSDカードのデータ領域にある `Saves/azahar-standalone/states` に、タイトルIDとスロット番号別に保存する。新しい保存先に対象スロットが無い場合は従来の保存先を読む。以前のステートを移動する作業は不要。実機の従来の保存先は試験前に空きが約1MBで、ゼルダの既存スロット1は約24MBだった。

## 整数スケーリング

RGメニューの `Integer scaling` をAで切り替え、BまたはRGでゲームに戻る。オンにすると640×480の物理LCDそれぞれの中央に、上は400×240、下は320×240の等倍で表示する。上下ともKMSの入力と出力の寸法が同じなので、表示時の拡大補間を使わない。下LCDのタッチは表示範囲に合わせ、余白のタップを除外する。切り替えはAzaharの次回起動でも引き継ぐ。オフにすると従来の拡大表示へ戻る。

## Exit

RGメニューの終了項目は `Exit`。Aで選ぶとエミュレーターを終了してFEに戻る。

## ADBでの実機検証

ゼルダをFEから起動し、既存のスロット01を読み込んだ。SDの検証用ディレクトリでスロット02と20に別々に保存・読込できた。スロット20を選んだメニューの表示と、`Exit` 選択後のFE復帰を確認した。[実機操作ログ](../../output/rgds-3ds-features/verify-controls.log) · [スロット20の画面](../../output/rgds-3ds-features/slot-20-saved-menu-upper.png)

整数スケーリングのオン時は上LCDの描画先が400×240+120+120、下LCDが320×240+160+120だった。下LCDの表示領域内のタップで地図からアイテム画面に遷移し、余白へのタップでは地図が表示されたままだった。Azaharの終了・再起動後にオン設定が引き継がれ、オフで通常の拡大表示に戻った。[KMS状態](../../output/rgds-3ds-features/integer-geometry.txt) · [タッチ後の下LCD](../../output/rgds-3ds-features/items-touch-frame-lower-panel.png) · [設定保持のログ](../../output/rgds-3ds-features/verify.log)

署名済みのtest33を実機に適用し、再起動後のFEとAzahar SAの起動経路を確認した。実行ファイル、元のスロット01、検証対象の3DS ROM 3本はSHA-256で照合し、SD上の既存ROM 1,740件のパスを確認した。[適用と照合ログ](../../output/rgds-3ds-features/deploy.log) · [FE起動経路](../../output/rgds-3ds-features/test33-fe-route.txt)
