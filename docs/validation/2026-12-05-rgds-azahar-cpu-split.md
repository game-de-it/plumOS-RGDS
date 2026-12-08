# Azahar SAのスクロール再通過時のCPU負荷

## RGDSでの測定条件

MaliSX2 Vulkan、内部解像度1倍、上下の物理LCD、`Game 30 FPS: On`で『ゼルダの伝説 神々のトライフォース2』をUSB ADB経由で操作した。ビルドごとにコピーしたスロット1を起動直後に1度だけ読み込んだ。同じプロセスで川沿いの境界を左へ約3.25秒、以降は右・左へ約4秒ずつ、合計7回通った。比較にはJIT生成がほぼ終わった3〜7回目を使った。[基準版の上下LCD連続キャプチャ](../../output/rgds-3ds-cpusplit/baseline-3-overview.png)

ゲーム速度は、単調時計で区切った操作時間に発生した仮想VBlankを、3DSの基準59.8261 Hzと比較した。FPSは物理LCDごとのDRMフリップから算出した。Azahar主スレッドは1.992 GHzで測定した。

## キャッシュ済みゲストCPU実行とPICAコマンド処理

主スレッドのCPU時間を `CLOCK_THREAD_CPUTIME_ID` で計測した。ゲストCPUの区間にはDynarmicの実行と関連するランタイム処理を含む。PICAのコマンドリスト処理、メモリ転送、画面提出は、入れ子になった呼び出しのCPU時間を内側の処理へ割り当てた。GPU上の実行時間やVulkanの別スレッドのCPU時間は表の集計対象外。

| 主スレッドの処理 | test32のCPU時間比率 | 仮想VBlankあたりのCPU時間 |
|---|---:|---:|
| ゲストCPU実行 | 64.26% | 13.13 ms |
| PICAコマンド処理 | 23.96% | 4.90 ms |
| メモリ転送 | 1.05% | 0.21 ms |
| 画面提出 | 1.24% | 0.25 ms |
| ほか | 9.49% | 1.94 ms |

再通過中のゲストCPU実行はPICA処理の2.68倍だった。再通過5回のJIT生成は合計38ブロック、4.07 msで、ゲストCPUの区間は主にキャッシュ済みコードの実行だった。基準版の上LCDは23.10fps、下LCDは23.05fps、ゲーム速度は77.8%だった。[基準版の7回分の測定結果](../../output/rgds-3ds-cpusplit/baseline-split.json)

## ゲストRAMの直接読み出し

通常のゲストRAMをホストの読み出し専用アドレス空間に割り当て、Dynarmicのメモリ読み出しからページテーブル参照を省く試作を比較した。書き込み、GPUと共有する領域、未割り当て領域は既存の処理を通る。実機のSDLがメモリアクセスの復帰処理を上書きしていたため、試験版では起動時に `SDL_NO_SIGNAL_HANDLERS=1` を設定した。[DynarmicのA32設定](https://github.com/azahar-emu/dynarmic/blob/a46601580d5512d324104f985b5f0209dc980ddc/src/dynarmic/interface/A32/config.h) · [SDL2の設定](https://wiki.libsdl.org/SDL2/SDL_HINT_NO_SIGNAL_HANDLERS)

| ビルド | 初回 上LCD FPS | 再通過 上 / 下LCD FPS | 再通過 ゲーム速度 | 再通過 ゲストCPU時間 / 仮想VBlank |
|---|---:|---:|---:|---:|
| test32計測版 | 11.90 | 23.10 / 23.05 | 77.8% | 13.13 ms |
| 直接読み出し試作 | 6.73 | 24.12 / 24.12 | 80.4% | 12.86 ms |
| アドレスを確認してから直接読み出し | 10.39 | 21.45 / 21.40 | 72.3% | 14.51 ms |

直接読み出しでは再通過5回すべてで上LCDのFPSが上がり、平均で1.02fps改善した。初回は通常経路へ戻る際にJITブロックの無効化が9,397回発生し、JIT生成時間が1622.34 msから2122.51 msに増えた。[直接読み出し版の7回分の測定結果](../../output/rgds-3ds-cpusplit/fastmem-fixed-split.json) · [同じ境界の上下LCD連続キャプチャ](../../output/rgds-3ds-cpusplit/fastmem-fixed-3-overview.png)

読み出し先のアドレス範囲を確認してから直接読み出す試作では、初回通過中のJITブロックの無効化が0回になり、JIT生成時間は1673.31 msまで戻った。各読み出しに検査を加えたことで、再通過時のゲストCPU時間は14.51 msまで増えた。30fpsまでの差と初回の低下が残ったため、試験後は実機のバインドマウントを解除し、配布済みのtest32に戻した。[アドレス確認版の7回分の測定結果](../../output/rgds-3ds-cpusplit/guarded-split.json)

## 上下LCDと保存データ

全21回の通過で上下LCDを連続取得した。上LCDにはゲーム画面、下LCDには地図が表示され、以前のスクロール時のように地図が上LCDに現れたサンプルは0件だった。[アドレス確認版の上下LCD連続キャプチャ](../../output/rgds-3ds-cpusplit/guarded-3-overview.png)

試験後にtest32の実行ファイル、元のスロット1のSHA-256、元のROM 1,740件のパス、3DSのROM 3本のSHA-256を照合した。[保存データとROMの照合](../../output/rgds-3ds-cpusplit/preservation.log)
