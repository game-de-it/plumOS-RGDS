# RGDS Azahar SAの下LCD整数2倍と30 FPS出力

## 下LCDの整数2倍

RGメニューの `Integer scaling` をオンにすると、上LCDは400×240を等倍で中央に、下LCDは320×240を640×480にして全面に表示する。Azaharの内部描画は1倍。Vulkanが下画面だけを最近傍で2倍にし、640×720の共有フレームバッファからKMSが上下をそれぞれ1:1で出力する。通常表示へ切り替えた際は従来の640×480のフレームバッファを使う。KMSは提示されたフレームバッファの寸法から切り出し位置を決めるため、切り替え前後のバッファが同じIDを再利用しても各画面の寸法が一致する。

上下LCDをADBで取得し、下LCDの全76,800個の2×2ブロックで、各ブロック内の4画素の色が一致した。下LCDのタッチは全面から320×240に変換する。同じ座標への再タップでevdevが位置イベントを省略した場合は、接触スロットの座標を取得する。マリオカート7のポーズメニューで、下LCDの「ゲームをつづける」をタップしてレースを再開できた。通常表示への切り替えも確認した。整数2倍の下LCD[^1] · 上下LCDのKMS状態[^2]

## 30 FPS時の画面

test33のマリオカート7では、30 FPSオン時に下LCDにも上のレース画面が表示された。同じポーズ場面でオフにすると、下LCDは地図とポーズメニューに戻った。従来の30 FPSはPICAの描画コマンドを周期的に省いていたため、ゲームによる画面描画や描画結果の再利用まで変えていた。修正版ではPICAは通常どおり処理し、完成したフレームの上下LCDへの提示だけを30 FPSに制限する。メニュー名は `LCD 30 FPS`。test33の異常時[^3] · test33の30 FPSオフ[^4]

マリオカート7の同じポーズ場面を再読込し、修正版の30 FPSオンとオフで下LCDに地図とメニューが表示されることを確認した。オンと整数2倍を併用したレース中の6.002秒で、上LCD 29.855fps、下LCD 29.859fpsだった。実機操作ログ[^5] · レース中の提示間隔[^6]

ゼルダでも30 FPSオンで上下にゲーム画面と地図を出力し、下LCDの2倍画像を間引いて得た320×240の画像は通常表示の元画像と画素単位で一致した。下LCDのアイテムボタンをタップして画面を切り替えられた。ゼルダの上下LCDのKMS状態[^7] · タップ後の下LCD[^8]

マリオカート7の検証前のポーズ場面は、空いていたスロット20に保存した。試験ではコピーを読み込んだ。ゼルダの元のスロット01とマリオカート7の退避スロット20は試験前後でSHA-256が一致した。

署名済みtest34を実機に適用し、再起動後のFEとマリオカート7のAzahar SA起動経路を確認した。検証中に使わなかったユーザー側の整数スケーリング設定も保持された。SD上の既存ROM 1,740件のパスと3DS ROM 3本のSHA-256を照合した。適用と照合ログ[^9] · FE起動経路と設定の照合[^10]

## 開発環境の記録

脚注のパスは試験当時の開発環境で、リポジトリのルートを基準にしています。これらのログ、画像、生成物はGitHubと配布IMGには含まれません。

[^1]: 整数2倍の下LCD（`output/rgds-3ds-display/kart-integer-30on-frame-lower-panel.png`）
[^2]: 上下LCDのKMS状態（`output/rgds-3ds-display/kart-integer-30on-frame-kms.txt`）
[^3]: test33の異常時（`output/rgds-3ds-display/test33-kart-user-frame-lower-panel.png`）
[^4]: test33の30 FPSオフ（`output/rgds-3ds-display/test33-kart-30off-frame-lower-panel.png`）
[^5]: 実機操作ログ（`output/rgds-3ds-display/verify.log`）
[^6]: レース中の提示間隔（`output/rgds-3ds-display/kart-race-30on-drm.json`）
[^7]: ゼルダの上下LCDのKMS状態（`output/rgds-3ds-display/zelda-integer-30on-frame-kms.txt`）
[^8]: タップ後の下LCD（`output/rgds-3ds-display/zelda-touch-items-frame-lower-panel.png`）
[^9]: 適用と照合ログ（`output/rgds-3ds-display/deploy.log`）
[^10]: FE起動経路と設定の照合（`output/rgds-3ds-display/test34-fe-route.txt`）
