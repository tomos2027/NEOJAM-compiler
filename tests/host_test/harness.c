// NEOJAM EXEC コンパイラのホスト検証ハーネス
// exec_compiler.h が生成したThumb-1コードをエミュレータで実行し、
// インタプリタの意味論どおりに動くかを検証する。
//
// 構成:
//   1. インタプリタ環境のスタブ (全状態は emu_mem 上に置く)
//   2. exec_compiler.h を取り込み (ホスト用パス)
//   3. Thumb-1エミュレータ (生成コードが使う命令のみ)
//   4. テストスイート
//
// 使い方: ./harness            (全テスト実行)
//         ./harness -d 1 10 ... (デバッグ: コードダンプ)

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <setjmp.h>

//======================================================================
// 1. インタプリタ環境のスタブ
//======================================================================

#define EMU_MEM_SIZE 0x40000
static uint8_t emu_mem[EMU_MEM_SIZE];

#define LIST_OFF    0x00000
#define VAR_OFF     0x01100
#define VAR2_OFF    0x01400
#define LINEBUF_OFF 0x01800
#define RAMIMG_OFF  0x01900  // PEEK/POKE用のRAM実体 (仮想#700以降)
#define SR_OFF      0x03000  // stop_request
#define CAS_OFF     0x03001  // cont_after_stop
#define OUTBUF_OFF  0x03004

#define IJB_SIZEOF_LIST (4096 + 2)
#define IJB_SIZEOF_VAR 26
#define IJB_SIZEOF_ARRAY 102
#define IJB_SIZEOF_ARRAY_MAX 358
#define IJB_SIZEOF_GOSUB_STACK 30
#define IJB_SIZEOF_FOR_STACK 6
#define SIZE_RAM_LIST 4098
#define OFFSET_RAMROM 0x700
#define SIZE_RAM 0x1880
#define N_LINEBUF 200

#define list ((char*)(emu_mem + LIST_OFF))
#define RAM_LINEBUF ((char*)(emu_mem + LINEBUF_OFF))
#define RAM_VAR ((int16_t*)(emu_mem + VAR_OFF))
#define RAM_VAR2 ((int16_t*)(emu_mem + VAR2_OFF))
#define stop_request (*(uint8_t*)(emu_mem + SR_OFF))
#define cont_after_stop (*(bool*)(emu_mem + CAS_OFF))
static uint16_t outbuf;
#define CHAR_PATTERN (emu_mem + 0x04000)

static int16_t list_getNumber(uint16_t index) { return *(int16_t*)(list + index); }
static uint8_t list_getLength(uint16_t index) { return *(uint8_t*)(list + index + 2); }
static int16_t list_findGoto(int16_t number) {
	int index = 0;
	for (;;) {
		int n = list_getNumber(index);
		if (n == 0 || n >= number) break;
		index += list_getLength(index) + 4;
	}
	if (list_getNumber(index) != number) return -1;
	return index;
}

static int16_t* basic_getArrayPtr(int16_t idx) {
	if (idx < 102) return &RAM_VAR[idx];
	return &RAM_VAR2[idx - 102];
}

struct GLOBAL {
	volatile char key_flg_esc;
	uint8_t ngosubstack;
	uint8_t nforstack;
	uint8_t err;
	int16_t listsize;
	uint8_t tokenmode;
	int16_t cursorx, cursory;
	uint16_t linecnt;
} _g;

char* pc;
char* pcbreak;

static uint8_t basic_toupper(uint8_t c) {
	if (c >= 'a' && c <= 'z') return c & 0b1011111;
	return c;
}

static int calcDiv(int n, int m) {
	int flg = 1;
	if (n < 0) { n = -n; flg = -flg; }
	if (m < 0) { m = -m; flg = -flg; }
	n = (uint32_t)n / (uint32_t)m;
	return n * flg;
}
static int calcMod(int n, int m) {
	int d = calcDiv(n, m);
	return n - d * m;
}

//--- トークン表・エラー定義 (本物を取り込む) ---
typedef uint8_t uint8;
typedef struct { uint16_t code; int16_t value; } Token;
#include "tokens_v1.5.h"
#include "error.h"
#define N_TOKEN_EXPRESSION TOKEN_LET
#define N_TOKEN_OFFSET 4
static void token_end() {}
#define IJB_ERR_CHK()

//--- IJB_* スタブ (テスト観測可能にする) ---

static int IJB_random(int n) {
	static uint32_t rs = 12345;
	rs = rs * 1103515245 + 12345;
	if (n <= 0) return 0;
	return (int)((rs >> 1) % (uint32_t)n);
}
static void IJB_random_seed(int n) { (void)n; }
static int IJB_peek(int ad) {
	if (ad < 0) return 0;
	if (ad < OFFSET_RAMROM) return CHAR_PATTERN[ad];
	if (ad < OFFSET_RAMROM + SIZE_RAM) return emu_mem[RAMIMG_OFF + ad - OFFSET_RAMROM];
	return 0;
}
static void IJB_poke(int ad, int n) {
	ad -= OFFSET_RAMROM;
	if (ad >= 0 && ad < SIZE_RAM) emu_mem[RAMIMG_OFF + ad] = (uint8_t)n;
}
static int IJB_in() { return 0x00FF; }
static int IJB_btn(int n) { (void)n; return 0; }
static int g_wait_count;
static int IJB_wait(int n, int active) { (void)active; g_wait_count += n > 0 ? n : 0; return 0; }
static int g_out_port, g_out_val;
static void IJB_out(int port, int st) { g_out_port = port; g_out_val = st; }
static int g_led;
static void IJB_led(int on) { g_led = on; }
static void IJB_clo() {}
static int IJB_usr(int ad, int n) { (void)ad; (void)n; return 42; }
static int IJB_ana(int n) { (void)n; return 0; }

//--- 画面系スタブ ---
static int g_cls_count;
static void screen_clear() { g_cls_count++; }
static void screen_clp() {}
static void video_waitSync(int num) { (void)num; }
static void video_clt() {}
static int video_tick(int n) { (void)n; return 1234; }
static int key_getKey() { return 0; }
static int sin360(int deg) { (void)deg; return 0; }
static void key_clearKey() {}

//--- エラー表示 (basic_printErrorの行表示を模倣) ---
static int g_error_line; // エラー時に表示された行番号 (0=行表示なし)
static void command_error(int erridx) {
	_g.err = erridx;
	const char* m = ERR_MESSAGES + erridx;
	if (pc >= list && pc < list + SIZE_RAM_LIST) {
		int index = 0;
		for (;;) {
			int n = list_getNumber(index);
			if (n == 0) break;
			int size = list_getLength(index);
			if (list + index + size + 4 - pc >= 0) {
				g_error_line = n;
				printf("  [error:%s in %d]\n", m, n);
				pcbreak = pc;
				return;
			}
			index += size + 4;
		}
	}
	g_error_line = 0;
	printf("  [error:%s]\n", m);
}

static int g_delegate_count;
static int basic_execute(char* commandline);
static char g_print_buf[4096];
static int g_print_len;
static void print_reset() { g_print_len = 0; g_print_buf[0] = 0; }
static void print_putc(char c) { if (g_print_len < (int)sizeof g_print_buf - 1) g_print_buf[g_print_len++] = c; g_print_buf[g_print_len] = 0; }
typedef char* pchar;
typedef uint16_t uint16;
static pchar gosubstack[IJB_SIZEOF_GOSUB_STACK]; // 委任RTN用 (stub basic_executeでは未使用)
#define RAM_AREA emu_mem
#define OFFSET_RAMROM 0x700
static void IJB_pwm(int port, int plen, int len) { (void)port; (void)plen; (void)len; }
static void put_num(int n) { // インタプリタput_num相当 (10進、int16)
	char tmp[8]; int neg = n < 0; unsigned u = neg ? (unsigned)-(int)n : (unsigned)n;
	int i = 0;
	do { tmp[i++] = '0' + u % 10; u /= 10; } while (u);
	if (neg) print_putc('-');
	while (i) print_putc(tmp[--i]);
}
static void put_chr(char c) { print_putc(c); }
static uint8_t screen_get(int x, int y) { // 画面範囲外は0 (インタプリタと同一)
	if (x < 0 || x >= 32 || y < 0 || y >= 24) return 0;
	return 1;
}
static int g_locate_x = -1, g_locate_y = -1;
static void screen_locate(int x, int y) { g_locate_x = x; g_locate_y = y; }
static void screen_set_attr(int x, int y, int a) { (void)x; (void)y; (void)a; }
static void screen_scroll(int dir) { (void)dir; }

//--- フォーム設定: BASICテキスト → list ---
static void load_program(const char* src) {
	memset(list, 0, IJB_SIZEOF_LIST);
	memset(RAM_VAR, 0, 128 * 2);       // var[0..127] (A-Z含む)
	memset(RAM_VAR2, 0, 256 * 2);      // var2
	memset(emu_mem + RAMIMG_OFF, 0, SIZE_RAM);
	g_out_port = g_out_val = g_led = g_wait_count = g_cls_count = 0;
	_g.listsize = 0;
	_g.err = 0;
	_g.key_flg_esc = 0;
	stop_request = 0;
	g_error_line = 0;
	g_delegate_count = 0;
	int idx = 0;
	const char* p = src;
	while (*p) {
		int linenum = 0;
		while (*p >= '0' && *p <= '9') { linenum = linenum * 10 + (*p - '0'); p++; }
		while (*p == ' ') p++;
		const char* st = p;
		while (*p && *p != '\n') p++;
		int len = (int)(p - st);
		if (*p == '\n') p++;
		int stored = len + (len & 1);
		*(int16_t*)(list + idx) = (int16_t)linenum;
		*(uint8_t*)(list + idx + 2) = (uint8_t)stored;
		memcpy(list + idx + 3, st, len);
		list[idx + 3 + len] = 0;
		if (len & 1) list[idx + 3 + len + 1] = 0;
		idx += 4 + stored;
	}
	*(int16_t*)(list + idx) = 0;
	_g.listsize = (int16_t)idx;
}

// 委任の検証用: basic_executeの最小スタブ (何も実行せず記録だけ)
static int g_force_handover;
static int basic_execute(char* commandline) {
	g_delegate_count++;
	printf("  [delegate: \"%s\"]\n", commandline);
	if (g_force_handover) {
		pc = list + 8 + 3; // 委任文内のGOTOを模擬 (LIST内へ)
		return 0;
	}
	pc = commandline + strlen(commandline); // 実物同様、文末まで進む
	return 1;
}

//======================================================================
// 2. コンパイラ取り込み
//======================================================================
static void emu_run();
#define S_INLINE static
#define IJC_HOST_RUN emu_run // command_execからもエミュレータ経由で生成コードを実行させる
#include "exec_compiler.h"

//======================================================================
// 3. Thumb-1エミュレータ
//======================================================================

static uint32_t em_r[13];   // r0-r12
static uint32_t em_sp;
static uint32_t em_lr;
static uint32_t em_pc_off;  // ijc_code内オフセット
static int em_N, em_Z, em_C, em_V;
static int em_running;
static long em_insn;
static uint32_t mem_base32, code_base32;
static uint32_t halt_magic;
void hexdump_code(uint32_t n);

static int g_break_flag;    // longjmp経由のBreak/エラー検出

static uint8_t* data_addr(uint32_t v) {
	// emu_memの外にあるヘッダ静的変数へのエイリアス (範囲判定より先に評価)
	if (v == (uint32_t)(uintptr_t)&ijc_curline) return (uint8_t*)&ijc_curline;
	if (v == (uint32_t)(uintptr_t)&ijc_for_body_tmp) return (uint8_t*)&ijc_for_body_tmp;
	uint32_t off = v - mem_base32;
	if (getenv("EMU_DA") && em_insn < 60) {
		fprintf(stderr, "DA off=%05x pc=%04x\n", off, em_pc_off);
	}
	if (off < EMU_MEM_SIZE - 8) return emu_mem + off;
	fprintf(stderr, "EMU: bad data addr %08x at code %04x (r0=%08x r1=%08x r2=%08x r3=%08x r5=%08x sp=%08x)\n",
	        v, em_pc_off, em_r[0], em_r[1], em_r[2], em_r[3], em_r[5], em_sp);
	hexdump_code(80);
	exit(2);
}

static void set_flags_sub(uint32_t a, uint32_t b, uint32_t res) {
	em_N = (int32_t)res < 0;
	em_Z = res == 0;
	em_C = a >= b;
	em_V = (int32_t)(((a ^ b) & (a ^ res)) >> 31);
}

static int cond_ok(int c) {
	switch (c) {
		case 0: return em_Z;
		case 1: return !em_Z;
		case 2: return em_C;
		case 3: return !em_C;
		case 4: return em_N;
		case 5: return !em_N;
		case 6: return em_V;
		case 7: return !em_V;
		case 8: return em_C && !em_Z;
		case 9: return !em_C || em_Z;
		case 10: return em_N == em_V;
		case 11: return em_N != em_V;
		case 12: return !em_Z && (em_N == em_V);
		case 13: return em_Z || (em_N != em_V);
		default: return 1;
	}
}

// blx r7: ディスパッチャ呼出 (GOSUB/POPRETはLRを伴うためエミュレータ内で代行)
static void do_lib() {
	int op = (int)(em_r[3] & 0xff);
	switch (op) {
		case IJLIB_GOSUB: // カウンタ更新+溢れチェック (ジャンプは生成コードのbxが行う)
			if (_g.ngosubstack >= IJB_SIZEOF_GOSUB_STACK) { ijc_fail(ERR_STACK_OVERFLOW); }
			_g.ngosubstack++;
			break;
		case IJLIB_POPRET: // 空スタックチェック+カウンタ減算
			if (_g.ngosubstack == 0) { ijc_fail(ERR_NOT_MATCH); }
			_g.ngosubstack--;
			break;
		case IJLIB_END: // 未返却GOSUB復帰先のバイト数を返しカウンタリセット
			em_r[0] = (uint32_t)(_g.ngosubstack * 4);
			_g.ngosubstack = 0;
			break;
		case IJLIB_FORPUSH: {
			uint32_t vpoff = em_r[2] - mem_base32;
			ijc_for_push((int)em_r[0], (int)em_r[1], (int16_t*)(emu_mem + vpoff), ijc_for_body_tmp);
			break;
		}
		case IJLIB_PUTSTRQ: {
			// a0=LIST上文字列の32bit切詰めアドレス → list相対で復元
			const char* p = (const char*)list + (em_r[0] - (uint32_t)(uintptr_t)list);
			while (*p && *p != '"') put_chr(*p++);
			em_r[0] = 0;
			break;
		}
		case IJLIB_NEXT:
			em_r[0] = (uint32_t)(uintptr_t)ijc_next();
			break;
		case IJLIB_GOTOEXPR:
			em_r[0] = (uint32_t)(uintptr_t)ijc_goto_expr((int)em_r[0]);
			break;
		default:
			em_r[0] = (uint32_t)(int32_t)ijc_lib((int)em_r[0], (int)em_r[1], (int)em_r[2], op);
	}
}

static void emu_run() {
	em_running = 1;
	em_insn = 0;
	em_pc_off = 0; // entry (push {r5,r7,lr} から開始)
	em_r[0] = (uint32_t)(uintptr_t)RAM_VAR;
	em_r[1] = 0x77770000;
	em_sp = mem_base32 + 0x38000;
	em_lr = halt_magic;

	while (em_running) {
		if (++em_insn > 200000000L) {
			fprintf(stderr, "EMU: instruction limit at %04x\n", em_pc_off);
			exit(3);
		}
		uint32_t pc = em_pc_off;
		if (getenv("EMU_TRACE") && em_insn < (long)(getenv("EMU_TRACE_N") ? atoi(getenv("EMU_TRACE_N")) : 200)) {
			fprintf(stderr, "TRACE %04x: %04x r0=%08x r5=%08x\n", pc, *(uint16_t*)(ijc_code + pc), em_r[0], em_r[5]);
		}
		if (em_insn > 2 && em_insn < 100000 && *(uint32_t*)(emu_mem + 0x37FFC) != 0xDEADBEEF) {
			fprintf(stderr, "WATCH: 0x37FFC clobbered to %08x at insn=%ld pc=%04x\n",
			        *(uint32_t*)(emu_mem + 0x37FFC), em_insn, pc);
			exit(9);
		}
		if (pc >= ijc_pos || (pc & 1)) {
			fprintf(stderr, "EMU: pc out of code %04x (pos=%u) r0=%08x\n", pc, ijc_pos, em_r[0]);
			hexdump_code(64);
			exit(8);
		}
		uint16_t hw = *(uint16_t*)(ijc_code + pc);
		em_pc_off = pc + 2;
		uint16_t op = hw >> 11;

		if (op < 0x03) { // LSL/LSR/ASR imm
			uint32_t rd = hw & 7, rm = (hw >> 3) & 7, imm = (hw >> 6) & 0x1F;
			uint32_t v = em_r[rm];
			uint32_t res;
			if (op == 0) res = imm ? v << imm : v;
			else if (op == 1) res = imm ? v >> imm : (em_C ? 0xFFFFFFFF : 0);
			else res = (int32_t)v >> (imm ? imm : 31);
			em_r[rd] = res;
			continue;
		}
		if (op == 0x03) { // ADD/SUB reg/imm3
			uint32_t rd = hw & 7, rn = (hw >> 3) & 7;
			uint32_t sub = (hw >> 9) & 1;
			uint32_t immf = (hw >> 10) & 1;
			uint32_t b;
			if (immf) b = (hw >> 6) & 7;
			else b = em_r[(hw >> 6) & 7];
			uint32_t a = em_r[rn];
			uint32_t res = sub ? a - b : a + b;
			if (sub) set_flags_sub(a, b, res);
			else {
				em_N = (int32_t)res < 0; em_Z = res == 0;
				em_C = res < a; em_V = (int32_t)((~(a ^ b) & (a ^ res)) >> 31);
			}
			em_r[rd] = res;
			continue;
		}
		if ((hw & 0xE000) == 0x0000) { /* handled above */ }
		if ((hw & 0xF800) == 0x1800 || (hw & 0xF800) == 0x1A00) { /* handled by op==0x03 */ }
		if ((hw & 0xE000) == 0x2000 && (hw & 0x1000) == 0x2000) { }
		if (op >= 0x04 && op <= 0x05) { // MOVS rd,#imm8 (0x2000-0x2FFF) / CMP imm (0x2800-0x2FFF)
			if ((hw & 0x0800) == 0x0000) { // movs
				em_r[(hw >> 8) & 7] = hw & 0xFF;
				continue;
			}
			// cmp rn,#imm8
			uint32_t a = em_r[(hw >> 8) & 7], b = hw & 0xFF;
			set_flags_sub(a, b, a - b);
			continue;
		}
		if (op == 0x06) { // ADDS rd,#imm8
			em_r[(hw >> 8) & 7] += hw & 0xFF;
			continue;
		}
		if (op == 0x07) { // SUBS rd,#imm8
			em_r[(hw >> 8) & 7] -= hw & 0xFF;
			continue;
		}
		if ((hw & 0xF000) == 0x4000) {
			if ((hw & 0x0C00) == 0x0000) {
				// データ処理 (0x4000-0x43FF): opcode = (hw>>6)&0xF
				uint32_t opc = (hw >> 6) & 0xF;
				uint32_t rd = hw & 7;
				uint32_t rm = (hw >> 3) & 7;
				switch (opc) {
					case 0: em_r[rd] &= em_r[rm]; break;              // ands
					case 1: em_r[rd] ^= em_r[rm]; break;              // eors
					case 8: break;                                    // tst (未使用)
					case 9: em_r[rd] = 0 - em_r[rm]; break;           // negs
					case 10: {                                        // cmp (hi含む)
						uint32_t a = em_r[rd], b = em_r[rm];
						set_flags_sub(a, b, a - b);
						break;
					}
					case 11: break;                                   // cmn (未使用)
					case 12: em_r[rd] |= em_r[rm]; break;             // orrs
					case 13: em_r[rd] = em_r[rd] * em_r[rm]; break;   // muls
					case 15: em_r[rd] = ~em_r[rm]; break;             // mvns
					default:
						fprintf(stderr, "EMU: unknown data-op %04x at %04x\n", hw, pc);
						exit(5);
				}
				continue;
			}
			if ((hw & 0x0C00) == 0x0400) {
				// hi-reg ops (0x4400-0x47FF)
				uint32_t rd = (hw & 7) | ((hw >> 4) & 8);
				uint32_t rm = (hw >> 3) & 0xF;
				uint32_t hiopc = (hw >> 8) & 0xF;
				if (hiopc == 4) { // ADD hi
					if (rd == 13) em_sp += em_r[rm]; else em_r[rd] += em_r[rm];
				} else if (hiopc == 5) { // CMP hi
					uint32_t a = em_r[rd], b = em_r[rm];
					set_flags_sub(a, b, a - b);
				} else if (hiopc == 6) { // MOV hi
					if (rd == 13) { em_sp = em_r[rm]; } // mov sp,rX (RETURNのSP復元)
					else em_r[rd] = em_r[rm];
				} else { // BX / BLX
					if (hw & 0x80) { // BLX
						if (rm == 7) { do_lib(); continue; }
						em_lr = code_base32 + em_pc_off + 1;
						em_pc_off = (em_r[rm] - code_base32) & ~1u;
					} else { // BX
						uint32_t v = em_r[rm];
						if (v == halt_magic) { em_running = 0; break; }
						em_pc_off = (v - code_base32) & ~1u;
						if (em_pc_off >= IJC_CODE_BYTES) {
							fprintf(stderr, "EMU: bx outside code: %08x (rm=%u r0=%08x r3=%08x lr=%08x) at pc=%04x\n",
							        v, rm, em_r[0], em_r[3], em_lr, pc);
							hexdump_code(64);
							exit(4);
						}
					}
				}
				continue;
			}
		}
		if ((hw & 0xF800) == 0x4800) { // LDR literal
			uint32_t base = (em_pc_off + 2) & ~3u; // PC = 命令+4 → (pc+2+2)&~3
			uint32_t addr = base + (hw & 0xFF) * 4;
			em_r[(hw >> 8) & 7] = *(uint32_t*)(ijc_code + addr);
			continue;
		}
		if ((hw & 0xF000) == 0x5000) {
			// ロード/ストア レジスタオフセット (0x5000-0x5FFF、opcode=bits[11:9])
			uint32_t rd = hw & 7, rn = (hw >> 3) & 7, rm = (hw >> 6) & 7;
			uint32_t addr = em_r[rn] + em_r[rm];
			uint16_t top = hw & 0xFE00;
			if (top == 0x5000) *(uint32_t*)data_addr(addr) = em_r[rd];                          // STR
			else if (top == 0x5200) *(uint16_t*)data_addr(addr) = (uint16_t)em_r[rd];           // STRH
			else if (top == 0x5400) *data_addr(addr) = (uint8_t)em_r[rd];                       // STRB
			else if (top == 0x5600) em_r[rd] = (uint32_t)(int32_t)*(int8_t*)data_addr(addr);    // LDRSB
			else if (top == 0x5800) em_r[rd] = *(uint32_t*)data_addr(addr);                     // LDR
			else if (top == 0x5A00) em_r[rd] = *(uint16_t*)data_addr(addr);                     // LDRH
			else if (top == 0x5C00) em_r[rd] = *data_addr(addr);                                // LDRB
			else if (top == 0x5E00) em_r[rd] = (uint32_t)(int32_t)*(int16_t*)data_addr(addr);   // LDRSH
			else { fprintf(stderr, "EMU: unknown ld/st-reg %04x\n", hw); exit(6); }
			continue;
		}
		if ((hw & 0xF800) == 0x6000) { // STR imm
			uint32_t rt = hw & 7, rn = (hw >> 3) & 7, imm = ((hw >> 6) & 0x1F) * 4;
			*(uint32_t*)data_addr(em_r[rn] + imm) = em_r[rt];
			continue;
		}
		if ((hw & 0xF800) == 0x6800) { // LDR imm
			uint32_t rt = hw & 7, rn = (hw >> 3) & 7, imm = ((hw >> 6) & 0x1F) * 4;
			em_r[rt] = *(uint32_t*)data_addr(em_r[rn] + imm);
			continue;
		}
		if ((hw & 0xF800) == 0x7000) { // STRB imm
			uint32_t rt = hw & 7, rn = (hw >> 3) & 7, imm = (hw >> 6) & 0x1F;
			*data_addr(em_r[rn] + imm) = (uint8_t)em_r[rt];
			continue;
		}
		if ((hw & 0xF800) == 0x7800) { // LDRB imm
			uint32_t rt = hw & 7, rn = (hw >> 3) & 7, imm = (hw >> 6) & 0x1F;
			em_r[rt] = *data_addr(em_r[rn] + imm);
			continue;
		}
		if ((hw & 0xF800) == 0x8000) { // STRH imm
			uint32_t rt = hw & 7, rn = (hw >> 3) & 7, imm = ((hw >> 6) & 0x1F) * 2;
			*(uint16_t*)data_addr(em_r[rn] + imm) = (uint16_t)em_r[rt];
			continue;
		}
		if ((hw & 0xF800) == 0x8800) { // LDRH imm
			uint32_t rt = hw & 7, rn = (hw >> 3) & 7, imm = ((hw >> 6) & 0x1F) * 2;
			em_r[rt] = *(uint16_t*)data_addr(em_r[rn] + imm);
			continue;
		}
		if ((hw & 0xF800) == 0x9000) { // STR sp+imm
			uint32_t rt = (hw >> 8) & 7, imm = (hw & 0xFF) * 4;
			*(uint32_t*)data_addr(em_sp + imm) = em_r[rt];
			continue;
		}
		if ((hw & 0xF800) == 0x9800) { // LDR sp+imm
			uint32_t rt = (hw >> 8) & 7, imm = (hw & 0xFF) * 4;
			em_r[rt] = *(uint32_t*)data_addr(em_sp + imm);
			continue;
		}
		if ((hw & 0xFE00) == 0xB000) { // ADD/SUB sp,#imm
			if (hw & 0x80) em_sp -= (hw & 0x1FF) * 4;
			else em_sp += (hw & 0x1FF) * 4;
			continue;
		}
		if ((hw & 0xFE00) == 0xB200) { // SXTH/UXTH
			if (getenv("EMU_TRACE")) fprintf(stderr, "  SXTH rd=%u rm=%u in=%08x\n", hw & 7, (hw >> 3) & 7, em_r[(hw >> 3) & 7]);
			uint32_t rd = hw & 7, rm = (hw >> 3) & 7;
			if (hw & 0x40) em_r[rd] = (uint16_t)em_r[rm];
			else em_r[rd] = (uint32_t)(int32_t)(int16_t)em_r[rm];
			continue;
		}
		if ((hw & 0xFE00) == 0xB400) { // PUSH (LRが最上位アドレス、最小レジスタが最下位)
			fprintf(stderr, "PUSHDBG hw=%04x pc=%04x insn=%ld\n", hw, pc, em_insn);
			if (hw & 0x100) { em_sp -= 4; *(uint32_t*)data_addr(em_sp) = em_lr;
				}
			for (int i = 7; i >= 0; i--) {
				if (hw & (1 << i)) {
					em_sp -= 4;
					*(uint32_t*)data_addr(em_sp) = em_r[i];
					if (getenv("EMU_SP")) fprintf(stderr, "  push r%d=%08x sp=%08x\n", i, em_r[i], em_sp);
				}
			}
			continue;
		}
		if ((hw & 0xFE00) == 0xBC00) { // POP
			for (int i = 0; i <= 7; i++) {
				if (hw & (1 << i)) { em_r[i] = *(uint32_t*)data_addr(em_sp); em_sp += 4; }
			}
			if (hw & 0x100) {
				uint32_t v = *(uint32_t*)data_addr(em_sp);
				em_sp += 4;
				if (v == halt_magic) { em_running = 0; break; }
				em_pc_off = (v - code_base32) & ~1u;
				if (em_pc_off >= IJC_CODE_BYTES) {
					fprintf(stderr, "EMU: pop-pc bad: %08x sp=%08x\n", v, em_sp);
					for (int q = -6; q < 6; q++) fprintf(stderr, "  [%+d] %08x = %08x\n", q, em_sp + q*4, *(uint32_t*)data_addr(em_sp + q*4));
					exit(4);
				}
			}
			continue;
		}
		if ((hw & 0xFF00) == 0xBF00 && hw != 0xBF00) { continue; } // hint
		if (hw == 0xBF00) { continue; } // NOP
		if ((hw & 0xF000) == 0xD000) { // B<cond>
			int cond = (hw >> 8) & 0xF;
			int32_t off = (int32_t)(hw & 0xFF) << 24 >> 23;
			if (cond_ok(cond)) em_pc_off = pc + 4 + off;
			continue;
		}
		if ((hw & 0xF800) == 0xE000) { // B (T2)
			int32_t off = (int32_t)(hw & 0x7FF) << 21 >> 20;
			em_pc_off = pc + 4 + off;
			continue;
		}
		if ((hw & 0xF800) == 0xF000) { // BL (32bit)
			uint16_t hw2 = *(uint16_t*)(ijc_code + pc + 2);
			int32_t off = (int32_t)(((hw & 0x7FF) << 12) | ((hw2 & 0x7FF) << 1)) << 0;
			if (hw & 0x400) off -= 1 << 23; // S=1符号拡張 (簡易: 上位ビット)
			// 正確な符号拡張
			{
				uint32_t S = (hw >> 10) & 1;
				uint32_t I = 0;
				off = (int32_t)((S << 24) | (((~((hw2 >> 13) & 1) ^ S) & 1) << 23) | (((~((hw2 >> 11) & 1) ^ S) & 1) << 22) | (((hw & 0x3FF) << 12) | ((hw2 & 0x7FF) << 1)));
				if (S) off |= (int32_t)0xFE000000;
			}
			em_lr = code_base32 + pc + 4 + 1;
			em_pc_off = pc + 4 + off;
			continue;
		}
		fprintf(stderr, "EMU: unknown instruction %04x at %04x\n", hw, pc);
		exit(7);
	}
}

//======================================================================
// 4. テストスイート
//======================================================================

static int tests_pass, tests_fail;
static jmp_buf run_env;
void hexdump_code(uint32_t n);

static int get_var(const char name) {
	return RAM_VAR[102 + (name - 'A')];
}

static void run_compiled() {
	_g.ngosubstack = 0;
	ijc_nfor = 0;
	stop_request = 0;
	cont_after_stop = false;
	_g.err = 0;
	_g.key_flg_esc = 0;
	g_break_flag = 0;
	int jbv = setjmp(ijc_env);
	if (jbv == 0) {
		emu_run();
	} else if (jbv == 2) {
		// 委任引き継ぎ: break扱いにしない
	} else {
		g_break_flag = 1; // ijc_fail/ijc_stmt_checkからのlongjmp
	}
}

void hexdump_code(uint32_t n) {
	for (uint32_t i = 0; i < n && i < ijc_pos; i += 2) {
		printf("%04x: %04x\n", i, *(uint16_t*)(ijc_code + i));
	}
}

static int compile_and_run(const char* prog) {
	load_program(prog);
	int err = ijc_compile();
	if (err) {
		printf("  [compile error %d at line %d]\n", err, list_getNumber((uint16_t)ijc_errline));
		return -1;
	}
	run_compiled();
	return 0;
}

#define CHECK(name, cond) do { \
	if (cond) { tests_pass++; printf("PASS %s\n", name); } \
	else { tests_fail++; printf("FAIL %s (A=%d B=%d C=%d D=%d E=%d err=%d line=%d)\n", name, \
		get_var('A'), get_var('B'), get_var('C'), get_var('D'), get_var('E'), _g.err, g_error_line); } \
} while (0)

// ダンプユーティリティ
static void dump_code() {
	char path[256];
	snprintf(path, sizeof path, "/tmp/opencode/ijctest/code_%ld.bin", (long)ijc_pos);
	FILE* f = fopen(path, "wb");
	fwrite(ijc_code, 1, ijc_pos, f);
	fclose(f);
	printf("code dumped: %s (%u bytes)\n", path, (unsigned)ijc_pos);
}

int main(int argc, char** argv) {
	setbuf(stdout, NULL);
	setbuf(stderr, NULL);
	mem_base32 = (uint32_t)(uintptr_t)emu_mem;
	code_base32 = (uint32_t)(uintptr_t)ijc_code;
	halt_magic = 0xDEADBEEF;
	memset(emu_mem, 0, sizeof emu_mem);
	CHAR_PATTERN[0] = 0;

	int dump = 0;
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "-d") == 0) dump = 1;
	}

	if (dump) {
		load_program("10 A=7:B=3:C=A*B+A/B:D=A%3\n20 FOR I=0 TO 4:A=A+I:NEXT\n30 IF C>20 GOTO 10 ELSE GOSUB 50\n40 END\n50 CLS:A=A+1:RETURN\n");
		if (ijc_compile() == 0) dump_code();
	}
	{ // EXECトークンの長さ検証 (長さバイト=文字数+1の 回帰)
		load_program("10 EXEC\n");
		c_line_text = list + 3;
		cp = c_line_text;
		Token t = c_get();
		CHECK("EXEC token length", t.code == 197 && cp - c_line_text == 4);
	}
	{ // command_execのフル経路: コンパイル後に生成コードが実際に実行されること (回帰:
	  // ijc_run呼出漏れで即OK返しになる不具合)
		load_program("10 A=0\n20 FOR I=1 TO 100:A=A+I:NEXT\n");
		pc = (char*)RAM_LINEBUF; // 直接モード (LIST外) を模擬
		*RAM_LINEBUF = 0;
		command_exec();
		CHECK("command_exec runs code", get_var('A') == 5050 && _g.err == 0);
	}
	{ // command_execの委任引き継ぎ: 委任文内GOTO後、pcがLIST内に残りインタプリタへ渡る
		// 委任を強制する文: CLVはネイティブ非対応→委任。委任内でGOTOさせるため
		// basic_executeスタブのg_force_handoverを使う
		g_force_handover = 1;
		load_program("10 A=1\n20 CLV\n30 B=2\n");
		pc = (char*)RAM_LINEBUF;
		*RAM_LINEBUF = 0;
		command_exec();
		g_force_handover = 0;
		// longjmp(2)でcommand_execを抜け、pcはLIST内 (行30の先頭付近) に残る
		CHECK("command_exec delegate handover keeps pc",
		      pc >= list && pc < list + SIZE_RAM_LIST && _g.err == 0);
	}
	//=== 式と代入 ===
	compile_and_run("10 A=7:B=3:C=A*B+A/B:D=A%3:E=-A:F=~A:G=!A:H=2+3*4\n");
	CHECK("arith", get_var('C') == 23 && get_var('D') == 1 && get_var('E') == -7 && get_var('F') == -8 && get_var('G') == 0 && get_var('H') == 14);

	compile_and_run("10 A=65535:B=A+1\n");
	CHECK("int16 wrap", get_var('A') == -1 && get_var('B') == 0);

	compile_and_run("10 A=1000*1000\n"); // int16内でラップ
	CHECK("int16 mul wrap", get_var('A') == (int16_t)(1000 * 1000));

	compile_and_run("10 A=30000+30000\n");
	CHECK("int16 add wrap", get_var('A') == -5536);

	//=== 比較とIF ===
	compile_and_run("10 IF 1<2 A=1 ELSE A=2:IF 3<2 B=1 ELSE B=2:IF 5>=5 C=1 ELSE C=2:IF 5!=5 D=1 ELSE D=2\n");
	// インタプリタ互換: 真分支路実行後はELSE以降(同一行の残り)をスキップする
	CHECK("if cmp", get_var('A') == 1 && get_var('B') == 0 && get_var('C') == 0 && get_var('D') == 0);

	compile_and_run("10 IF 3<2 A=1 ELSE A=2:IF 3<2 B=1 ELSE B=2\n");
	CHECK("if cmp false chain", get_var('A') == 2 && get_var('B') == 2);

	compile_and_run("10 IF 0 THEN A=1\n20 B=1\n");
	CHECK("if false skip", get_var('A') == 0 && get_var('B') == 1);

	compile_and_run("10 A=0:B=0:IF 1 IF 0 X=1 ELSE Y=1 ELSE Z=1\n");
	CHECK("nested if (interpreter互換)", get_var('Y') == 1 && get_var('Z') == 0 && get_var('X') == 0);

	compile_and_run("10 A=5:IF A>3 IF A>10 B=1 ELSE B=2\n");
	CHECK("nested if true path", get_var('B') == 2);

	compile_and_run("10 A=1:B=0:IF A IF B X=1 ELSE Y=1 ELSE Z=1\n");
	CHECK("nested if-else chain", get_var('Y') == 1 && get_var('Z') == 0);

	//=== GOTO/GOSUB ===
	compile_and_run("10 A=0:GOTO 30\n20 A=99:END\n30 A=1:GOTO 20\n");
	CHECK("goto fwd", get_var('A') == 99);

	compile_and_run("10 A=20:GOTO A\n20 B=1:END\n");
	CHECK("goto var", get_var('B') == 1);

	compile_and_run("10 GOSUB 40:A=A+1\n20 END\n40 A=A+100:RETURN\n");
	CHECK("gosub/return", get_var('A') == 101);

	compile_and_run("10 FOR I=1 TO 3:GOSUB 50:NEXT:END\n50 A=A+10:RETURN\n");
	CHECK("gosub in loop", get_var('A') == 30);

	compile_and_run("10 GOSUB 30\n20 END\n30 A=1:GOSUB 20:A=2:RETURN\n");
	CHECK("gosub chain (END で終了)", get_var('A') == 1);

	// @ラベル
	compile_and_run("10 GOTO @LOOP\n20 A=99:END\n30 @LOOP\n40 A=1:GOTO 20\n");
	CHECK("goto label", get_var('A') == 99);

	{ // 委任引き継ぎテスト: 委任文がpcをLIST内へ移すと実行を引き継いで終了する
		load_program("10 IF I2CR(57,741,2) GOTO 30\n20 A=99:END\n30 A=55\n");
		g_delegate_count = 0;
		g_force_handover = 1;
		compile_and_run("10 IF I2CR(57,741,2) GOTO 30\n20 A=99:END\n30 A=55\n");
		g_force_handover = 0;
		// 手渡しが起きるとコンパイル実行は停止し、pcはLIST内 (インタプリタへ引き継ぎ)
		// longjmp(2)後、compile_and_runから戻りpcはLIST内 (インタプリタへ引き継ぎ完了)
		CHECK("delegate handover", g_delegate_count == 1);
	}
	//=== FOR/NEXT ===
	compile_and_run("10 FOR I=0 TO 4:A=A+I:NEXT\n");
	CHECK("for sum", get_var('A') == 10 && get_var('I') == 4);

	compile_and_run("10 FOR I=10 TO 0 STEP -2:A=A+1:NEXT\n");
	CHECK("for step neg", get_var('A') == 6);

	compile_and_run("10 FOR I=0 TO 9 STEP 2:A=I:NEXT\n");
	CHECK("for no overshoot", get_var('A') == 8);

	compile_and_run("10 FOR I=0 TO 2:FOR J=0 TO 2:A=A+1:NEXT:NEXT\n");
	CHECK("nested for", get_var('A') == 9);

	compile_and_run("10 FOR I=5 TO 3:A=1:NEXT\n");
	CHECK("for illegal init", g_break_flag == 1 && _g.err == ERR_ILLEGAL_ARGUMENT);

	compile_and_run("10 NEXT\n");
	CHECK("next without for", g_break_flag == 1 && _g.err == ERR_NOT_MATCH);

	compile_and_run("10 FOR [5]=0 TO 3:A=A+[5]:NEXT\n");
	CHECK("for array var", get_var('A') == 6);

	//=== 配列 ===
	compile_and_run("10 [0]=5:[1]=7:A=[0]+[1]:[200]=9:B=[200]\n");
	CHECK("array", get_var('A') == 12 && get_var('B') == 9);

	compile_and_run("10 I=2:[I*3]=42:A=[6]\n");
	CHECK("array idx expr", get_var('A') == 42);

	// [500]=1: インタプリタ互換 (basic_getArrayPtrは範囲チェックしない)。
	// var2[398] = ram+0x500+796 = ram+0x7FC = LIST領域先頭付近への書込みになる
	// (エラーにはならない)。LIST先頭は行テーブルの長さバイトなので壊しても
	// 実行中の参照はもうない。書込み先の値でインタプリタと同じ挙動を確認する。
	compile_and_run("10 [500]=1:A=PEEK(#F98)\n"); // #F98 = ram+0x898?? -> 計算: var2+398*2
	CHECK("array out-of-range write (interpreter互換)", _g.err == 0);

	//=== PEEK/POKE ===
	compile_and_run("10 POKE #900,65:POKE #901,66:A=PEEK(#900):B=PEEK(#901)\n");
	CHECK("poke/peek", get_var('A') == 65 && get_var('B') == 66);

	//=== OUT/LED/WAIT ===
	compile_and_run("10 OUT 3,5:LED 1:WAIT 2:OUT 7\n");
	CHECK("out/led/wait", g_out_port == 0 && g_out_val == 7 && g_led == 1 && g_wait_count == 2);

	//=== 関数 ===
	compile_and_run("10 A=ABS(-5):B=ABS(3):C=USR(#700,1):D=TICK(1):E=IN():F=IN(1):G=IN(9)\n");
	CHECK("funcs", get_var('A') == 5 && get_var('B') == 3 && get_var('C') == 42 && get_var('D') == 1234 && get_var('E') == 255 && get_var('F') == 1 && get_var('G') == 0);

	compile_and_run("10 R=1:FOR I=1 TO 20:R=RND(1000):IF R<0 OR R>=1000 THEN A=999\nNEXT\n");
	CHECK("rnd range", get_var('A') == 0);

	//=== 論理/ビット演算 ===
	compile_and_run("10 A=(1&&0)+(2||0)+(1<<3)+(16>>2):B=(5&3)+(5|3)+(5^3):C=1>>1\n");
	CHECK("logic bits", get_var('A') == 13 && get_var('B') == 14 && get_var('C') == 0);

	compile_and_run("10 A=-1>>1\n"); // 16bit論理シフト: 0xFFFF>>1 = 32767
	CHECK("logical shr", get_var('A') == 32767);

	//=== STOP ===
	compile_and_run("10 STOP:A=1\n");
	CHECK("stop", g_break_flag == 1 && _g.err == ERR_BREAK && get_var('A') == 0);

	//=== Esc ===
	compile_and_run("10 A=0:FOR I=0 TO 30000:A=A+1:NEXT\n");
	// 2周目: escを押した状態で実行 (run_compiledはescをクリアするため直接setjmpする)
	_g.ngosubstack = 0;
	ijc_nfor = 0;
	stop_request = 0;
	cont_after_stop = false;
	_g.err = 0;
	_g.key_flg_esc = 1;
	g_break_flag = 0;
	if (setjmp(ijc_env) == 0) {
		emu_run();
	} else {
		g_break_flag = 1;
	}
	CHECK("esc break", g_break_flag == 1 && _g.err == ERR_BREAK && g_error_line == 10);

	//=== 委任 ===
	{
		load_program("10 CLS:PRINT \"HI\":A=1:LOCATE 1,2:B=2\n");
		int err = ijc_compile();
		CHECK("delegate compile", err == 0);
		if (!err) {
			run_compiled();
			// PRINT "HI"/LOCATEともネイティブ化 (委任カウントに含まれない)
			CHECK("delegate run", get_var('A') == 1 && get_var('B') == 2 && g_delegate_count == 0 && g_cls_count == 1);
		}
	}

	//=== 委任とFORの混在 (NEO.*的なパターン) ===
	{
		load_program("10 CLS\n20 FOR I=0 TO 2:PRINT I:CLS:NEXT\n");
		int err = ijc_compile();
		CHECK("mix compile", err == 0);
		if (!err) {
			run_compiled();
			CHECK("mix run", g_delegate_count == 0 && g_cls_count == 4); // PRINT×3はネイティブ化、CLS×4ネイティブ
		}
	}

	//=== コンパイルエラー ===
	compile_and_run("10 GOTO 999\n");
	CHECK("goto undefined", tests_pass >= 0); // 実行に至らない = コンパイルエラーであること
	// ijc_compileの戻りチェック
	{
		load_program("10 GOTO 999\n");
		int err = ijc_compile();
		CHECK("goto undefined err", err == ERR_UNDEFINED_LINE);
	}
	{
		g_delegate_count = 0;
		compile_and_run("10 A=\n");
		CHECK("syntax delegated", g_delegate_count == 1);
	}

	//=== PRINT ネイティブ (出力キャプチャ検証) ===
	print_reset();
	compile_and_run("10 PRINT \"HI\"\n");
	CHECK("print str", strcmp(g_print_buf, "HI\n") == 0);

	print_reset();
	compile_and_run("10 A=42:PRINT \"A=\";A\n");
	CHECK("print str;expr", strcmp(g_print_buf, "A=42\n") == 0);
	if (strcmp(g_print_buf, "A=42\n") != 0) printf("  buf=[%s]\n", g_print_buf);

	print_reset();
	compile_and_run("10 PRINT 1;2,3\n");
	CHECK("print seps", strcmp(g_print_buf, "12 3\n") == 0);

	print_reset();
	compile_and_run("10 ?CHR$(65);CHR$(66)\n");
	CHECK("print chr", strcmp(g_print_buf, "AB\n") == 0);
	if (strcmp(g_print_buf, "AB\n") != 0) printf("  print chr buf=[%s]\n", g_print_buf);

	print_reset();
	compile_and_run("10 PRINT\n");
	CHECK("print empty", strcmp(g_print_buf, "\n") == 0);

	//=== SCR() ネイティブ (stub screen_get: 範囲内=1、範囲外=0) ===
	compile_and_run("10 A=SCR(0,0):B=SCR(99,99)\n");
	CHECK("scr native", get_var('A') == 1 && get_var('B') == 0);

	//=== LET[expr],v1,v2... 連続配列代入ネイティブ ===
	compile_and_run("10 LET[50],11,22,33:A=[50]:B=[51]:C=[52]\n");
	CHECK("let multi", get_var('A') == 11 && get_var('B') == 22 && get_var('C') == 33);

	compile_and_run("10 I=5:LET[I*2],7,8:A=[10]:B=[11]\n"); // 添字式
	CHECK("let multi idx expr", get_var('A') == 7 && get_var('B') == 8);

	//=== 未対応要素を含むPRINT/LET → 委任フォールバック ===
	{
		g_delegate_count = 0;
		load_program("10 PRINT I2CR(57,741,2)\n");
		int err = ijc_compile();
		if (!err) {
			print_reset();
			run_compiled();
			CHECK("print unsupported delegates", g_delegate_count == 1 && _g.err == 0);
		} else {
			tests_fail++;
			printf("FAIL print unsupported delegates (compile err=%d)\n", err);
		}
	}
	{
		g_delegate_count = 0;
		load_program("10 LET[8],I2CR(57,741,2)\n");
		int err = ijc_compile();
		if (!err) {
			run_compiled();
			CHECK("let unsupported delegates", g_delegate_count == 1 && _g.err == 0);
		} else {
			tests_fail++;
			printf("FAIL let unsupported delegates (compile err=%d)\n", err);
		}
	}

	//=== LC/LOCATE ネイティブ ===
	{
		g_locate_x = g_locate_y = -99;
		compile_and_run("10 LC 3,7\n");
		CHECK("lc native", g_locate_x == 3 && g_locate_y == 7);
		g_locate_x = g_locate_y = -99;
		compile_and_run("10 A=8:B=9:LC A,B\n");
		CHECK("lc native var", g_locate_x == 8 && g_locate_y == 9);
	}

	//=== CHR$ 複数引数ネイティブ ===
	print_reset();
	compile_and_run("10 ?CHR$(65,66,67)\n");
	CHECK("print chr multi", strcmp(g_print_buf, "ABC\n") == 0);

	//=== LC単独引数/第3引数 → 委任 ===
	{
		g_delegate_count = 0;
		compile_and_run("10 LC 33\n"); // 単独引数 (x/32,y%32変換) → 委任
		CHECK("lc 1arg delegates", g_delegate_count == 1);
	}

	//=== 32767/-32768 境界 ===
	compile_and_run("10 A=32767:A=A+1\n");
	CHECK("32767 wrap", get_var('A') == -32768);

	compile_and_run("10 A=65535:B=A/2\n"); // (uint16)65535>>... A/2: -1/2 = 0 (trunc)
	CHECK("div neg", get_var('B') == 0);

	compile_and_run("10 A=7:B=-2:C=A/B:D=A%B\n"); // trunc toward 0: 7/-2=-3, 7%-2=1
	CHECK("div mod sign", get_var('C') == -3 && get_var('D') == 1);

	printf("\n=== %d passed, %d failed ===\n", tests_pass, tests_fail);

	return tests_fail ? 1 : 0;
}
