//main.c以外のファイルにもincludeしているのは、IDEに認識させるため
#ifndef __ALL_INCLUDES_H__
#define __ALL_INCLUDES_H__

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef IJB_PICO_NO_PRINT
#define printf(...)
#endif

//pico-sdk
#include "pico/stdlib.h"
#include "hardware/flash.h"
#include "hardware/irq.h"
#include "hardware/vreg.h"
#include "hardware/watchdog.h"
#include "hardware/adc.h"
#include "hardware/pwm.h"
#include "hardware/clocks.h"
#include "hardware/structs/scb.h"
#include "hardware/i2c.h"
// SDK定義の後、BASIC命令定義の前にSDドライバーを読み込む (SDON/SDOFF、SAVE/LOAD 200-299)
#include "sd_card.h"
// PSGエミュレーション (AY-3-8910、MSX互換) — sound.hより前に読み込む
#include "psg_emu.h"

//pico-extras
#include "pico/sleep.h"
#include "hardware/rosc.h"

//NTSCコンポジット出力 (独自実装ライブラリ ntscv + 旧API互換shim)
//※Waveshare RP2040-ZeroはHDMI/DVI出力非対応のため、DVI (PicoDVI) 関連は削除している
#include "ntsc_compat.h"

#include "tusb.h"
#include "hid.h"

// for IchigoJam BASIC
#define NO_MEMCPY
#define uart_putc ichigojam_uart_putc //picoのものと名前衝突しているのを解決
#include "config.h"
#include "IchigoJam_BASIC/ichigojam-stddef.h"
#include "IchigoJam_BASIC/random.h"
#include "IchigoJam_BASIC/lang.h"
#include "IchigoJam_BASIC/vars.h"
#include "IchigoJam_BASIC/ram.h"
#include "IchigoJam_BASIC/screen.h"
#include "IchigoJam_BASIC/error.h"
#include "IchigoJam_BASIC/ichigojam-jp.fnt.h"
#include "IchigoJam_BASIC/psg.h"
#include "IchigoJam_BASIC/basic.h"
//---
#include "i2c.h"
#include "i2ceeprom.h"
#include "storage.h"
#include "keyboard.h"
#include "hid_app.c"
#include "display.h"
#include "io.h"
#include "sound.h"
#include "system.h"
#include "ext_ws.h"
#include "mainc_functions.h"
#include "IchigoJam_BASIC/ext_iot.h"
// EJ OLED (SSD1306 128x64、I2C 0x3C、Milkjam IOTPAD互換) — basic.h後・init.h前に読む
#include "oled_fonts.h"
#include "neojam_oled.h"
#include "ext_ej.h"
// NEO.* / NEOSCROLL.* (Annex WiFi互換のWS2812ストリップ・マトリクス制御) — basic.h後・oled_fonts後
#include "ext_neo.h"
// PCA9685 (I2C 16ch PWM/サーボドライバ) — basic.h後・i2c.h後
#include "ext_pca9685.h"
// MCP23017 (I2C 16bit I/Oエキスパンダ) — basic.h後・i2c.h後
#include "ext_mcp23017.h"
// HC595 (74HC595シフトレジスタ) — basic.h後
#include "ext_hc595.h"
// EXEC (BASIC→Thumbネイティブコンパイラ) — 全ての命令実装後・usr.h/init.h前
#include "exec_compiler.h"
#include "usr.h"
#include "init.h"

#endif
