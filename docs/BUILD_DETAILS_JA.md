# コンパイル詳細 (BUILD DETAILS)

この文書は、IchigoJam RP2040-Zero 版 (NeoJam) ファームウェアの
**詳細なビルド構成、オプション、検証方法**をまとめたものです。
初心者向けの手順は [BUILD_JA.md](BUILD_JA.md) を参照してください。

---

## 1. 対象ボードとツールチェーン

| 項目 | 内容 |
|---|---|
| ボード | Waveshare RP2040-Zero (`waveshare_rp2040_zero`) |
| MCU | Raspberry Pi RP2040 (133MHz デュアルコア Cortex-M0+) |
| フラッシュ | 2MB (QSPI) |
| UART | UART0 = GP0 (TX) / GP1 (RX)、115200 bps |
| NTSC 映像 | GP3 出力 (コンポジット、外部 75Ω+560pF 回路経由) |
| 内蔵 WS2812 | GP16 |
| コンパイラ | Arm GNU Toolchain (`arm-none-eabi-gcc`) 10.3 以降 |
| ビルドシステム | CMake 3.13 以降 |

---

## 2. 依存ライブラリとバージョン

| ライブラリ | バージョン / コミット | 備考 |
|---|---|---|
| pico-sdk | 2.3.1 (`079c6f3`) | サブモジュール `lib/tinyusb` 等を含めて取得 |
| pico-extras | `52fd7a7` | `pico-sdk` と同じディレクトリに隣接配置 |
| TinyUSB | pico-sdk 同梱 | 必ず `patches/tinyusb_osal_task_delay.patch` を適用 |

### TinyUSB パッチの理由

60Hz タイマー割り込み (ISR) 内で TinyUSB の `tuh_task()` を呼ぶ際、
`osal_task_delay()` が `sleep_ms()` 系の待ちを使うと ISR 内で異常動作するため、
busy-loop 版に置き換えるパッチを当てています。
未適用の場合、CMake 構成時に以下のエラーで停止します。

```
TinyUSBのosal_pico.hに patches/tinyusb_osal_task_delay.patch が適用されていません
```

---

## 3. ソースコード構成

```
NEOJAM-compiler/
├── CMakeLists.txt              # ファームウェアのビルド定義
├── memmap_ichigojam_p.ld       # リンカスクリプト (SCRATCH_Y 16KB 拡張)
├── pico_sdk_import.cmake       # pico-sdk 自動探索
├── pico_extras_import.cmake    # pico-extras 自動探索
├── patches/
│   └── tinyusb_osal_task_delay.patch
├── src/
│   ├── main.c                  # エントリポイント、メインループ
│   ├── all_includes.h          # 全ヘッダ一括 include
│   ├── init.h                  # 60Hz タイマー ISR、NTSC 初期化
│   ├── system.h                # WAIT/SLEEP/RESET 等
│   ├── keyboard.h              # キーバッファ、USB ホストポンプ
│   ├── storage.h               # フラッシュ SAVE/LOAD、診断ログ
│   ├── sound.h                 # PSG コア1制御、フラッシュ委譲
│   ├── exec_compiler.h         # EXEC (BASIC→Thumb ネイティブコンパイラ)
│   ├── video/
│   │   ├── ntscv_core.c        # PWM+DMA NTSC エンジン
│   │   ├── ntscv_palette.c     # 色パレット
│   │   └── ntscv_render.c      # 走査線レンダリング
│   ├── ws2812.pio              # WS.LED 用 PIO アセンブリ
│   └── hc595.pio               # HC595 用 PIO アセンブリ
├── IchigoJam_BASIC/            # BASIC インタプリタ本体
├── tests/
│   ├── host_repro/             # 実機経路ホスト再現テスト
│   └── host_test/              # EXEC コンパイラ ホスト検証ハーネス
└── NEOJAM_exec_uf2/            # 配布用 UF2 配置先
    └── IchigoJam_RP2040Zero_exec.uf2
```

---

## 4. 主要なビルド定義

### 4.1 `src/main.c` 先頭のビルド識別子

```c
#define IJB_PICO_NO_PRINT   // printf を無効化
#define IJB_BUILD 1         // EXEC 版識別子 (VER() = 16131)
#define IJB_VER 161         // IchigoJam バージョン 1.6.1
```

- `IJB_BUILD=1` の EXEC 版では `VER()` が `16131` を返します。
- `IJB_PICO_NO_PRINT` により `printf` はプリプロセス段階で消去されます。

### 4.2 リンカスクリプト

`pico_set_linker_script()` で `memmap_ichigojam_p.ld` を指定しています。
主な目的は **SCRATCH_Y (core0 スタック領域) を 16KB に拡大** し、
複雑な BASIC 式の再帰的評価によるスタック溢れを防ぐことです。

### 4.3 リンクする pico-sdk ライブラリ

```cmake
target_link_libraries(IchigoJam_RP2040Zero PUBLIC
    pico_stdlib
    pico_util
    pico_multicore
    tinyusb_host
    tinyusb_board
    hardware_flash
    hardware_watchdog
    hardware_adc
    hardware_pwm
    hardware_dma
    hardware_i2c
    hardware_spi
    hardware_sleep
    hardware_pio
)
```

`stdio` は UART のみ有効 (`pico_enable_stdio_uart`) で、USB-CDC は無効です。

---

## 5. ビルド手順

### 5.1 初回ビルド

```sh
export PICO_SDK_PATH=$PWD/pico-sdk
export PICO_EXTRAS_PATH=$PWD/pico-extras   # 隣接配置の場合は自動認識されるため省略可
cmake -B build
cmake --build build -j4
```

成功時の出力例:

```
[100%] Built target IchigoJam_RP2040Zero
```

### 5.2 増分ビルド

```sh
cmake --build build -j4
```

### 5.3 クリーンビルド

```sh
rm -rf build
cmake -B build -DPICO_SDK_PATH=$PWD/pico-sdk
cmake --build build -j4
```

---

## 6. ビルド時オプション

### 6.1 信号プリセット (`NTSCV_SIG_PRESET`)

NTSC 信号構造を切り替えます。

```sh
cmake -B build -DNTSCV_SIG_PRESET=1
cmake --build build
```

| 値 | 信号 | 説明 |
|---|---|---|
| 0 (既定) | S_D | 525 ライン真インターレース・規格 EQ/SERR 同期 @157.5MHz (標準 NTSC 59.94006Hz) |
| 1 | S_A | 262 ライン プログレッシブ・元ドライバ再現 (60.1205Hz) |
| 2 | S_B | S_A + 規格 EQ/SERR 同期 |
| 3 | S_C | S_D 構造の旧クロック版 (60.006Hz) |

### 6.2 起動時テストパターン (`NTSCV_BOOT_TESTPATTERN`)

起動直後に SMPTE カラーバーまたはグリッドを表示します。

```sh
cmake -B build -DNTSCV_BOOT_TESTPATTERN=1   # カラーバー
cmake -B build -DNTSCV_BOOT_TESTPATTERN=2   # グリッド
```

### 6.3 DMA 合成合流デバッグ (`NTSCV_MERGE_DEBUG`)

画面右上に DMA 合成の割り込み合流回数を 16 進 4 桁で表示します。
数値が増え続けると合成が間に合っていないことを示します。

```sh
cmake -B build -DNTSCV_MERGE_DEBUG=1
```

### 6.4 グレースケールテスト (`NTSCV_COLOR_GRAYTEST`)

テキスト用パレットの色差変調を除去し、各色を平均レベル一色にします。
ドット欠けが色差変調由来かを切り分ける際に使用します。

```sh
cmake -B build -DNTSCV_COLOR_GRAYTEST=1
```

### 6.5 診断ログ有効化 (`IJB_DIAG`)

通常ビルドでは `diag_log` / `diag_log_hex` は空マクロ化され、
シリアル出力は一切行われません。デバッグ時に以下のように定義するとログが有効になります。

```sh
cmake -B build -DCMAKE_C_FLAGS="-DIJB_DIAG"
cmake --build build
```

---

## 7. ビルド成果物

`cmake --build build` 成功後、`build/` 以下に以下が生成されます。

| ファイル | 用途 |
|---|---|
| `IchigoJam_RP2040Zero.uf2` | ボード書き込み用 (UF2 フォーマット) |
| `IchigoJam_RP2040Zero.elf` | デバッガ / GDB 用 |
| `IchigoJam_RP2040Zero.bin` | 生バイナリ |
| `IchigoJam_RP2040Zero.hex` | Intel HEX |
| `IchigoJam_RP2040Zero.map` | シンボルマップ (メモリ配置確認用) |
| `IchigoJam_RP2040Zero.dis` | 逆アセンブルリスト |

配布用 UF2 は以下にコピーして管理しています。

```sh
cp build/IchigoJam_RP2040Zero.uf2 NEOJAM_exec_uf2/IchigoJam_RP2040Zero_exec.uf2
```

---

## 8. ホスト検証ビルド

実機なしで EXEC コンパイラや BASIC 経路を検証するためのホストビルドです。

### 8.1 実機経路ホスト再現テスト (`tests/host_repro`)

フォークした `IchigoJam_BASIC/main.c` + 本物の `src/exec_compiler.h` +
Thumb-1 エミュレータを x86-64 Linux 上でビルドします。

```sh
cd tests/host_repro
gcc -O0 -g -w -std=gnu11 -funsigned-char -I ../.. -I platsrc -I ../../src \
    ijexec_test.c -o ijexec_test
./ijexec_test
```

`-funsigned-char` は必須です。ARM の `char` は unsigned ですが、x86 の既定は signed であるため、
比較命令などで誤った結果になります。

### 8.2 EXEC コンパイラ ホストハーネス (`tests/host_test`)

`src/exec_compiler.h` が生成する Thumb-1 コードをエミュレータで実行し、
変数の最終値を検証する回帰テストです。

```sh
cd tests/host_test
gcc -O1 -g -w -I../../src -I../../IchigoJam_BASIC harness.c -o harness
./harness
```

デバッグ用に以下の環境変数が利用できます。

| 環境変数 | 効果 |
|---|---|
| `EMU_TRACE=1` | 命令トレースを出力 |
| `EMU_TRACE_N=数` | 指定回数の命令トレース |
| `EMU_SP=1` | push/pop トレース |

---

## 9. ビルド時の注意事項

- `PICO_SDK_PATH` を設定せずに `cmake -B build` を実行すると、
  pico-sdk の場所を尋ねるエラーになります。
- Windows では `export` の代わりに `set PICO_SDK_PATH=%CD%\pico-sdk` を使用してください。
- pico-sdk のバージョンが違うと、API 互換性でビルドエラーになることがあります。
  必ず `git checkout 079c6f3` で指定コミットを使用してください。
- `build` ディレクトリを削除すると、2 回目以降の増分ビルドキャッシュも失われ、
  初回からのフルビルドになります。

---

## 10. 参照

- 初心者向けビルド手順: [BUILD_JA.md](BUILD_JA.md)
- Docker ビルド手順: [BUILD_DOCKER_JA.md](BUILD_DOCKER_JA.md)
- NTSC 映像信号仕様: [ntsc_video_spec.md](ntsc_video_spec.md)
- ユーザーマニュアル: [MANUAL_JA.md](../MANUAL_JA.md)
