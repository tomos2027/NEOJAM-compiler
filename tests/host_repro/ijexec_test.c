// 実機デリゲート経路のホスト再現テスト:
// フォーク本物の main.c (basic_execute/screen/psg等すべて) + 本物の exec_compiler.h
// + Thumb-1エミュレータ (harness.c移植) で、迷路プログラムの EXEC を実機と同じ経路で走らせる。
//
// ビルド:
//   gcc -O0 -g -w -std=gnu11 -funsigned-char -I IchigoJam_BASIC -I platsrc -I /home/honda/opencode_src/NEOJAM-compiler/src \
//       ijexec_test.c -o ijexec_test
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// main.cがincludeするscreen_extra.hを先に読む (ホストスタブ: NO_MEMCPY等の定義が先行必須)。
// リポジトリのmain.cはフォーク本来の物 (screen_extra.hをincludeしない) なので、ここで前置きする。
// ※ /tmpの作業コピーではmain.cへ直接includeを注入していたが、リポジトリではフォークを
//   変更しないためこの方式にする (guard付きなので二重includeも安全)
#include "platsrc/screen_extra.h"
#define main ijfork_unused_main // platsrc/system.h内のmain()を無効化
#include "IchigoJam_BASIC/main.c"
#undef main

//======================================================================
// Thumb-1エミュレータ (harness.cから移植、メモリマップはフォークの実物を使用)
//======================================================================

static void emu_run();
#define S_INLINE static
#define IJC_HOST_RUN emu_run
#include "exec_compiler.h"

#define IJC_HOST_RUN_EMU
static uint32_t em_r[13];
static uint32_t em_sp;
static uint32_t em_lr;
static uint32_t em_pc_off;
static int em_N, em_Z, em_C, em_V;
static int em_running;
static long em_insn;
static uint32_t mem_base32, code_base32;
static uint32_t halt_magic;
static uint8_t emu_stack[0x8000] __attribute__((aligned(8)));

static uint8_t* data_addr(uint32_t v) {
	if (v == (uint32_t)(uintptr_t)&ijc_curline) return (uint8_t*)&ijc_curline;
	if (v == (uint32_t)(uintptr_t)&ijc_for_body_tmp) return (uint8_t*)&ijc_for_body_tmp;
	if (v == (uint32_t)(uintptr_t)&stop_request) return (uint8_t*)&stop_request;
	if (v == (uint32_t)(uintptr_t)&cont_after_stop) return (uint8_t*)&cont_after_stop;
	{ // emuスタック (生成コード内アドレスは32bitに切り詰められているため一貫して比較する)
		uint32_t es = (uint32_t)(uintptr_t)emu_stack;
		if (v >= es && v < es + sizeof emu_stack)
			return emu_stack + (v - es);
	}
	uint32_t off = v - (uint32_t)(uintptr_t)ram;
	if (off < SIZE_RAM) return ram + off;
	fprintf(stderr, "EMU: bad data addr %08x at code %04x (r0=%08x r1=%08x r2=%08x r5=%08x sp=%08x)\n",
	        v, em_pc_off, em_r[0], em_r[1], em_r[2], em_r[5], em_sp);
	exit(2);
}

// 実機Cortex-M0+は非整列アクセスでHardFaultする。エミュレータでは見えないため検査する。
static void chk_align(uint32_t addr, uint32_t size, uint32_t pc_off) {
	if (addr % size) {
		fprintf(stderr, "EMU: UNALIGNED access %08x (size=%u) at code %04x -- 実機ではHardFault\n",
		        addr, size, pc_off);
		exit(20);
	}
}

static void chk_thumb(uint32_t target, uint32_t pc_off) {
	if ((target & 1) == 0) {
		fprintf(stderr, "EMU: bx/pop-pc to EVEN address %08x at code %04x -- 実機ではINVSTATE HardFault\n",
		        target, pc_off);
		exit(21);
	}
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

// blx r7: GOSUB/POPRETはLR操作を伴うためエミュレータ内で代行、他は実物ijc_libへ
static void do_lib() {
	int op = (int)(em_r[3] & 0xff);
	switch (op) {
		case IJLIB_GOSUB: // 深度更新+溢れチェック (ジャンプは生成コードのbxが行う)
			if (ijc_compiled_gosub_depth >= IJB_SIZEOF_GOSUB_STACK) { ijc_fail(ERR_STACK_OVERFLOW); }
			ijc_compiled_gosub_depth++;
			fprintf(stderr, "[GSB] depth=%d sp=%04x pc=%04x\n", ijc_compiled_gosub_depth, em_sp - mem_base32, em_pc_off);
			break;
		case IJLIB_POPRET: // 空スタックチェック+深度減算
			if (ijc_compiled_gosub_depth == 0) { ijc_fail(ERR_NOT_MATCH); }
			ijc_compiled_gosub_depth--;
			fprintf(stderr, "[RTN] depth=%d sp=%04x pc=%04x\n", ijc_compiled_gosub_depth, em_sp - mem_base32, em_pc_off);
			break;
		case IJLIB_END: // 未返却GOSUB復帰先のバイト数を返し深度リセット
			em_r[0] = (uint32_t)(ijc_compiled_gosub_depth * 4);
			ijc_compiled_gosub_depth = 0;
			break;
		case IJLIB_FORPUSH: {
			uint32_t vpoff = em_r[2] - (uint32_t)(uintptr_t)ram;
			fprintf(stderr, "[FORPUSH] nfor=%d pc=%04x vpoff=%d to=%d sp=%04x\n", ijc_nfor + 1, em_pc_off, vpoff, (int)em_r[1], em_sp - mem_base32);
			ijc_for_push((int)em_r[0], (int)em_r[1], (int16_t*)(ram + vpoff), ijc_for_body_tmp);
			break;
		}
		case IJLIB_PUTSTRQ: {
			// a0=LIST上文字列の32bit切詰めアドレス → list相対で復元 (64bitホスト対応)
			const char* p = (const char*)list + (em_r[0] - (uint32_t)(uintptr_t)list);
			while (*p && *p != '"') putchar(*p++);
			em_r[0] = 0;
			break;
		}
		case IJLIB_NEXT:
			fprintf(stderr, "[NEXT before] nfor=%d pc=%04x sp=%04x\n", ijc_nfor, em_pc_off, em_sp - mem_base32);
			em_r[0] = (uint32_t)(uintptr_t)ijc_next();
			break;
		case IJLIB_GOTOEXPR:
			em_r[0] = (uint32_t)(uintptr_t)ijc_goto_expr((int)em_r[0]);
			break;
		case IJLIB_DELEGATE: {
			static long dcnt;
			int _li = (int)em_r[0], _off = (int)em_r[1], _nx = (int)em_r[2];
			char _buf[64]; int _n = 0;
			if (dcnt < 8) {
				const char* _s2 = ram + 0x700 + _li + 3 + _off; int _m = 0;
				while (_s2[_m] && _s2[_m] != ':' && _m < 40) { _buf[_m] = _s2[_m]; _m++; }
				_buf[_m] = 0;
				fprintf(stderr, "[del-in %ld] li=%d off=%d next=%d stmt=[%s] pc=%p\n", dcnt, _li, _off, _nx, _buf, (void*)pc);
			}
			const char* _src = ram + 0x700 + _li + 3 + _off;
			while (_src[_n] && _src[_n] != ':' && _n < 40) { _buf[_n] = _src[_n]; _n++; }
			_buf[_n] = 0;
			em_r[0] = (uint32_t)(int32_t)ijc_lib((int)em_r[0], (int)em_r[1], (int)em_r[2], op);
			dcnt++;
			if (dcnt <= 8) fprintf(stderr, "[del-out %ld] ret=%d pc=%p err=%d\n", dcnt, (int)(int32_t)em_r[0], (void*)pc, _g.err);
			if (dcnt > 200000) { fprintf(stderr, "DELEGATE TOTAL: %ld\n", dcnt); exit(42); }
			break;
		}
		default:
			em_r[0] = (uint32_t)(int32_t)ijc_lib((int)em_r[0], (int)em_r[1], (int)em_r[2], op);
			if (getenv("ALLOPS")) fprintf(stderr, "[op %d] pc=%04x r0=%08x\n", op, em_pc_off, em_r[0]);
	}
}

static void emu_run() {
	em_running = 1;
	em_insn = 0;
	em_pc_off = 0;
	em_r[0] = (uint32_t)(uintptr_t)RAM_VAR;
	em_r[1] = 0x77770000;
	em_sp = (uint32_t)(uintptr_t)emu_stack + sizeof emu_stack - 0x1000;
	em_lr = halt_magic;

	while (em_running) {
		if (++em_insn > 500000000L) {
			fprintf(stderr, "EMU: instruction limit at %04x\n", em_pc_off);
			exit(3);
		}
		uint32_t pc = em_pc_off;
		if (em_insn > (getenv("INSFROM")?atoi(getenv("INSFROM")):35) && em_insn < (getenv("INSTO")?atoi(getenv("INSTO")):75)) {
			fprintf(stderr, "I %ld %04x: %04x r0=%08x r3=%d r5=%08x\n", em_insn, pc, *(unsigned short*)(ijc_code+pc), em_r[0], em_r[3]&0xff, em_r[5]);
		}
		if (pc >= ijc_pos || (pc & 1)) {
			fprintf(stderr, "EMU: pc out of code %04x (pos=%u) r0=%08x\n", pc, ijc_pos, em_r[0]);
			exit(8);
		}
		uint16_t hw = *(uint16_t*)(ijc_code + pc);
		em_pc_off = pc + 2;
		uint16_t op = hw >> 11;

		if (op < 0x03) {
			uint32_t rd = hw & 7, rm = (hw >> 3) & 7, imm = (hw >> 6) & 0x1F;
			uint32_t v = em_r[rm];
			uint32_t res;
			if (op == 0) res = imm ? v << imm : v;
			else if (op == 1) res = imm ? v >> imm : (em_C ? 0xFFFFFFFF : 0);
			else res = (int32_t)v >> (imm ? imm : 31);
			em_r[rd] = res;
			continue;
		}
		if (op == 0x03) {
			uint32_t rd = hw & 7, rn = (hw >> 3) & 7;
			uint32_t sub = (hw >> 9) & 1;
			uint32_t immf = (hw >> 10) & 1;
			uint32_t b = immf ? (hw >> 6) & 7 : em_r[(hw >> 6) & 7];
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
		if (op >= 0x04 && op <= 0x05) {
			if ((hw & 0x0800) == 0x0000) {
				// MOVS Rd,#imm8: 実機と同じくフラグ更新 (N,Z / C=0,V=0)。
				// 未更新だとcmp後movsを挟む比較シーケンスが実機と食い違う
				uint32_t v = hw & 0xFF;
				em_r[(hw >> 8) & 7] = v;
				em_N = (v & 0x80) != 0; em_Z = v == 0; em_C = 0; em_V = 0;
				continue;
			}
			uint32_t a = em_r[(hw >> 8) & 7], b = hw & 0xFF;
			set_flags_sub(a, b, a - b);
			continue;
		}
		if (op == 0x06 || op == 0x07) {
			// ADDS/SUBS Rd,#imm8: フラグ更新 (実機と同じ)
			uint32_t a = em_r[(hw >> 8) & 7], b = hw & 0xFF;
			uint32_t res = op == 0x06 ? a + b : a - b;
			if (op == 0x06) {
				em_N = (int32_t)res < 0; em_Z = res == 0;
				em_C = res < a; em_V = (int32_t)((~(a ^ b) & (a ^ res)) >> 31);
			} else {
				set_flags_sub(a, b, res);
			}
			em_r[(hw >> 8) & 7] = res;
			continue;
		}
		if ((hw & 0xF000) == 0x4000) {
			if ((hw & 0x0C00) == 0x0000) {
				uint32_t opc = (hw >> 6) & 0xF;
				uint32_t rd = hw & 7;
				uint32_t rm = (hw >> 3) & 7;
				switch (opc) {
					case 0: em_r[rd] &= em_r[rm]; break;
					case 1: em_r[rd] ^= em_r[rm]; break;
					case 8: break;
					case 9: em_r[rd] = 0 - em_r[rm]; break;
					case 10: { uint32_t a = em_r[rd], b = em_r[rm]; set_flags_sub(a, b, a - b); break; }
					case 11: break;
					case 12: em_r[rd] |= em_r[rm]; break;
					case 13: em_r[rd] = em_r[rd] * em_r[rm]; break;
					case 15: em_r[rd] = ~em_r[rm]; break;
					default: fprintf(stderr, "EMU: unknown data-op %04x at %04x\n", hw, pc); exit(5);
				}
				continue;
			}
			if ((hw & 0x0C00) == 0x0400) {
				uint32_t rd = (hw & 7) | ((hw >> 4) & 8);
				uint32_t rm = (hw >> 3) & 0xF;
				uint32_t hiopc = (hw >> 8) & 0xF;
				if (hiopc == 4) { if (rd == 13) em_sp += em_r[rm]; else em_r[rd] += em_r[rm]; }
				else if (hiopc == 5) { uint32_t a = em_r[rd], b = em_r[rm]; set_flags_sub(a, b, a - b); }
				else if (hiopc == 6) em_r[rd] = em_r[rm];
				else {
					if (hw & 0x80) {
						if (rm == 7) { do_lib(); continue; }
						em_lr = code_base32 + em_pc_off + 1;
						em_pc_off = (em_r[rm] - code_base32) & ~1u;
					} else {
						uint32_t v = em_r[rm];
						if (v == halt_magic) { em_running = 0; break; }
						chk_thumb(v, pc);
						em_pc_off = (v - code_base32) & ~1u;
						if (em_pc_off >= IJC_CODE_BYTES) {
							fprintf(stderr, "EMU: bx outside code: %08x at pc=%04x\n", v, pc);
							exit(4);
						}
					}
				}
				continue;
			}
		}
		if ((hw & 0xF800) == 0x4800) {
			uint32_t base = (em_pc_off + 2) & ~3u;
			uint32_t addr = base + (hw & 0xFF) * 4;
			chk_align(addr, 4, pc);
			em_r[(hw >> 8) & 7] = *(uint32_t*)(ijc_code + addr);
			continue;
		}
		if ((hw & 0xF000) == 0x5000) {
			uint32_t rd = hw & 7, rn = (hw >> 3) & 7, rm = (hw >> 6) & 7;
			uint32_t addr = em_r[rn] + em_r[rm];
			uint16_t top = hw & 0xFE00;
			if (top == 0x5000) { chk_align(addr, 4, pc); *(uint32_t*)data_addr(addr) = em_r[rd]; }
			else if (top == 0x5200) { chk_align(addr, 2, pc); *(uint16_t*)data_addr(addr) = (uint16_t)em_r[rd]; }
			else if (top == 0x5400) *data_addr(addr) = (uint8_t)em_r[rd];
			else if (top == 0x5600) em_r[rd] = (uint32_t)(int32_t)*(int8_t*)data_addr(addr);
			else if (top == 0x5800) { chk_align(addr, 4, pc); em_r[rd] = *(uint32_t*)data_addr(addr); }
			else if (top == 0x5A00) { chk_align(addr, 2, pc); em_r[rd] = *(uint16_t*)data_addr(addr); }
			else if (top == 0x5C00) em_r[rd] = *data_addr(addr);
			else if (top == 0x5E00) { chk_align(addr, 2, pc); em_r[rd] = (uint32_t)(int32_t)*(int16_t*)data_addr(addr); }
			else { fprintf(stderr, "EMU: unknown ld/st-reg %04x\n", hw); exit(6); }
			continue;
		}
		if ((hw & 0xF800) == 0x6000) {
			uint32_t rt = hw & 7, rn = (hw >> 3) & 7, imm = ((hw >> 6) & 0x1F) * 4;
			chk_align(em_r[rn] + imm, 4, pc); *(uint32_t*)data_addr(em_r[rn] + imm) = em_r[rt];
			continue;
		}
		if ((hw & 0xF800) == 0x6800) {
			uint32_t rt = hw & 7, rn = (hw >> 3) & 7, imm = ((hw >> 6) & 0x1F) * 4;
			chk_align(em_r[rn] + imm, 4, pc); em_r[rt] = *(uint32_t*)data_addr(em_r[rn] + imm);
			continue;
		}
		if ((hw & 0xF800) == 0x7000) {
			uint32_t rt = hw & 7, rn = (hw >> 3) & 7, imm = (hw >> 6) & 0x1F;
			*data_addr(em_r[rn] + imm) = (uint8_t)em_r[rt];
			continue;
		}
		if ((hw & 0xF800) == 0x7800) {
			uint32_t rt = hw & 7, rn = (hw >> 3) & 7, imm = (hw >> 6) & 0x1F;
			em_r[rt] = *data_addr(em_r[rn] + imm);
			continue;
		}
		if ((hw & 0xF800) == 0x8000) {
			uint32_t rt = hw & 7, rn = (hw >> 3) & 7, imm = ((hw >> 6) & 0x1F) * 2;
			chk_align(em_r[rn] + imm, 2, pc); *(uint16_t*)data_addr(em_r[rn] + imm) = (uint16_t)em_r[rt];
			continue;
		}
		if ((hw & 0xF800) == 0x8800) {
			uint32_t rt = hw & 7, rn = (hw >> 3) & 7, imm = ((hw >> 6) & 0x1F) * 2;
			chk_align(em_r[rn] + imm, 2, pc); em_r[rt] = *(uint16_t*)data_addr(em_r[rn] + imm);
			continue;
		}
		if ((hw & 0xF800) == 0x9000) {
			uint32_t rt = (hw >> 8) & 7, imm = (hw & 0xFF) * 4;
			chk_align(em_sp + imm, 4, pc); *(uint32_t*)data_addr(em_sp + imm) = em_r[rt];
			continue;
		}
		if ((hw & 0xF800) == 0x9800) {
			uint32_t rt = (hw >> 8) & 7, imm = (hw & 0xFF) * 4;
			chk_align(em_sp + imm, 4, pc); em_r[rt] = *(uint32_t*)data_addr(em_sp + imm);
			continue;
		}
		if ((hw & 0xFE00) == 0xB000) {
			if (hw & 0x80) em_sp -= (hw & 0x1FF) * 4;
			else em_sp += (hw & 0x1FF) * 4;
			continue;
		}
		if ((hw & 0xFE00) == 0xB200) {
			uint32_t rd = hw & 7, rm = (hw >> 3) & 7;
			if (hw & 0x40) em_r[rd] = (uint16_t)em_r[rm];
			else em_r[rd] = (uint32_t)(int32_t)(int16_t)em_r[rm];
			continue;
		}
		if ((hw & 0xFE00) == 0xB400) {
			chk_align(em_sp - 4, 4, pc);
			if (hw & 0x100) { em_sp -= 4; *(uint32_t*)data_addr(em_sp) = em_lr; }
			for (int i = 7; i >= 0; i--) {
				if (hw & (1 << i)) {
					em_sp -= 4;
					*(uint32_t*)data_addr(em_sp) = em_r[i];
				}
			}
			continue;
		}
		if ((hw & 0xFE00) == 0xBC00) {
			chk_align(em_sp, 4, pc);
			for (int i = 0; i <= 7; i++) {
				if (hw & (1 << i)) { em_r[i] = *(uint32_t*)data_addr(em_sp); em_sp += 4; }
			}
			if (hw & 0x100) {
				uint32_t v = *(uint32_t*)data_addr(em_sp);
				em_sp += 4;
				if (v == halt_magic) { em_running = 0; break; }
				chk_thumb(v, pc);
				em_pc_off = (v - code_base32) & ~1u;
				if (em_pc_off >= IJC_CODE_BYTES) {
					fprintf(stderr, "EMU: pop-pc bad: %08x\n", v);
					exit(4);
				}
			}
			continue;
		}
		if ((hw & 0xFF00) == 0xBF00) { continue; }
		if ((hw & 0xF000) == 0xD000) {
			int cond = (hw >> 8) & 0xF;
			int32_t off = (int32_t)(hw & 0xFF) << 24 >> 23;
			if (cond_ok(cond)) em_pc_off = pc + 4 + off;
			continue;
		}
		if ((hw & 0xF800) == 0xE000) {
			int32_t off = (int32_t)(hw & 0x7FF) << 21 >> 20;
			em_pc_off = pc + 4 + off;
			continue;
		}
		if ((hw & 0xF800) == 0xF000) {
			uint16_t hw2 = *(uint16_t*)(ijc_code + pc + 2);
			uint32_t S = (hw >> 10) & 1;
			int32_t off = (int32_t)((S << 24) | (((~((hw2 >> 13) & 1) ^ S) & 1) << 23) | (((~((hw2 >> 11) & 1) ^ S) & 1) << 22) | (((hw & 0x3FF) << 12) | ((hw2 & 0x7FF) << 1)));
			if (S) off |= (int32_t)0xFE000000;
			em_lr = code_base32 + pc + 4 + 1;
			em_pc_off = pc + 4 + off;
			continue;
		}
		fprintf(stderr, "EMU: unknown instruction %04x at %04x\n", hw, pc);
		exit(7);
	}
}

//======================================================================
// ドライバ: 実機の直接モードと同じ経路 (exec → basic_execute("EXEC"))
//======================================================================

int main(int argc, char** argv) {
	setbuf(stdout, NULL);
	setbuf(stderr, NULL);
	mem_base32 = (uint32_t)(uintptr_t)ram;
	code_base32 = (uint32_t)(uintptr_t)ijc_code;
	halt_magic = 0xDEADBEEF;

	init();
	_g.key_flg_esc = 0;

	// プログラム読み込み (実機の行入力と同じく basic_execute へ1行ずつ)
	// プログラムはファイルから読み込む (argv[2]または既定の迷路)
	const char* prog_path = (argc > 2) ? argv[2] : "progs/maze.txt";
	FILE* pf = fopen(prog_path, "rb");
	if (!pf) { printf("cannot open %s\n", prog_path); return 1; }
	static char progbuf[8192];
	int plen = (int)fread(progbuf, 1, sizeof progbuf - 1, pf);
	fclose(pf);
	progbuf[plen] = 0;
	// CRLF→LF、カタカナ等そのまま
	for (int i = 0, o = 0; i <= plen; i++) {
		if (progbuf[i] == '\r' && progbuf[i+1] == '\n') continue;
		progbuf[o++] = progbuf[i];
	}
	const char* prog = progbuf;
	const char* p = prog;
	char line[128];
	while (*p) {
		int i = 0;
		while (*p && *p != '\n' && i < 127) line[i++] = *p++;
		if (*p == '\n') p++;
		line[i] = 0;
		if (getenv("RT")) printf("<< %s\n", line);
		int res = basic_execute(line);
		if (getenv("RT")) printf("   (res=%d err=%d)\n", res, _g.err);
		if (res == 0) break;
	}

	printf("=== EXEC === pc=%p list=%p listend=%p linebuf=%p listsize=%d\n",
	       (void*)pc, (void*)list, (void*)(list + SIZE_RAM_LIST), (void*)RAM_LINEBUF, _g.listsize);
	fflush(stdout);
	{ // デバッグ: コンパイルのみ実行してエラー行を特定
		int cerr = ijc_compile();
		printf("=== ijc_compile -> err=%d errline=%d pos=%u nlines=%d\n", cerr, (int)ijc_errline, ijc_pos, ijc_nlines);
		if (cerr) {
			uint16_t idx = ijc_errline;
			printf("    line %d: [%s]\n", list_getNumber(idx), list + idx + 3);
		}
	}
	{ // 生成コード全体をダンプ (実機objdumpで逆アセンブルする)
		FILE* f = fopen("/tmp/opencode/ijc_code.bin", "wb");
		fwrite(ijc_code, 1, ijc_pos, f);
		fclose(f);
		printf("--- generated code dumped: %u bytes ---\n", ijc_pos);
	{
		for (int i = 0; i < ijc_nlines; i++) {
			printf("  line %d -> code %04x\n", list_getNumber(ijc_lines[i].listidx), ijc_lines[i].coff);
		}
	}
	}
	// 実機と同じ: 直接モードから EXEC を実行
	key_flg.insert = 0;
	_g.screen_insertmode = 1;
	_g.key_flg_esc = 0;
	const char* cmd = (argc > 1) ? argv[1] : "EXEC";
	if (getenv("TOKTEST")) {
		strcpy((char*)RAM_LINEBUF, "HC595.OUT [103],3");
		pc = (char*)RAM_LINEBUF;
		_g.tokenmode = 0;
		lasttoken = 0;
		Token t; Token_get(t);
		printf("token1: code=%d (HC595.OUT=%d)\n", t.code, TOKEN_HC595_OUT);
		Token_get(t);
		printf("token2: code=%d\n", t.code);
		return 0;
	}
	printf("=== %s ===\n", cmd);
	// 実機と同じ: タイプされた行はRAM_LINEBUFに入る (.rodata直渡しのトークン化差異を排除)
	strcpy((char*)RAM_LINEBUF, cmd);
	int res = basic_execute((char*)RAM_LINEBUF);
	printf("=== EXEC done: res=%d err=%d A=%d ===\n", res, _g.err, var[0]);
	{
		// 画面全体をダンプ (比較用)
		for (int y = 0; y < 24; y++) {
			for (int x = 0; x < 32; x++) {
				int c = screen_get(x, y);
				putchar(c >= 32 && c < 127 ? c : (c == 1 ? '*' : '.'));
			}
			putchar('\n');
		}
	}
	return 0;
}
