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

//メインループ停滞診断 (GP0/1 115200bpsへ出力)。
//メインループが50ms以上止まった瞬間だけ、直前の処理段階・停止時間・
//USB/60Hzタイマーの進行数・キーバッファ残数を出力する (通常時は出力なし)。
//stage: 1=key_getKey実行中 2=screen_putc実行中 3=exec実行中 0=処理後 4=ループ先頭/スリープ
//usb/tmrが停滞中も増えていればタイマーは生存しmainのみ停止、
//ほとんど増えていなければCPU全体 (割込み込み) が止まっている
volatile uint32_t diag_usb_ticks = 0;
volatile uint32_t diag_timer_ticks = 0;
static volatile uint32_t diag_stage = 4;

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
    uint64_t stall_prev = time_us_64();
    uint64_t stall_boot = stall_prev;
    while (1) {
        //停滞検出: 前回のループ先頭から20ms以上経過していたら診断出力 (起動後5秒は除外)
        uint64_t stall_now = time_us_64();
        if (stall_now - stall_boot > 5000000 && stall_now - stall_prev > 20000) {
            diag_log("[STALL]");
            diag_log_hex(" stage=", diag_stage);
            diag_log_hex(" us=", (uint32_t)(stall_now - stall_prev));
            diag_log_hex(" usb=", diag_usb_ticks);
            diag_log_hex(" tmr=", diag_timer_ticks);
            diag_log_hex(" hk=", diag_hook_ticks);
            diag_log_hex(" hskip=", diag_hook_skip);
            diag_log_hex(" kb=", (uint32_t)(uint8)*keybuf);
            diag_log_hex(" mrg=", (uint32_t)(uint16_t)ntscv_debug_events());
            //停滞時に実行対象だった入力行の先頭 (どのコマンド/処理で止まったか特定)
            diag_log(" ln='");
            for (int i = 0; i < 8 && linebuf[i]; i++) {
                uart_putc_raw(uart0, linebuf[i]);
            }
            diag_log("'");
            //uartmode: &3=シリアル出力ビット、&8=画面表示オフビット
            //(画面表示オフが立つと put_chr はシリアルにのみ出力し画面が静止したように見える)
            diag_log_hex(" um=", _g.uartmode_txd);
            diag_log_hex(" cxy=", (uint32_t)((uint8_t)_g.cursorx | ((uint8_t)_g.cursory << 8)));
        }
        stall_prev = stall_now;
        diag_stage = 4;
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
        usb_pump();//USBホスト処理 (キー入力/列挙) をスレッドモードでポンプ (usb_pump参照)
        diag_stage = 1;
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
        diag_stage = 2;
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
                    diag_stage = 3;
                    exec(linebuf);
                    diag_stage = 0;
                }
            }
        }
        // __wfe();
    }
    __builtin_unreachable();
}