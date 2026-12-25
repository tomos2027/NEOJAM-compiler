#ifndef __KEYBOARD_H__
#define __KEYBOARD_H__
#include "all_includes.h"

#define KEY_BUF_LEN (SIZE_RAM_KEYBUF - 2)
#define MODE_US 0
#define MODE_JA 1

#define DEFAULT_UARTMODE_TXD 2	// txd 0:disable, 1:only text, 2:with ctrl, +4:echo back mode, +8:画面表示オフ(PRINTやSyntax errorなどのメッセージがオフになり、キーボード入力は表示されたまま)
#define DEFAULT_UARTMODE_RXD 1	// rxd 0:disable, 1:enable, 2:ignore esc mode, 4:CR mode, 6:ignore esc & CR mode (auto comment mode??) // -> keyboard_ps2.h
#define UART_ID uart0
#define UART_IRQ UART0_IRQ
#define UART_DEFAULT_BPS 115200

volatile static char* keybuf = (char*)(ram + (OFFSET_RAM_KEYBUF + 1));
struct keyflg_def key_flg;
extern uint8_t keycode2ascii[128][4];
static int uart_baudrate = UART_DEFAULT_BPS;
static uint8_t tflash[FLASH_SECTOR_SIZE] __attribute__((aligned(4)));//フラッシュの中身の一部を書き換えてから書き戻すための一時変数

static inline uint key_getKeyboardID() {
    uint mode = get_flash(get_config_offset())[0];
    return mode == MODE_JA;
}

void set_keymap(uint mode) {
    if (mode == MODE_JA) {
        memcpy(keycode2ascii, keycode_to_ascii_ja, sizeof(keycode2ascii));
    } else {//MODE_US or KBDコマンド未使用時
        memcpy(keycode2ascii, keycode_to_ascii_us, sizeof(keycode2ascii));
    }
}

INLINE void IJB_kbd(uint mode) {
    mode = !!mode;//現状JAかUSなので、0以外は全てJAとみなす
    set_keymap(mode);
    uint32_t offset = get_config_offset();
    memcpy(tflash, get_flash(offset), FLASH_SECTOR_SIZE);
    tflash[0] = mode;
    // core1にフラッシュ消去/書込みを委譲し、core0は映像DMA割込みを継続させる
    psg_core1_flash_op_and_wait(offset, tflash);
}


INLINE void uart_init_IJ() {
    // #if DEFAULT_UARTMODE_TXD != 0
    _g.uartmode_txd = DEFAULT_UARTMODE_TXD; // 最初のクリア信号を送らない
    // #endif
    _g.uartmode_rxd = DEFAULT_UARTMODE_RXD;
}

INLINE void IJB_uart(int16 txd, int16 rxd) {
    _g.uartmode_txd = txd;
    _g.uartmode_rxd = rxd;
}

static inline void uart_putc(char c) {
    if ((_g.uartmode_txd & 3) == 3) { // 1.3b2
        if (c == '\n') {
            uart_putc('\r');
        }
    }
    uart_putc_raw(UART_ID, c);
}

STATIC void put_chr(char c) {
    if (_g.uartmode_txd & 3) { // 1.3b2
        uart_putc(c);
    }
    if (!(_g.uartmode_txd & 8)) { // 1.3b11
        screen_putc(c);
    }
}

//keybufはメイン (key_getKey) とISR (UART受信、60Hzタイマー内のUSBキーボード処理・
//長押しリピート) の両コンテキストから読み書きするため、操作は割り込み禁止で行う
//(key_getKeyのカウンタ減算+前詰め処理の途中にISRのkey_pushcが割り込むと
// キューが破壊され、キー入力の欠落・重複が起こるため)
void key_pushc(char c) {
    int save = save_and_disable_interrupts();
    if (*keybuf < KEY_BUF_LEN) {
        (*keybuf)++;
        keybuf[(uint8)*keybuf] = c;
    }
    restore_interrupts(save);
}

void key_push(char* s) { // for function keys
    for (;;) {
        char c = *s++;
        if (!c)
            break;
        key_pushc(c);
    }
}

int key_getKey() {
    int save = save_and_disable_interrupts();
    if (!*keybuf) {
        restore_interrupts(save);
        return -1; // 1.2b19
    }
    int res = keybuf[1];
    (*keybuf)--;
    for (uint8 i = 0; i < *keybuf; i++)
        keybuf[i + 1] = keybuf[i + 2];
    restore_interrupts(save);
    return res;
}

void key_clearKey() {
    int save = save_and_disable_interrupts();
    *keybuf = 0;
    restore_interrupts(save);
}

void set_uart_bps() {
    uart_set_baudrate(UART_ID, uart_baudrate);
}

void uart_bps(int n) { // 0:115200, -1:57600, -2:38400
    if (n == 0) {
        n = 115200;
    } else if (n == -1) {
        n = 57600;
    } else if (n == -2) {
        n = 38400;
    } else if (n <= -100) {
        n *= -100;
    }
    uart_baudrate = n;
    set_uart_bps();
}

INLINE int stopExecute() {
    return _g.key_flg_esc;
}

//USBホストスタックのポンプ。tuh_task()は単一コンテキスト (スレッドモード) からのみ
//呼ぶこと。過去版は1msタイマーISR内でtuh_taskを呼んでいたが、TinyUSBの列挙処理は
//接続イベント毎に50ms+450ms等のビジーウェイトを置くため、割込み内で走ると
//メインループ・60Hz表示タイマー・キーリピートが数秒単位で凍結する (障害解析2026-12)。
//スレッドモードの各ポンプポイント (mainループ / basic_execute 1文毎 / IJB_wait /
//IJB_input / EXEC文境界ijc_stmt_check) から呼ぶ。列挙中 (~1秒) はキーボード入力が
//途切れるが物理的に不可避で、画面 (映像DMA/60Hzタイマー) は生き続ける。
//diag_usb_ticks: [STALL]診断のUSB進行カウンタ (main.c定義)
extern volatile uint32_t diag_usb_ticks;
INLINE void usb_pump() {
    diag_usb_ticks++;
    uint64_t t0 = time_us_64();
    tuh_task();
    //停滞診断: tuh_taskが100ms以上戻らなければ列挙のビジーウェイト (50ms+450ms等)。
    //[MNT]/[UMNT]を伴わない[UBLOCK]は「mountされずに終わった列挙」= SPEEDグリッチ
    //(見かけ上の接続変化) による無言列挙 or 列挙失敗を示す ([SPD]参照)
    uint32_t el = (uint32_t)(time_us_64() - t0);
    if (el > 100000) {
        diag_log("[UBLOCK]");
        diag_log_hex(" us=", el);
        diag_log_hex(" usb=", diag_usb_ticks);
    }
}

#endif