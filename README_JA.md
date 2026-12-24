# IchigoJam RP2040Zero

[English](README.md) | [日本語](README_JA.md) | [マニュアル (Manual)](MANUAL_JA.md)

IchigoJam BASIC 1.6.1 (4K版) の **Waveshare RP2040-Zero** (RP2040) 移植・**NTSCコンポジット出力専用版**です。

- 映像出力: **NTSCコンポジット** (GP3 + 75Ω + 560pF の外部回路 → テレビの映像入力へ)
- キーボード: Type-CポートにUSBキーボードを直接接続 (ネイティブUSBホスト)
- **多声PLAY (最大3声)**: AY-3-8910 (MSX互換) PSGエミュによる混合出力。声ごとの音量 `V0-15`、`SOUND reg,val` レジスタ直接操作に対応 (単声BEEP/PLAYは従来どおりクリーンなPWM方形波)
- **NTSCカラーテキスト (テスト実装)**: `VIDEO 9` (32×24) / `VIDEO 10` (42×27) カラーモード + phyllosoma オリジナル16色 `COLOR f[,b[,c]]` / `COL f[,b[,c]]`、`ATTR x,y,a`、`PAL n,v` / `PAL n,r,g,b` / `PAL(n)` / `PAL RESET`。表示品質は今後調整予定です。
- **SDカード**: [GivetakeJam_P](https://github.com/Canon-boy4/ichigojam-firm/tree/rp2350-16130) 準拠の**共有ピン方式** (GP6/7/8/10/11、SDON中は該当OUT/INポートをブロック)
- **アスキー形式 `SAVE n,1` → `Pnnn.BAS` (UTF-8)** でPC連携可
- **ANA() アナログ入力対応** (IN1=GP27/ADC1、IN2=GP26/ADC0、BTN=GP28/ADC2)
- **WS2812**: IchigoJam標準の `WS.LED n[,repeat]` (OUT1=GP8固定)。配列 `[0]` からGRB順・1 LEDにつき3要素で色を指定
- **NEO.* / NEOSCROLL.***: Annex WiFi互換のNeoPixel制御。`NEO.PIXEL`/`NEO.STRIP`/`NEO.ROTATE*` (RGB555パック色・`NEO.RGB()`等の色関数付き)、`NEO.BRIGHTNESS n` (0-255)、8x8ドットマトリクスへのテキスト表示・スクロール (`NEOSCROLL.SETUP`/`PRINT`/`SCROLL`)
- **`PCA9685.*`**: I2C接続の16チャンネルPWMドライバ (PCA9685) 制御。サーボ16個やLED調光16ch (`PCA9685.SETUP`/`SETFREQ`/`PWM`、詳細は docs/PCA9685_JA.md)
- **`HC595.*`**: 74HC595シフトレジスタ制御。3本の信号線で8/16出力を追加 (`HC595.SETUP`/`OUT`/`PIN`/`CLEAR`、詳細は docs/HC595_JA.md)
- **`MCP.*`**: MCP23017 (I2C 16bit I/Oエキスパンダ) 制御。Port A/Bの入出力方向・出力・入力・レジスタ直接設定 (`MCP.SETUP`/`DIR`/`OUT`/`IN()`/`INIT`、詳細は docs/MCP23017_JA.md)
- **`LED 1`/`LED 0` は基板内蔵WS2812 (GP16)** — 1 で光度半分の赤色点灯、0 で消灯。GP16 は起動表示・エラー診断にも使用。外部テープは標準 `WS.LED` のOUT1 (GP8) または `NEO.SETUP` の選択ポートを使用
- **裏面パッド (GP17-25) は未使用** — すべての機能が側面エッジパッドで完結

## 対応基板
- [Waveshare RP2040-Zero](https://www.waveshare.com/rp2040-zero.htm) (RP2040、2MBフラッシュ、Type-C、内蔵WS2812)

## クイックスタート
1. `build/IchigoJam_RP2040Zero.uf2` をビルドまたは入手
2. **BOOTボタンを押しながらRESET** → 離すと`RPI-RP2`ドライブとして認識
3. UF2をドラッグ＆ドロップ → 自動再起動
4. NTSC出力をGP3 + 75Ω + 560pF の回路でテレビの映像入力へ、Type-CにUSBキーボードを接続

## ピン割り当て (すべて側面エッジパッド、裏面GP17-25は未使用)

| 機能 | GP | SD共有 | 説明 |
|---|---|---|---|
| **NTSC映像** | **GP3** | | 75Ω+560pF回路→映像入力 |
| **SD CS** | **GP6** | **IN3と共有** | SDカードのDAT3/CS |
| **SD検出** | **GP7** | **IN4と共有** | カード検出 (CD端子→LOW=挿入) |
| **SD MISO** | **GP8** | **OUT1と共有** | SDカードのDAT0。SDOFF時は標準 `WS.LED n[,repeat]` |
| OUT2 | GP9 | | |
| **SD CLK** | **GP10** | **OUT3と共有** | SDカードのCLK |
| **SD MOSI** | **GP11** | **OUT4と共有** | SDカードのCMD |
| **OUT5** | **GP12** | | (IchigoJam_PのGP22から変更) |
| **OUT6** | **GP13** | | (IchigoJam_PのGP21から変更) |
| **SOUND** | **GP14** | | BEEP/PLAY/SOUND (単声PWM / 多声PSGエミュ) (IchigoJam_PのGP20から変更) |
| **LED** | **GP16** | 基板実装 | `LED 1`/`LED 0` — 内蔵WS2812を光度半分の赤で点灯/消灯 |
| **OUT7 / NEOポート8** | **GP2** | 側面パッド | `OUT 7,n`、`NEO.SETUP 8,...` (WS2812) |
| **NEOポート7** | **GP15** | 側面パッド | 外部WS2812のデータ出力 (`NEO.SETUP 7,...`) |
| (内蔵WS2812) | GP16 | 基板実装 | 起動1回緑点滅、`LED`、NEOポート0、エラー時赤高速点滅 |
| **IN2** | GP26 | | **ADC0** アナログ入力可 |
| **IN1** | GP27 | | **ADC1** アナログ入力可 |
| **BTN** | GP28 | | **ADC2**、ボタン→GND (内部プルアップ) |
| I2C0 SDA/SCL | GP4/5 | | 外部EEPROM、ENV.IN、EJ OLED、PCA9685、MCP23017 |
| UART TX/RX | GP0/1 | | 115200bps |

> **SDON中の共有ピン**: OUT1(GP8)、OUT3(GP10)、OUT4(GP11)、IN3(GP6)、IN4(GP7) はSDカード通信に使用されます。`OUT`/`PWM`/`WS.LED`/`IR.IN` コマンドの該当ポートは自動的にブロックされます。`SDOFF` でピンがI/O状態に復帰します。

> **WS2812の注意**: 標準 `WS.LED n[,repeat]` は **OUT1 (GP8) 固定**で、SDON中はブロックされます。他の出力先は `NEO.SETUP` (ポート0=GP16、7=GP15、8=GP2) を使います。5V駆動のWS2812テープはVIHが約3.5Vのため、**74AHCT125等のレベルシフタ**とGND共通・5V別電源が必要です。`WS.LED` のデータ順は配列 `[0]` から **GRB** です。
>
> 1LEDの動作確認 (赤、OUT1=GP8): `CLV:LET[0],0,40,0:WS.LED 1`

## SDカードの使い方 (GivetakeJam_P準拠)
```
SDON            … カード+FAT32初期化 → "SD ready (FAT32, 1000kHz)" (エラー時は100kHz)
SAVE 200        … P200.IJB (バイナリ形式) に保存
SAVE 200,1      … P200.BAS (アスキー形式、UTF-8) に保存 → PCで閲覧・編集可
LOAD 200        … .IJB優先、なければ.BASを自動判別 (テキスト取込み)
LRUN 200        … 読み込んで実行
FILES           … SDON中の省略形=SD一覧 (200-299、先頭行プレビュー)
SDOFF           … SD終了 (共有ピンがI/Oに復帰)
```

## サウンド (多声PLAY / SOUND)
```
PLAY "CDE","FGA"        … 2声
PLAY "CDE","FGA","ABC"  … 3声 (AY-3-8910互換PSGエミュで混合出力)
BEEP                    … 単声 (クリーンなPWM方形波)
SOUND 0,228:SOUND 1,7:SOUND 7,254:SOUND 8,15   … MSX PSGレジスタ直接操作 (440Hz)
```
※**音を聞くにはGP14 (側面パッド9) へのアンプ+スピーカー接続が必要です** (GND共通)。本体基板にスピーカーは実装されていません。

3声サンプル (スーパーマリオ風BGM) やMMLコマンド一覧は [MANUAL_JA.md](MANUAL_JA.md) の「7. サウンド」を参照してください。

## 環境構築 (ビルド)

> **初めてビルドする方は、ステップごとに詳しく説明した [docs/BUILD_JA.md](docs/BUILD_JA.md) (初心者向けビルドガイド) を参照してください。**
> **Dockerでビルドする方法は [docs/BUILD_DOCKER_JA.md](docs/BUILD_DOCKER_JA.md) (Dockerビルドガイド) を参照してください** (コンパイラ等のインストール不要)。

**CMake** と **GCC (arm-none-eabi)** をインストールし、リポジトリ直下に依存ライブラリをclone:

```sh
git clone https://github.com/tomos2027/IchigoJam-RP2040Zero.git
cd IchigoJam-RP2040Zero

# pico-sdk (2.3.1 / コミット 079c6f3)
git clone https://github.com/raspberrypi/pico-sdk.git
cd pico-sdk && git checkout 079c6f3 && git submodule update --init --recursive
# TinyUSBパッチ適用 (USBキーボード利用に必須)
cd lib/tinyusb && git apply ../../../patches/tinyusb_osal_task_delay.patch && cd ../../..

# pico-extras (コミット 52fd7a7)
git clone https://github.com/raspberrypi/pico-extras.git
```

## ビルド
```sh
cmake -B build
cmake --build build
```

## スペック
| 項目 | 値 |
|---|---|
| BASIC | IchigoJam BASIC 1.6.1 (4K版、配列[0..357]、標準 `WS.LED`/`NEO.*`/`NEOSCROLL.*`/`NEO.BRIGHTNESS`/`RGB()`/`PCA9685.*`/`MCP.*`/`DISTANCE()`) |
| `VER()` / `VER(1)` | 16130 / 8 (RP2040) |
| クロック | 157.5MHz (NTSC 525ライン/60.0716Hz駆動、VREG 1.20V) |
| 音声 | BEEP/PLAY単声 (PWM方形波) + 多声最大3声 (AY-3-8910互換PSGエミュ) |
| 内部保存 | フラッシュ末尾に25本 (1本4096バイト) |
| SD形式 | FAT32 (MBR/スーパーフロッピー)、8.3名、ルートのみ |

## EXEC: BASICのネイティブコンパイル実行

`EXEC` コマンドで、現在のプログラムをCortex-M0+用ARM Thumb機械語にコンパイルして
即座に実行します。演算・制御構文がインタプリタより大幅に高速になります。

```basic
EXEC
```

- **直接モード専用** (プログラム内に `10 EXEC` とは書けません)
- 高速化対象: 変数/配列アクセス、四則演算・ビット演算・比較、`IF`/`FOR`/`NEXT`/`GOTO`/`GOSUB`/`RETURN`、`OUT`/`POKE`/`WAIT`/`LED`/`CLS`/`CLT`/`CLP`/`CLO`、`PEEK()`/`IN()`/`BTN()`/`RND()`/`ABS()`/`TICK()`/`USR()`/`SIN()`/`COS()`/`INKEY()`/`LET[expr],v1,v2,...`、`PRINT` (式/文字列/`CHR$()`)、`LET[expr],v1,v2,...` 連続配列代入
- 未対応の文 (`LOCATE`、`PLAY`、`NEO.*`、拡張コマンドなど) は**自動的にインタプリタへ1文ずつ委任**されるため、ほとんどのプログラムがそのまま実行できます
- 委任文内の文字列リテラル (`S="..."` 等) はLIST未使用領域にコピーされるため、`PEEK(S+n)` が `RUN` と同一になります
- 委任実行された `RTN`/`RETURN` (コンパイル済みGOSUB内) は、そのサブルーチンの残りの文をスキップして復帰します
- [IchigoJamプログラム集](https://comich.net/ichigojam/) の公開プログラムで検証済み (素数さがし/タイピング/迷路/ライフゲーム/15パズル等)。
  `IF ... CONT` (ボタン待ちイディオム) を含むプログラムはEXECでは正しく待機できません (RUNを使用してください)
- コンパイルエラー (存在しない行番号へのGOTO等) は行番号付きで表示されます
- 実行中のESC (Break) / `STOP` はインタプリタと同じように動作し、`CONT`で再開できます
- `FOR`の`TO`/`STEP`式はFOR実行時に1回だけ評価されます (インタプリタはNEXTごとに再評価。ループ中に変更される変数を`TO`に使う場合のみ挙動が異なります)
- 詳細仕様とテスト: `tests/host_test/README_JA.md`、実装は `src/exec_compiler.h`

## 既知の注意点
- **SDカードスロットは基板にありません**。SDカードモジュールをGP6/7/8/10/11に配線してください (詳細はMANUAL_JA.md §6.1)
- **SDON中はOUT1/OUT3/OUT4/IN3/IN4がSDカードに占有されます** (GivetakeJam_Pと同じ仕様)。`OUT 2`や`OUT 5`/`OUT 6`、`IN1`/`IN2`はSDON中も使用できます
- TFカードは**FAT32フォーマット必須** (SDXCはexFATのため再フォーマット、32GB以下推奨)
- `.BAS` (アスキー形式) はUTF-8で保存。LOADはUTF-8と旧形式の生バイトを自動判別。**漢字は非対応** (かなで記述)
- 157.33MHzオーバークロックで動作 (NTSC映像の60Hzパネルとのうなり抑制のため。IchigoJam_Pは157.5MHz)
- **OUT5=GP12、OUT6=GP13、SOUND=GP14** はIchigoJam_P (GP22/GP21/GP20) と異なります (裏面パッド不使用のため)

## ライセンス / License
- Copyright 2014-2026 the IchigoJam authors. All rights reserved. MIT license. https://ichigojam.net/license
- 4K版拡張 (プログラム領域4096バイト化、拡張配列、`IR.IN`、`ENV.IN`等) は [GivetakeJam_P](https://github.com/Canon-boy4/ichigojam-firm) 準拠 (MIT license)
- SDカードドライバ (`src/sd_card.h`) は Canon-boy4氏 GivetakeJam_P (rp2350-16130, MIT) の実装をUTF-8対応に改変
- NTSC出力 (`src/video/ntscv`) は **独自実装 (MIT、営利利用可)**。公開規格 (NTSC/SMPTE 170M) とpico-sdkを根拠に新規記述したもの。
  信号生成のPWM+DMA手法の着想は @lovyan03氏、機能互換の参照元として KenKen氏 `rp2040_pwm_ntsc_textgraph` に感謝します (コード流用なし)。
  仕様書は `docs/ntsc_video_spec.md`、旧API互換層は `src/ntsc/ntsc_compat.h`

## 商標 / Trademark
IchigoJamは、株式会社jig.jpの登録商標です (IchigoJam is a registered trademark of jig.jp co., ltd.)
Raspberry Pi は、Raspberry Pi財団の登録商標です (Raspberry Pi is a registered trademark of the Raspberry Pi Foundation)

## 利用規約に同意の上、ダウンロードしてください。第三者への配布にはライセンスが必要になります。詳しくはこちら。https://pcn.club/sp/ijp/
- 利用規約（IchigoJamロイヤリティフリープログラム利用規約） https://ichigojam.net/ichigojam-license.pdf
