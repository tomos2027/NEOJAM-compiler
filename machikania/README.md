# MachiKania type PU (Puerulus) for IchigoJam-RP2040Zero-NTSC

IchigoJam-RP2040Zero-NTSC 基板（Waveshare RP2040-Zero + NTSC コンポジット出力）向けに、MachiKania type PU (Puerulus) を移植・ビルドしたものです。

## 生成物

- `puerulus_ichigojam_zero.uf2` … PC 経由の USB シリアルで使う版
- `puerulus_kb_ichigojam_zero.uf2` … USB キーボードを直接接続して使う版

## 書き込み

1. RP2040-Zero の BOOT ボタンを押しながらリセットし、`RPI-RP2` ドライブを出す
2. 上記いずれかの `.uf2` をドラッグ＆ドロップ
3. 基板をリセット

## 必要な周辺

- NTSC 映像出力：GP3 に 75Ω + 560pF の回路を介してテレビへ
- USB キーボード（`puerulus_kb_ichigojam_zero.uf2` の場合）：Type-C OTG アダプタ等で接続
- SD カード：GP6(CS), GP8(MISO), GP10(CLK), GP11(MOSI) に配線。FAT32 形式で、ルートに `MACHIKAP.INI` と `LIB/`、`docs/`、`samples/` をコピーしてください（元の MachiKania type PU 配布物から取得）

## 画面モードについて

起動時はカラー 42 列テキストモード（`VMODE_WIDETEXT`）です。

BASIC から白黒 80 列モードに切り替える場合は以下を実行してください。

```basic
VIDEO 80
```

カラーに戻す場合は `VIDEO 42` です。

## 主なピン割り当て

| MachiKania I/O bit | GP | 基板機能 |
|---|---|---|
| bit0 | GP0 | UART TX |
| bit1 | GP1 | UART RX |
| bit2 | GP2 | OUT7 / NEOポート8 |
| bit3 | GP4 | I2C SDA |
| bit4 | GP5 | I2C SCL |
| bit5 | GP7 | SD カード検出（入力） |
| bit6 | GP9 | OUT2 / PWM3 |
| bit7 | GP12 | OUT5 |
| bit8 | GP13 | OUT6 / PWM2 |
| bit9 | GP14 | SOUND OUT |
| bit10 | GP15 | NEOポート7 |
| bit11 | GP16 | 基板内蔵 WS2812 |
| bit12 | GP26 | IN2 / ADC0 |
| bit13 | GP27 | IN1 / ADC1 |
| bit14 | GP28 | BTN / ADC2 |
| bit15 | GP29 | ADC3 |
| bit16～24 | GP17～25 | 裏面パッド（基板標準では未使用） |

- NTSC 映像：GP3
- PWM1：GP22（裏面パッド）。GP2はNTSCのGP3とPWMスライス1を共有するため、PWM1には使用しません
- SD カード：SPI1, GP6(CS), GP8(MISO), GP10(CLK), GP11(MOSI)
- ボタン：`START` = GP28 の BTN。方向キーは未接続の内部プルアップピンに割り当て済み

## ビルド方法

```sh
cd /home/honda/opencode_src/phyllosoma
PICO_SDK_PATH=/home/honda/opencode_src/IchigoJam-RP2040Zero-NTSC/pico-sdk \
  cmake -B build -DPICO_BOARD=waveshare_rp2040_zero
cmake --build build -j4
```

`build/puerulus.uf2` と `build/puerulus_kb.uf2` が生成されます。

## ライセンス

元の phyllosoma / MachiKania type PU のライセンス（主に LGPL 2.1）に従います。
