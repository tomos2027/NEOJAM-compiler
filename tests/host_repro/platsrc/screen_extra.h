// フォークのscreen.h/basic.h向けホスト用プラットフォームスタブ
#ifndef __SCREEN_EXTRA_H__
#define __SCREEN_EXTRA_H__
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#define NO_MEMCPY  // ホストlibcのmemcpy/memset/memmoveを使う
#define WIDTH_X 32
#define WIDTH_Y 24
#define VMODE_WIDETEXT 0
#define VMODE_WIDEGRPH 1
#define VMODE_IJCOLOR 2
#define VMODE_IJTEXT 3
#define PSG_TICK_PER_SEC 60
#define VER_PLATFORM 0
static uint8_t videomode;
static inline void ntsc_set_color_palette(int n, int v) { (void)n; (void)v; }
static inline void ntsc_set_color_rgb(int n, int r, int g, int b) { (void)n; (void)r; (void)g; (void)b; }
static inline void ntsc_set_scroll(int n) { (void)n; }
static inline void ntsc_set_screen_big(int n) { (void)n; }
static inline void ntsc_set_locatemode(int n) { (void)n; }
static inline void ntsc_set_insert(int n) { (void)n; }
static inline void ntsc_set_invert(int n) { (void)n; }
static inline void ntsc_set_cursorflg(int n) { (void)n; }
static inline uint8_t* ntsc_get_vram(void) { return 0; }
static inline void video_output_init(void) {}
static inline void ntsc_init(void) {}
static inline void ntsc_resync(void) {}
static inline int video_active(void) { return 0; }
static inline void ntsc_restart_mode(int n) { (void)n; }
// SD関連のスタブ (basic.hのSD分岐)
static inline int sd_save_program(int n, uint8_t* data, int size, int mode) { (void)n; (void)data; (void)size; (void)mode; return -1; }
static uint8_t sd_write_error;
static uint8_t sd_write_r1;
static uint8_t sd_write_response;
static uint8_t sd_save_committed;
static uint8_t sd_save_commit_started;
static uint8_t sd_read_error;
static uint8_t sd_file_error;
static inline int sd_files_preview(int number, char* text, unsigned capacity) { (void)number; (void)text; (void)capacity; return 0; }
static bool sd_initialized;
static inline bool sd_files_build_index(void) { return false; }
static inline int sd_prepare_program(int n) { (void)n; return -1; }
static inline int sd_prepare_text_program(int n) { (void)n; return -1; }
static inline uint8_t* sd_get_file_data(void) { return 0; }
#define sd_file_data sd_get_file_data()
static inline void sound_set_multi_mode(bool on, bool by_play) { (void)on; (void)by_play; }
static inline void psg_emu_write(uint8_t reg, uint8_t val) { (void)reg; (void)val; }
static inline uint32_t time_us_32(void) { static uint32_t t; return t += 1000; }
#define gpio_get(g) 0
#define gpio_init(g) ((void)0)
#define gpio_set_dir(g,d) ((void)0)
#define gpio_pull_up(g) ((void)0)
#define gpio_put(g,v) ((void)0)
#define gpio_set_function(g,f) ((void)0)
#define GPIO_IN 0
#define spi0 ((spi_inst_t*)0)
#define spi1 ((spi_inst_t*)0)
typedef struct spi_inst spi_inst_t;
// IR/ENV (picoハード依存) のスタブ
#define nvic_hw ((NVIC_Type*)0)
#define DMA_IRQ_1 0
typedef struct { volatile uint32_t iser, icer; } NVIC_Type;
#define i2c_default ((i2c_inst_t*)0)
typedef struct i2c_inst i2c_inst_t;
static inline int i2c_write_timeout_us(i2c_inst_t* i, uint8_t a, const uint8_t* b, int l, bool s, unsigned t) { (void)i;(void)a;(void)b;(void)l;(void)s;(void)t; return l; }
static inline int i2c_read_timeout_us(i2c_inst_t* i, uint8_t a, uint8_t* b, int l, bool s, unsigned t) { (void)i;(void)a;(void)b;(void)l;(void)s;(void)t; return l; }
static inline void sleep_ms(int ms) { (void)ms; }
static uint32_t sd_read_lba;
static uint8_t sd_read_r1;
static uint8_t sd_read_token;
static uint16_t sd_read_crc_wire;
static uint16_t sd_read_crc_calc;
static inline void sd_card_off(void) {}
static inline int sd_card_on(void) { return -1; }
static inline int sd_fat32_probe(void) { return -1; }
static uint8_t sd_fs_error;
static uint8_t sd_fs_kind;

// PSG エミュ層のスタブ
static inline void psg_emu_set_volume(int ch, int v) { (void)ch; (void)v; }
static inline int psg_emu_tone_to_period(int tone) { (void)tone; return 0; }
static inline void psg_emu_set_period(int ch, int p) { (void)ch; (void)p; }
static inline void psg_emu_set_tone_enable(int ch, bool enable) { (void)ch; (void)enable; }
static inline void psg_emu_init(void) {}
static uint32_t sd_read_hz;

// basic.hから呼ばれるpsg.h側関数のプロトタイプ (main.cはbasic.h→psg.hの順でincludeする)
void psg_playMML_multi(char* mml0, char* mml1, char* mml2);

//==== 拡張命令スタブ (実機ext_*.h相当、ホストでは未使用) ====
// 引数を消費するスタブ: 実機コマンドはtoken_expression等で引数をパースしてpcを進める。
// 空スタブだとpcが引数の先頭に残り、basic_executeが引数を次の文として解釈する
// (例: "NEO.SETUP 11,8"の"11"がTOKEN_NUMBER→command_edit扱いになりフローが壊れる)。
// token_expression等はbasic.h内で後定義のため直接使えない→テキストを':'までスキップする。
extern char* pc;
static void stub_skip_paren() {
	// 関数スタブ: 括弧内の引数を消費 (ネスト括弧・文字列対応)
	char* p = pc;
	int depth = 0;
	while (*p) {
		if (*p == '"') { p++; while (*p && *p != '"') p++; if (!*p) break; p++; continue; }
		if (*p == '(') depth++;
		else if (*p == ')') { depth--; p++; if (depth <= 0) break; continue; }
		p++;
	}
	pc = p;
}
static void stub_skip_args() {
	char* p = pc;
	while (*p && *p != ':') {
		if (*p == '"') { p++; while (*p && *p != '"') p++; }
		p++;
	}
	pc = p;
}
static void command_ej() { stub_skip_args(); }
static int func_ej() { stub_skip_paren(); return 0; }
static void command_neo_setup() { stub_skip_args(); }
static void command_neo_strip() { stub_skip_args(); }
static void command_neo_pixel() { stub_skip_args(); }
static void command_neo_rotate(int right) { (void)right; stub_skip_args(); }
static void command_neo_shift(int right) { (void)right; stub_skip_args(); }
static void command_neo_refresh() {}
static int func_neo_rgb() { stub_skip_paren(); return 0; }
static int func_neo_getpixel() { stub_skip_paren(); return 0; }
static int func_neo_dim() { stub_skip_paren(); return 0; }
static int func_neo_lighten() { stub_skip_paren(); return 0; }
static int func_neo_darken() { stub_skip_paren(); return 0; }
static int func_neo_linearblend() { stub_skip_paren(); return 0; }
static int func_neo_bilinearblend() { stub_skip_paren(); return 0; }
static void command_ns_setup() { stub_skip_args(); }
static void command_ns_delete() { stub_skip_args(); }
static void command_ns_fill() { stub_skip_args(); }
static void command_ns_textpos() { stub_skip_args(); }
static void command_ns_textfont() { stub_skip_args(); }
static void command_ns_chr() { stub_skip_args(); }
static void command_ns_textbright() { stub_skip_args(); }
static void command_ns_bright() { stub_skip_args(); }
static void command_ns_print() { stub_skip_args(); }
static void command_ns_show() { stub_skip_args(); }
static void command_ns_limits() { stub_skip_args(); }
static void command_ns_sync() {}
static void command_ns_mode() { stub_skip_args(); }
static void command_ns_scroll(int oscillate) { (void)oscillate; stub_skip_args(); }
static int func_ns_scroll(int oscillate) { (void)oscillate; stub_skip_paren(); return 0; }
static int func_ns_x() { stub_skip_paren(); return 0; }
static int func_ns_y() { stub_skip_paren(); return 0; }
static void command_pca9685_setup() { stub_skip_args(); }
static void command_pca9685_setfreq() { stub_skip_args(); }
static void command_pca9685_pwm() { stub_skip_args(); }
void pca9685_reset(void) {}
static void command_hc595_setup() { stub_skip_args(); }
static void command_hc595_out() { stub_skip_args(); }
static void command_hc595_pin() { stub_skip_args(); }
static void command_hc595_clear() {}
void hc595_reset(void) {}
static void command_mcp_setup() { stub_skip_args(); }
static void command_mcp_dir() { stub_skip_args(); }
static void command_mcp_out() { stub_skip_args(); }
static int func_mcp_in() { stub_skip_paren(); return 0; }
static void command_mcp_init() { stub_skip_args(); }
void mcp23017_reset(void) {}
static int i2c_eeprom_exists() { return 0; }
static void IJB_dac(int a, int b) { (void)a; (void)b; }
#ifndef __IJB_KBD_DUMMY__
#define __IJB_KBD_DUMMY__
typedef unsigned int uint; // ichigojam-stddef.hと同一 (C11では再定義可)
static void IJB_kbd(uint mode) { (void)mode; }
#endif
static int IJB_distance(int a, int b) { (void)a; (void)b; return -1; }
static int ir_port_to_gpio(int port) { (void)port; return 0; }
static int ir_nec_tx(int port, uint32_t frame, int repeat) { (void)port; (void)frame; (void)repeat; return -1; }
static void ws_led_out(int nled, int repeat) { (void)nled; (void)repeat; }
#endif // __SCREEN_EXTRA_H__
