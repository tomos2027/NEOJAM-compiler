//LED(WS2812B)の仕様は https://akizukidenshi.com/goodsaffix/WS2812B_20200225.pdf 参照

#ifndef __EXT_WS_H__
#define __EXT_WS_H__
#include "all_includes.h"
#include "hardware/pio.h"
#include "ws2812.pio.h"

//1クロックの時間 (NTSC:157.5MHz=約6.35ns)
//100nsあたりのNOP数: 157.5MHz→約16個
#define NOP4_1575 __asm volatile("nop");__asm volatile("nop");__asm volatile("nop");__asm volatile("nop");
#define SLEEP_100NS_NTSC NOP4_1575 NOP4_1575 NOP4_1575 NOP4_1575 //16 nop=約102ns (157.5MHz)

//WS2812B (800kHz) の1ビット分のNOPグループ (1グループ=約102ns)
//規格: T0H 0.40us / T1H 0.80us / T0L 0.85us / T1L 0.45us (各±0.15us)
//関数呼び出し・ループのオーバーヘッドはLow側に加算されるため、Lowは短めに設定する
#define WS_HIGH_0 SLEEP_100NS_NTSC SLEEP_100NS_NTSC SLEEP_100NS_NTSC SLEEP_100NS_NTSC
#define WS_HIGH_1 SLEEP_100NS_NTSC SLEEP_100NS_NTSC SLEEP_100NS_NTSC SLEEP_100NS_NTSC \
                  SLEEP_100NS_NTSC SLEEP_100NS_NTSC SLEEP_100NS_NTSC SLEEP_100NS_NTSC
#define WS_LOW_0  SLEEP_100NS_NTSC SLEEP_100NS_NTSC SLEEP_100NS_NTSC SLEEP_100NS_NTSC \
                  SLEEP_100NS_NTSC SLEEP_100NS_NTSC SLEEP_100NS_NTSC
#define WS_LOW_1  SLEEP_100NS_NTSC SLEEP_100NS_NTSC SLEEP_100NS_NTSC

//1ビット送信 (pinを引数化して診断表示との共有グローバル競合を排除)
//bit=1: High 約810ns + Low 約450ns、bit=0: High 約400ns + Low 約800ns
static void __noinline __not_in_flash_func(wsled_send_one_signal_1575) (uint8 pin, bool bit) { //NTSCモード (157.5MHz)
    gpio_put(pin, true);
    if (bit) {
        WS_HIGH_1
    } else {
        WS_HIGH_0
    }
    gpio_put(pin, false);
    if (bit) {
        WS_LOW_1
    } else {
        WS_LOW_0
    }
}

//WS2812B-2020以降のリセット時間は>280µsのものがあるためマージンを取る
#define WS_RESET_US 500

//NEO.* / NEOSCROLL.*用の8KB専用バッファとNEO.BRIGHTNESSはbasic.hで定義。
//公式WS.LEDは常にBASIC配列の先頭からGRB 3要素/pxで読み込み、NEO系だけ専用バッファを使う。
static void ws_fetch_px(int k, bool from_buffer, uint8* g, uint8* r, uint8* b) {
    if (from_buffer) {
        const uint8_t* p = ws_matrix_buf + (size_t)k * 3;
        *g = p[0]; *r = p[1]; *b = p[2];
        if (neo_out_bright != 255) { //NEO.BRIGHTNESS: NEO系の全ポート一括減光 (255=等倍・0=黒)
            uint32_t m = neo_out_bright + 1;
            *g = (uint8)((*g * m) >> 8);
            *r = (uint8)((*r * m) >> 8);
            *b = (uint8)((*b * m) >> 8);
        }
    } else {
        int idx = k * 3;
        *g = (uint8)*basic_getArrayPtr(idx);
        *r = (uint8)*basic_getArrayPtr(idx + 1);
        *b = (uint8)*basic_getArrayPtr(idx + 2);
    }
}

//===== WS2812送信 =====
//通常はPIOでWS2812波形を生成する。CPUは送信FIFOが埋まるまで待つだけで、
//NTSCのDMA割込み (DMA_IRQ_1) を止めないため画面が乱れない。
//PIOステートマシンを確保できなかった場合のみ、従来のビットバングにフォールバックする。

static PIO ws_pio;
static uint ws_pio_sm;
static uint ws_pio_offset;
static int ws_pio_state; //0=未初期化、1=使用可、-1=確保失敗

static bool ws_pio_init(void) {
    if (ws_pio_state != 0) {
        return ws_pio_state > 0;
    }
    if (!pio_claim_free_sm_and_add_program(&ws2812_program, &ws_pio, &ws_pio_sm, &ws_pio_offset)) {
        ws_pio_state = -1;
        return false;
    }
    ws_pio_state = 1;
    return true;
}

//ピンをPIOに接続し、SMを最初の命令で停止させてLowを保持したままリセット時間を作る
static void ws_pio_configure(uint8 pin) {
    //SIO出力の残存状態に関わらず、PIO切替前に確実にLowへ
    gpio_put(pin, false);
    gpio_set_dir(pin, GPIO_OUT);

    pio_sm_set_enabled(ws_pio, ws_pio_sm, false);
    pio_sm_clear_fifos(ws_pio, ws_pio_sm);
    pio_sm_restart(ws_pio, ws_pio_sm);
    ws2812_program_init(ws_pio, ws_pio_sm, ws_pio_offset, pin, 800000.0f, false);
    gpio_set_drive_strength(pin, GPIO_DRIVE_STRENGTH_12MA);//5Vストリップ向けに信号マージンを確保
    gpio_set_slew_rate(pin, GPIO_SLEW_RATE_FAST);
    busy_wait_us_32(WS_RESET_US); //リセット信号 (WS2812B-2020世代のTreset>280µsにマージン)。
    //割込みマスク中なのでalarm/WFEに依存しないbusy waitを使う (sleep_usのalarm生成を回避)
}

static void ws_pio_release(uint8 pin) {
    pio_sm_set_enabled(ws_pio, ws_pio_sm, false);
    pio_sm_clear_fifos(ws_pio, ws_pio_sm);
    gpio_init(pin);
    gpio_set_dir(pin, GPIO_OUT);
    gpio_put(pin, false);
}

//PIO確保失敗時のみ使う従来方式 (割込み禁止区間がある)
static void __noinline __not_in_flash_func(ws_bitbang_out) (uint8 pin, int nled, int repeat, bool from_buffer) {
    gpio_init(pin);
    gpio_set_dir(pin, GPIO_OUT);
    gpio_set_drive_strength(pin, GPIO_DRIVE_STRENGTH_12MA);
    gpio_set_slew_rate(pin, GPIO_SLEW_RATE_FAST);
    gpio_put(pin, false);
    sleep_us(WS_RESET_US); //リセット信号
    //repeat分を1つの割込み禁止区間で連続送信 (フレーム間にリセットを入れない)
    int save = save_and_disable_interrupts();
    for (int i = 0; i < repeat; i++) {
        for (int k = 0; k < nled; k++) {//1つのLEDにつきG/R/B 3バイト
            uint8 g, r, b;
            ws_fetch_px(k, from_buffer, &g, &r, &b);
            uint8 rgb[3] = { g, r, b }; //GRB順 (MSBファースト)
            for (int j = 0; j < 3; j++) {
                for (int bi = 7; bi >= 0; bi--) {
                    wsled_send_one_signal_1575(pin, (rgb[j] >> bi) & 0x01);
                }
            }
        }
    }
    restore_interrupts(save);
    gpio_put(pin, false);
    //長い割込み禁止中はDMAリングの再構築 (compose) が止まり、復帰後の
    //合流処理では1スロットしか進められずarm_nextが実再生位置からずれる。
    //ずれは自己修復しないため (VSYNCが内容に対してずれた位置に合成され、
    //映像がロールしたまま次のntscv_initまで復旧しない)、ここでDMAリングを
    //フィールド先頭から再構成する (ntscv_resync: PWM/DMAを止めないソフトリセット)
    if (ntsc_active()) {
        ntscv_resync();
    }
    sleep_us(WS_RESET_US); //終端のリセット (ラッチ)
}

//基板内蔵WS2812 (GP16) のピン番号 (起動・診断表示およびNEOポート0で使用)
static uint8 led_builtin_pin = 16;

//共通送信。from_buffer=falseは公式WS.LEDの配列データ、trueはNEO系の専用バッファ。
static void __noinline ws_send(int port, int nled, int repeat, bool from_buffer) {
    if (port < 0 || port > 11 || nled < 1 || repeat < 1) {
        return;
    }
    int max_leds = from_buffer ? WS_BUFFER_PIXELS : (IJB_SIZEOF_ARRAY_MAX / 3);
    if (nled > max_leds) {
        nled = max_leds;
    }
    //NEOポート: 0=基板内蔵(GP16)、7=外部(GP15)、8=LED(GP2)、1-6/9-11=OUT各ポート
    uint8 pin = (port == 0) ? led_builtin_pin : ((port == 7) ? WS2812_PIN : ((port == 8) ? LED : out_pins[port - 1]));
    if (sd_pin_reserved(pin)) {
        return;//SD動作中の共有ピンはWS2812出力禁止
    }
    if (!ws_pio_init()) { //PIOを確保できない場合のみ従来方式
        ws_bitbang_out(pin, nled, repeat, from_buffer);
        return;
    }

    //PIO送信中は映像DMA以外の割込みをマスクする (SAVE/DISTANCEと同じNVIC方式)。
    //60Hzタイマ等の長い割込みがFIFO補給を止めると、TX FIFOが枯渇して
    //テープのリセット閾値以上LOWになり疑似リセットが発生するのを防ぐ。
    //映像DMA割込み (DMA_IRQ_1) は動作継続する。
    uint32_t nvic_state = nvic_hw->iser;
    nvic_hw->icer = ~(1u << DMA_IRQ_1);
    ws_pio_configure(pin);//この中でリセットを出す
    //repeat回数分、リセットを挟まず連続送信する (公式IchigoJamのタイル動作)
    for (int i = 0; i < repeat; i++) {
        for (int k = 0; k < nled; k++) {
            uint8 g, r, b;
            ws_fetch_px(k, from_buffer, &g, &r, &b);
            uint32_t v = ((uint32_t)g << 24) | ((uint32_t)r << 16) | ((uint32_t)b << 8);
            pio_sm_put_blocking(ws_pio, ws_pio_sm, v); //GRB順、MSBファースト (下位8bitは無視される)
        }
    }
    while (!pio_sm_is_tx_fifo_empty(ws_pio, ws_pio_sm)) {
        tight_loop_contents();
    }
    nvic_hw->iser = nvic_state;
    sleep_us(WS_RESET_US + 30); //最後の1ワード(約30us) + リセット(WS_RESET_US) でラッチ
    ws_pio_release(pin);
}

//NEO.* / NEOSCROLL.*: 専用バッファを指定ポートから送信 (NEO.BRIGHTNESSを適用)
static void ws_out(int port, int nled, int repeat) {
    ws_send(port, nled, repeat, true);
}

//公式IchigoJam仕様 WS.LED n[,repeat]: OUT1 (GP8) 固定、配列[0]からGRB 3要素/LED
static void ws_led_out(int nled, int repeat) {
    ws_send(1, nled, repeat, false);
}

//===== 基板内蔵WS2812 (GP16) — 起動表示・診断表示用 =====
//LEDコマンドはGP16を制御 (io.h)。NEO.SETUP 0でも同じピンを使用できる。
//GP16は本関数群から制御される: 起動時の1回緑点滅、エラー時の高速赤点滅

// 指定GRB色で1LED送信 (bitbang、割込み禁止区間あり)
static void __noinline __not_in_flash_func(led_builtin_color) (uint32_t grb) {
    uint8 pin = led_builtin_pin;
    gpio_init(pin);
    gpio_set_dir(pin, GPIO_OUT);
    gpio_set_drive_strength(pin, GPIO_DRIVE_STRENGTH_12MA);
    gpio_set_slew_rate(pin, GPIO_SLEW_RATE_FAST);
    gpio_put(pin, false);
    sleep_us(300); //リセット信号
    int save = save_and_disable_interrupts();
    for (int k = 23; k >= 0; k--) {
        wsled_send_one_signal_1575(pin, (grb >> k) & 0x01u); //起動・診断表示は常に正相
    }
    restore_interrupts(save);
}

// 緑で点灯/消灯
static void led_builtin_green(bool on) {
    led_builtin_color(on ? 0x400000u : 0x000000u); // GRB順: G=0x40
}

// 赤で点灯/消灯
void led_builtin_red(bool on) {
    led_builtin_color(on ? 0x004000u : 0x000000u); // GRB順: R=0x40
}

// 基板内蔵WS2812を制御 (旧互換、緑)
void led_builtin(bool on) {
    led_builtin_green(on);
}

// 起動時: 緑を1回点滅 (約500ms ON / 500ms OFF) して消灯
void led_builtin_boot_blink(void) {
    for (int i = 0; i < 1; i++) {
        led_builtin_green(true);
        sleep_ms(500);
        led_builtin_green(false);
        sleep_ms(500);
    }
}

#endif
