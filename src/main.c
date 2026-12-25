#define IJB_PICO_NO_PRINT
#define IJB_BUILD 1 // EXEC版のビルド識別子 (VER() = 16131)
#define IJB_VER 161
#include "all_includes.h"

STATIC void exec(char* s) {
    key_flg.bkinsert = key_flg.insert;
    key_flg.insert = 1;

    _g.screen_insertmode = 1;
    _g.key_flg_esc = 0;
    screen_showCursor(0);
    int res = basic_execute(s);
    if (_g.cursory == -1)
        _g.cursory = 0;
    if (res == BASIC_RESULT_EXECUTE && !noresmode) {// stop, exec, edit, err
        put_str("OK\n");
    }
#ifndef IJB_USE_EXCEPTION // 例外使うときには使わないコード
    if (res == BASIC_RESULT_STOP_OR_ERR) { // 1.3b4 エラー停止の時だけ、キークリア
        key_clearKey();
    }
#endif

    key_flg.insert = key_flg.bkinsert;
}

//RAM移設ベクタテーブル (16システム例外+32外部IRQ=48エントリ、VTORは128Bアライン要求のため256B)
//SAVE/KBD等のフラッシュ書込み中はXIPが停止し、フラッシュ上のベクタフェッチが
//ストール/破壊されて映像DMA割込みが止まり画面が消えるため、IRQエントリをXIP非依存にする
static uint32_t ram_vtable[64] __attribute__((aligned(256)));

//USB/60Hzタイマー進行カウンタ (IJB_DIAG定義時の診断用)
volatile uint32_t diag_usb_ticks = 0;
volatile uint32_t diag_timer_ticks = 0;

int main() {
    //最初のirq_set_exclusive_handlerより前に実行する (SDKは現在のVTOR先へハンドラを書込むため)
    uint32_t *vsrc = (uint32_t *)scb_hw->vtor;
    for (int i = 0; i < 64; i++) {
        ram_vtable[i] = vsrc[i];
    }
    scb_hw->vtor = (uint32_t)ram_vtable;
    // HardFault (例外3) をRAM常駐フックへ: フラッシュ操作中のフォaultをシリアル通知できる
    ((volatile uint32_t *)ram_vtable)[3] = (uint32_t)ram_hardfault_entry | 1u;

    pico_init();
    video_output_init();
    ichigojam_init();
    led_builtin_boot_blink();   // 起動完了: 内蔵WS2812を緑で1回点滅して消灯

    char* linebuf = (char*)ram + OFFSET_RAM_LINEBUF;
    if (*linebuf) {
        if (_g.cursory == -1) { // 1.4.1 前にもってくる
            _g.cursory = 0;
        }
        if (!noresmode) {
            if (!_g.err) {
                _g.err = ERR_COMPLEX_EXPRESSION;
            }
            basic_printError();
        }
        // from exec
        key_clearKey(); // 1.3b4 エラー停止の時だけ、キークリア

        key_flg.insert = key_flg.bkinsert;
    }
    while (1) {
        if (_g.sleepflg) {
            _g.sleepflg = 0;
            //自動起動時は2秒待ってから、ESCが押されていなかったらプログラムを実行する
            //2秒待つのはロボットに差したときなどにいきなり動かないためと、USBキーボードの接続をするため
            //ESCで実行しないのはARUNとSLEEPを組み合わせると一生操作できない状態になるので、その対策
            sleep_ms(2000);
            int ch = key_getKey();
            if (ch == ESC) {
                psg_beep(10, 3);
                put_str("Break\n");
            } else {
                *linebuf = 1;
                exec("LRUN");
            }
        }
        screen_showCursor(1);
        IJB_random(1);
        //USBホスト処理を1msに1回へスロットル (アイドル時のmainループが
        //過剰にtuh_taskを呼び、USB割り込み負荷で60Hzシャドウ構築を遅延させる疑い)
        static uint64_t last_main_pump = 0;
        uint64_t now_main = time_us_64();
        if (now_main - last_main_pump >= 1000) {
            last_main_pump = now_main;
            usb_pump();//USBホスト処理 (キー入力/列挙) をスレッドモードでポンプ (usb_pump参照)
        }
        int ch = key_getKey();
        if (ch <= 0) {
            continue;
        }
        if (_g.uartmode_txd & 4) { // 1.2b62 UART echo back
            uart_putc(ch); // 1.3b2
        }
        if (ch == ESC) {
            continue;
        }
        _g.screen_insertmode = key_flg.insert;
        screen_putc(ch);
        if (ch == RETURN) {
            uint8* s = screen_gets();
            if (*s == '\'') { // 1.1b14
            } else if (*s != 0) {
                uint8 i;
                for (i = 0; i < N_LINEBUF; i++) {
                    linebuf[i] = s[i];
                    if (!s[i])
                        break;
                }
                if (s[i]) {
                    //					put_str("Too long line\n");
                    put_str("Too long\n"); // 1.2b45
                } else {
                    linebuf[i] = 0; // いっぱいまで入れるとバグっていた 1.2b32
                    exec(linebuf);
                }
            }
        }
        // __wfe();
    }
    __builtin_unreachable();
}