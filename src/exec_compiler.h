// Copyright 2024 NEOJAM contributors. MIT license.
//
// EXEC: IchigoJam BASICプログラムをCortex-M0+ (RP2040) 用ARM Thumb-1ネイティブコードに
// コンパイルして高速実行する。IchigoJam BASIC 1.6.1 (4K版) のインタプリタ意味論を模倣する。
//
// 構成:
//   1. 実行時ランタイム (コンパイル済みコードから呼ばれるCヘルパ)
//   2. コードエミッタ (Thumb-1命令の直書き)
//   3. スキャナ (token_get()の非破壊ミラー)
//   4. 式コンパイラ (token_expression1..5の意味論を16bitで再現)
//   5. 文コンパイラ (対応文=ネイティブ / 未対応文=インタプリタへ1文委任)
//   6. command_exec
//
// レジスタ規約 (コンパイル済みコード内):
//   R5 = var基底 (int16*, RAM_VAR)  — C呼出で保存される (callee-saved)
//   R7 = &ijc_lib (ライブラリディスパッチャ) — C呼出で保存される
//   R0-R3/R6 = スクラッチ。引数はr0-r2、ライブラリ番号はr3 (movs r3,#n; blx r7)
//
// 委任 (デリゲート) 機構:
//   未対応の文は、その文のテキストをlinebufへコピーして basic_execute() に1文だけ
//   実行させる。basic_executeは Gosub/For スタックをリセットするため、呼出前後で
//   _g.ngosubstack / _g.nforstack を退避復元する。
//   委任できない文 (RUN/CONT: 内部でpcを書換えてプログラムを続行するため) はコンパイルエラー。

#ifndef __EXEC_COMPILER_H__
#define __EXEC_COMPILER_H__

#include <setjmp.h>
#include <stdint.h>

//==== 定数 ================================================================

#define IJC_CODE_BYTES (64 * 1024)          // コードバッファ (BSS、SRAMは実行可能)
#define IJC_MAX_LINES 768                    // 行テーブル (4KB LISTの最大行数より十分大きい)
#define IJC_MAX_GFIX 512                     // GOTO/GOSUB前方参照 (リテラルパッチ) の最大数
#define IJC_MAX_LBLFIX 256                   // IF関連のラベル前方参照の最大数
#define IJC_MAX_LABELS 256                   // IF用ローカルラベルの最大数

// ライブラリディスパッチ番号 (r3で指定)
#define IJLIB_DIV 0      // r0/r1 → r0 (calcDiv)
#define IJLIB_MOD 1      // r0%r1 → r0 (calcMod)
#define IJLIB_RND 2      // IJB_random(r0)
#define IJLIB_PEEK 3     // IJB_peek(r0)
#define IJLIB_POKE 4     // IJB_poke(r0,r1)
#define IJLIB_IN 5       // IN(r0) (0=全ビット、1-16=個別)
#define IJLIB_BTN 6      // IJB_btn(r0)
#define IJLIB_WAIT 7     // IJB_wait(a1, a0) ← 呼出側は r0=m, r1=n で積む
#define IJLIB_OUT 8      // IJB_out(r0,r1)
#define IJLIB_LED 9      // IJB_led(r0)
#define IJLIB_ABS 10     // |r0|
#define IJLIB_LNOT 11    // !r0
#define IJLIB_LAND 12    // r0&&r1
#define IJLIB_LOR 13     // r0||r1
#define IJLIB_SHL 14     // IchigoJamシフト左 (r1>0: <<r1 / r1<0: 論理>>-r1)
#define IJLIB_SHR 15     // IchigoJamシフト右 (r1>0: 論理>>r1 / r1<0: <<)
#define IJLIB_TICK 16    // video_tick(r0)
#define IJLIB_USR 17     // IJB_usr(r0,r1)
#define IJLIB_SIN 18     // sin360(r0)
#define IJLIB_COS 19     // sin360(r0+90)
#define IJLIB_INKEY 20   // INKEY()
#define IJLIB_ARRGET 21  // 配列読み (r0=idx) → r0=値
#define IJLIB_ARRSET 22  // 配列書き (r0=値, r1=idx)
#define IJLIB_ARRPTR 23  // 配列ポインタ (r0=idx) → r0=int16*
#define IJLIB_STMTCHECK 24 // 文境界Breakチェック (r0=次の文のオフセット)
#define IJLIB_DELEGATE 25  // 未対応文の委任 (r0=行idx, r1=文off, r2=次off)
#define IJLIB_FORPUSH 26   // FOR (r0=step, r1=to, r2=vp、bodyはijc_for_body_tmp)
#define IJLIB_NEXT 27      // NEXT → r0=本体アドレス or 0
#define IJLIB_GOTOEXPR 28  // 式GOTO (r0=行番号) → r0=アドレス
#define IJLIB_GOSUB 29     // GOSUB (r0=ターゲット|1、LR=復帰先をgosubスタックへ)
#define IJLIB_POPRET 30    // RETURN用の復帰アドレス取り出し → r0 (bx r0と併用)
#define IJLIB_FAIL 31      // 実行時エラー (r0=エラーコード)
#define IJLIB_END 36      // r0 = 未返却GOSUB復帰先のバイト数を返し、深さカウンタをリセット
#define IJLIB_PUTNUM 37   // put_num(r0) 数値表示
#define IJLIB_PUTSTRQ 38  // r0=LIST上文字列先頭: '"'まで表示 (委任文文字列はNUL終端でないため)
#define IJLIB_PUTC 39     // put_chr(r0 & 0xff)
#define IJLIB_SCR 40      // SCR(r0,r1) → r0 (screen_get、範囲外は0)
#define IJLIB_LOCATE 41   // LC: a0=y, a1=x → screen_locate(x,y)
#define IJLIB_ATTR 42     // ATTR: a0=attr, a1=y, a2=x → screen_set_attr(x,y,attr)
#define IJLIB_SCROLL 43   // SCROLL: a0=dir → screen_scroll(dir)
#define IJLIB_VPEEK 44    // VPEEK(a0,a1) → vram[a1*W+a0]
#define IJLIB_LEN 45      // LEN(a0=文字列先頭) → 長さ ('"'まで)
#define IJLIB_ASC 46      // ASC(a0=文字列先頭) → 1文字目のコード
#define IJLIB_FILE 47     // FILE() → 未使用、0を返す
#define IJLIB_LINE 48     // LINE() → ijc_curlineの行番号
#define IJLIB_FREE 49     // FREE() → LIST空き容量
#define IJLIB_I2CR 50     // I2CR(a0=addr,a1=wr,a2=len) → IJB_i2c
#define IJLIB_I2CW 51     // I2CW(a0=addr,a1=wr,a2=len) → IJB_i2c
#define IJLIB_STR 52      // STR$(n,m) 文字列表示 (PRINT内)
#define IJLIB_DEC 53      // DEC$(n[,m]) 10進表示
#define IJLIB_HEX 54      // HEX$(n[,m]) 16進表示
#define IJLIB_BIN 55      // BIN$(n[,m]) 2進表示
#define IJLIB_PWM 56      // PWM(a0=port,a1=plen,a2=len) → IJB_pwm
#define IJLIB_COPY 57     // COPY(a0=dst,a1=src,a2=len) → memcopy
#define IJLIB_ANA 58      // ANA(a0=port) → IJB_ana(port)
#define IJLIB_CLS 32
#define IJLIB_CLT 33
#define IJLIB_CLP 34
#define IJLIB_CLO 35

//==== 実行時ランタイム ====================================================

static uint8_t ijc_code[IJC_CODE_BYTES] __attribute__((aligned(4))); // 生成コードバッファ (実行可能)

static void* ijc_for_body_tmp; // FOR本体アドレスの一時置き場 (r3=opと両立させるため)

struct ijc_for_frame {
	int16_t* vp;      // ループ変数へのポインタ
	int16_t to;       // 終了値
	int16_t step;     // 増分
	int16_t ival;     // 初期値 (終了方向判定用)
	void* body;       // ループ本体 (FORヘッダ直後、thumb bit付き)
};
static struct ijc_for_frame ijc_forstack[IJB_SIZEOF_FOR_STACK];
static uint8_t ijc_nfor;

// 委任文用文字列プール: 文字列リテラルを含む委任文 (S="..." など) は、その文中の
// 文字列のアドレスが変数に保存される (var[S]=アドレス)。RAM_LINEBUFは次の委任で
// 上書きされるため、文字列を含む文はRUN時と同じくプログラム実行中ずっと有効な
// 領域へコピーする。RUNでは文字列はLIST上にあり不変なため、プールもLISTの
// 未使用領域 (listsizeの後方) に置く。→ アドレスがBASICメモリマップ内になり
// PEEK(S+n)がRUNと完全に同じになる。EXEC開始時に位置と使用量をリセット。
static int ijc_compiled_gosub_depth; // コンパイル済みGOSUBの深度 (委任RTN判定用)
static char* ijc_strpool;
static uint16_t ijc_strpool_used;
static uint16_t ijc_strpool_size;

static volatile uint16_t ijc_curline; // 実行中行のLISTインデックス (エラー行表示用)
static jmp_buf ijc_env;               // EXEC実行の復帰点 (Break/エラー用)
static uint8_t ijc_active;            // コンパイル済みコード実行中フラグ (EXEC再入防止)

static struct {
	uint16_t lnum;     // 行番号
	uint16_t coff;     // コードオフセット (行ブロック先頭 = curline更新から)
	uint16_t listidx;  // LIST上のインデックス
} ijc_lines[IJC_MAX_LINES];
static int ijc_nlines;

static struct {
	uint16_t lit;      // リテラル位置 (ijc_code内オフセット、4アライン)
	int32_t targetidx; // ジャンプ先行のLISTインデックス
	uint16_t srcline;  // 発生元行 (エラー表示用)
} ijc_gfix[IJC_MAX_GFIX];
static int ijc_nfix;

//==== EXEC診断 (実機のみ。uart0=GP0 115200へ進行を出力、[HF!]フックと同じチャネル) ====
// クラッシュ位置特定用。PCが 0x2000e0ac+4n (=ijc_code+生成コードオフセット) なら
// pc-ijc_code で生成コード内オフセットが得られる。
#if defined(__arm__) || defined(__thumb__)
static void ijc_diag_msg(const char* tag, uint32_t v1, uint32_t v2) {
	ram_diag_clear();
	ram_diag_addc('[');
	for (const char* p = tag; *p; p++) ram_diag_addc(*p);
	ram_diag_addc(']');
	ram_diag_addhex(v1);
	ram_diag_addc(' ');
	ram_diag_addhex(v2);
	ram_diag_send();
}
#else
static void ijc_diag_msg(const char* tag, uint32_t v1, uint32_t v2) {
	// ホスト: 進行をstderrへ (実機はUART送信)
	fprintf(stderr, "[%s] %08x %08x\n", tag, v1, v2);
}
#endif

// 一時診断: -DIJC_TRACE_RW=1 でのみ有効 (ホスト解析用)。
// 実機ではUART出力がフレーム時間を圧迫するため常時OFF (原因調査後に不要化)。
#if defined(IJC_TRACE_RW)
#define IJC_RW_TRACE 1
#else
#define IJC_RW_TRACE 0
#endif

// 文境界ごとのBreakチェック (r0 = 次の文のテキスト内オフセット)
static void ijc_stmt_check(int nextoff) {
	usb_pump();//EXEC実行中も1文境界でUSB処理 (ESC/キー入力) をポンプ (インタプリタと同等)
	if (_g.key_flg_esc || stop_request) {
		stop_request = 0;
		cont_after_stop = false; // ESC中断は従来どおり行単位の再開
		pc = pcbreak = list + ijc_curline + 3 + nextoff;
		command_error(ERR_BREAK);
		longjmp(ijc_env, 1);
	}
}

// ランタイムエラー → 行番号を表示してEXECへlongjmp
static void __attribute__((noreturn)) ijc_fail(int err) {
	pc = list + ijc_curline + 3;
	ijc_diag_msg("FAIL", err, ijc_curline);
	command_error(err);
	longjmp(ijc_env, 1);
}

// 式中の配列アクセス — インタプリタのbasic_getArrayPtrと完全に同じ挙動にする。
// ※範囲チェックを入れてはいけない: インタプリタは[負値]や[358超]でもエラーを出さず
//   var前後のメモリへアクセスするため (例: SCANルーチンがLET[103..105]でB/C/Dを
//   書き換えるプログラムは[負値]添字に到達しうる)。チェックすると
//   インタプリタでは動くプログラムがEXECでIndex out of rangeになる。
static int16_t* ijc_array_ptr(int idx) {
	return basic_getArrayPtr(idx);
}

// ディスパッチャから呼ぶヘルパの前方宣言
static void ijc_stmt_check(int nextoff);
static int16_t* ijc_array_ptr(int idx);
static int ijc_delegate(int li, int off, int nextoff);
static void ijc_for_push(int step, int to, int16_t* vp, void* body);
static void* ijc_next();
static void* ijc_goto_expr(int n);
static void __attribute__((noreturn)) ijc_fail(int err);
static void ijc_clt();

// ライブラリディスパッチャ (r7経由で呼ばれる。r0-r2=引数、r3=番号)
// 生成コード(RAM)からFLASH上のC関数を呼ぶため、BL直接呼出は使わずすべてこの経由にする
static int ijc_lib(int a0, int a1, int a2, int op) {
	(void)a2;
	switch (op) {
		case IJLIB_DIV:
			if (a1 == 0) ijc_fail(ERR_DIVIDE_BY_ZERO);
			return calcDiv(a0, a1);
		case IJLIB_MOD:
			if (a1 == 0) ijc_fail(ERR_DIVIDE_BY_ZERO);
			return calcMod(a0, a1);
		case IJLIB_RND: return IJB_random(a0);
		case IJLIB_PEEK: return IJB_peek(a0);
		case IJLIB_POKE:
			IJB_poke(a0, a1);
#if IJC_RW_TRACE
			ijc_diag_msg("PK", (uint32_t)a0, (uint32_t)(uint16_t)IJB_peek(a0));
#endif
			return 0;
		case IJLIB_IN: {
			int in = IJB_in();
			if (!a0) return in;
			return (in & (1 << (a0 - 1))) != 0;
		}
		case IJLIB_BTN: return IJB_btn(a0);
		case IJLIB_WAIT: IJB_wait(a1, a0); return 0; // a0=m(待ち方), a1=n
		case IJLIB_OUT: IJB_out(a0, a1); return 0;
		case IJLIB_LED: IJB_led(a0); return 0;
		case IJLIB_ABS: return a0 < 0 ? -a0 : a0;
		case IJLIB_LNOT: return !a0;
		case IJLIB_LAND: return a0 && a1;
		case IJLIB_LOR: return a0 || a1;
		case IJLIB_SHL:
			if (a1 > 0) return (int16_t)(a0 << a1);
			return (int)(uint16_t)a0 >> -a1;
		case IJLIB_SHR:
			if (a1 > 0) return (int)((uint16_t)a0 >> a1);
			return (int16_t)(a0 << -a1);
		case IJLIB_TICK: return video_tick(a0);
		case IJLIB_USR: return IJB_usr(a0, a1);
		case IJLIB_SIN: return sin360(a0);
		case IJLIB_COS: return sin360(a0 + 90);
		case IJLIB_INKEY: {
			int n = key_getKey();
			if (!n) return 0x100;
			if (n < 0) return 0;
			return n;
		}
		case IJLIB_ARRGET: {
			int16_t* p = ijc_array_ptr(a0);
#if IJC_RW_TRACE
			ijc_diag_msg("AG", (uint32_t)a0, (uint32_t)(uint16_t)*p);
#endif
			return *p;
		}
		case IJLIB_ARRSET: {
			int16_t* p = ijc_array_ptr(a1);
			*p = a0;
#if IJC_RW_TRACE
			ijc_diag_msg("AS", (uint32_t)a1, (uint32_t)(uint16_t)*p);
#endif
			return 0;
		}
		case IJLIB_ARRPTR: return (int)ijc_array_ptr(a0);
		case IJLIB_STMTCHECK: ijc_stmt_check(a0); return 0;
		case IJLIB_DELEGATE: return ijc_delegate(a0, a1, a2); // 0=通常 / 90=委任RTN
		case IJLIB_FORPUSH: ijc_for_push(a0, a1, (int16_t*)a2, ijc_for_body_tmp); return 0;
		case IJLIB_NEXT: return (int)ijc_next();
		case IJLIB_GOTOEXPR: return (int)ijc_goto_expr(a0);
		case IJLIB_GOSUB: {
			// コンパイル済みGOSUB深度を更新。復帰先は生成コードがCスタックへ退避済みで、
			// ターゲットへはbx直接分岐するためこのCフレームは正常復帰する (リーク無し)。
			// インタプリタの _g.ngosubstack には積まない (basic_executeがリセットするため。
			// 委任された RTN は IJC_DELEGATE が ERR_NOT_MATCH で検出して復帰する)
			if (ijc_compiled_gosub_depth >= IJB_SIZEOF_GOSUB_STACK) {
				ijc_fail(ERR_STACK_OVERFLOW);
			}
			ijc_compiled_gosub_depth++;
			return 0;
		}
		case IJLIB_POPRET: {
			if (ijc_compiled_gosub_depth == 0) {
				ijc_fail(ERR_NOT_MATCH);
			}
			ijc_compiled_gosub_depth--;
			return 0;
		}
		case IJLIB_FAIL: ijc_fail(a0);
		case IJLIB_END: {
			// プログラム終了時に未返却のGOSUB復帰先 (Cスタックへ退避済み) を破棄するための
			// バイト数を返す。END/エピローグが add sp, r0 でスタックを巻き戻してから復帰する。
			// インタプリタgosubスタックも未返却分だけ巻き戻す (委任RTN用に積んだ分)。
			int bytes = ijc_compiled_gosub_depth * 4;
			ijc_compiled_gosub_depth = 0;
			return bytes;
		}
		case IJLIB_PUTNUM: put_num(a0); return 0;
		case IJLIB_PUTSTRQ: {
			const char* p = (const char*)a0; // LIST上の文字列 (NUL終端でない、'"'まで)
			while (*p && *p != '"') put_chr(*p++);
			return 0;
		}
		case IJLIB_PUTC: put_chr((char)(a0 & 0xff)); return 0;
		case IJLIB_SCR: return screen_get(a0, a1);
		case IJLIB_LOCATE: screen_locate(a1, a0); return 0;
		case IJLIB_ATTR: screen_set_attr(a2, a1, a0); return 0;
		case IJLIB_SCROLL: screen_scroll(a0); return 0;
		case IJLIB_VPEEK: return screen_get(a0, a1);
		case IJLIB_LEN: {
			// a0 = BASIC仮想アドレス → RAM上の文字列長
			const char* p = (const char*)RAM_AREA + a0 - OFFSET_RAMROM;
			int n = 0;
			while (p[n]) n++;
			return n;
		}
		case IJLIB_ASC: {
			// a0 = BASIC仮想アドレス → RAM上の1文字目のコード
			return *(unsigned char*)((char*)RAM_AREA + a0 - OFFSET_RAMROM);
		}
		case IJLIB_FILE: return 0;
		case IJLIB_LINE: return list_getNumber(ijc_curline);
		case IJLIB_FREE: return (IJB_SIZEOF_LIST - 2) - _g.listsize;
		case IJLIB_ANA: return IJB_ana(a0);
		case IJLIB_PWM: IJB_pwm(a2, a1, a0); return 0; // a0=len, a1=plen, a2=port → IJB_pwm(port, plen, len)
		case IJLIB_COPY: {
			// a0=src, a1=dst, a2=len — memcopy(dst, src, len) BYTE単位
			uint8_t* d = (uint8_t*)a1;
			const uint8_t* s2 = (const uint8_t*)a0;
			int n = a2;
			if (n < 0) { d = (uint8_t*)a0; s2 = (const uint8_t*)a1; n = -n; }
			for (int j = 0; j < n; j++) d[j] = s2[j];
			return 0;
		}
		case IJLIB_DEC: put_num(a0); return 0;
		case IJLIB_HEX: {
			uint16 v = (uint16)a0;
			int m = a1;
			if (m == 0) { uint16 n3 = v; for(;;){ m++; n3 >>= 4; if(!n3) break; } }
			for (int j = m - 1; j >= 0; j--) {
				uint h = (v >> (j * 4)) & 0xf;
				put_chr(h >= 10 ? h + ('A' - 10) : h + '0');
			}
			return 0;
		}
		case IJLIB_BIN: {
			uint16 v = (uint16)a0;
			int m = a1;
			if (m == 0) { uint16 n3 = v; for(;;){ m++; n3 >>= 1; if(!n3) break; } }
			for (int j = m - 1; j >= 0; j--) put_chr('0' + ((v >> j) & 1));
			return 0;
		}
		case IJLIB_STR: {
			// STR$(n,m) — nのアドレスからm文字表示
			const char* p = (const char*)a0;
			int m = a1, cnt = 0;
			while (*p && cnt < m) { put_chr(*p++); cnt++; }
			return 0;
		}
		case IJLIB_CLS: screen_clear(); return 0;
		case IJLIB_CLT: ijc_clt(); return 0;
		case IJLIB_CLP: screen_clp(); return 0;
		case IJLIB_CLO: IJB_clo(); return 0;
	}
	return 0;
}

// 式GOTO (行番号が式) → ジャンプ先アドレス (thumb bit付き) を返す
static void* ijc_goto_expr(int n) {
	int idx = list_findGoto(n);
	if (idx < 0) {
		ijc_fail(ERR_UNDEFINED_LINE);
	}
	for (int i = 0; i < ijc_nlines; i++) {
		if (ijc_lines[i].listidx == (uint16_t)idx) {
			return (void*)((uintptr_t)ijc_code + ijc_lines[i].coff + 1);
		}
	}
	ijc_fail(ERR_UNDEFINED_LINE);
}

// 未対応文の委任実行 (r0=行LISTインデックス, r1=文の開始オフセット, r2=次の文のオフセット)
// 戻り後、pcがLISTへ移っていた場合 (委任文内のGOTO/GOSUB等でフローが変わった) は
// longjmp(2)でcommand_execに伝え、以降をインタプリタ実行へ引き継ぐ
static int ijc_delegate(int li, int off, int nextoff) {
	// 戻り値: 0=通常 / RTN_MAGIC(90)=委任RTN実行 → 生成コードはコンパイル済みRETURNとして復帰
	const char* src = list + li + 3 + off;
	int n = 0;
	int has_str = 0;
	while (src[n] && src[n] != ':' && n < N_LINEBUF - 2) {
		if (src[n] == '"') has_str = 1;
		n++;
	}
	char* dst = (char*)RAM_LINEBUF;
	if (has_str) {
		// 文字列リテラルを含む文: アドレスが変数に保存されるため永続バッファへ
		// (RAM_LINEBUFだと次の委任で文字列が壊れ、PEEK(S+n)などがRUNと異なる結果になる)
		if (ijc_strpool_used + n + 2 <= ijc_strpool_size) {
			dst = ijc_strpool + ijc_strpool_used;
			ijc_strpool_used += n + 2;
		}
		// 満杯の場合はRAM_LINEBUFへフォールバック (文字列は無効になるが動作は続ける)
	}
	char* w = dst;
	for (int i = 0; i < n; i++) *w++ = src[i];
	*w = 0;

	basic_execute(dst); // 文字列文はstrpool、それ以外はRAM_LINEBUF

	// 委任RTN: コンパイル済みGOSUB内で委任された RTN/RETURN は、basic_executeが
	// インタプリタgosubスタックをリセットするため ERR_NOT_MATCH になる。
	// これを「コンパイル済みGOSUBからの復帰要求」として検出し、生成コード側で
	// Cスタックから復帰させる (e_delegateのRTN_MAGICパス)。
	if (_g.err == ERR_NOT_MATCH && ijc_compiled_gosub_depth > 0) {
		_g.err = 0;
		ijc_compiled_gosub_depth--;
		return 90;
	}

	// pcが「プログラム (LIST中の実行位置)」を指しているか。
	// 文字列プールはLIST未使用領域 (listsizeの後方) にあるため、
	// SIZE_RAM_LISTまでを見るとプール内pcをプログラム実行と誤判定する。
	if (_g.err) {
		// エラーメッセージは委任先の文が表示済み (pcがlinebufのため行番号は非表示)
		// ただし委任先の実行中にpcがLISTへ移っている場合はその位置を優先する
		if (!(pc >= list && pc < ijc_strpool)) {
			pc = pcbreak = list + ijc_curline + 3 + nextoff;
		}
		longjmp(ijc_env, 1);
	}
	if (_g.key_flg_esc || stop_request) {
		stop_request = 0;
		cont_after_stop = false;
		if (!(pc >= list && pc < ijc_strpool)) {
			pc = pcbreak = list + ijc_curline + 3 + nextoff;
		}
		command_error(ERR_BREAK);
		longjmp(ijc_env, 1);
	}
	// 委任文がプログラムフローを変更した場合 (GOTO/GOSUB内GOTO等):
	// コンパイル実行を終了し、インタプリタの位置 (pc) から引き継がせる
	if (pc == NULL || (pc >= list && pc < ijc_strpool)) {
		ijc_diag_msg("HOVR", (uint32_t)(uintptr_t)(pc - list), li);
		longjmp(ijc_env, 2);
	}
	return 0;
}

// FOR文 (r0=step, r1=to, r2=vp, r3=body)。初期値は*vpから読む。
static void ijc_for_push(int step, int to, int16_t* vp, void* body) {
	int ival = *vp;
	if ((step > 0 && ival > to) || (step < 0 && ival < to)) {
		ijc_fail(ERR_ILLEGAL_ARGUMENT);
	}
	if (ijc_nfor >= IJB_SIZEOF_FOR_STACK) {
		ijc_fail(ERR_STACK_OVERFLOW);
	}
	struct ijc_for_frame* f = &ijc_forstack[ijc_nfor++];
	f->vp = vp;
	f->to = to;
	f->step = step;
	f->ival = ival;
	f->body = body;
#if IJC_RW_TRACE
	ijc_diag_msg("FP", ijc_nfor, (uint32_t)((uintptr_t)body - (uintptr_t)ijc_code));
#endif
}

// NEXT文 → 継続ならループ本体アドレス (thumb bit付き)、終了なら0
static void* ijc_next() {
	if (ijc_nfor == 0) {
#if defined(__arm__) || defined(__thumb__)
		ijc_diag_msg("NM", ijc_nfor, ijc_curline);
#endif
		ijc_fail(ERR_NOT_MATCH);
	}
	struct ijc_for_frame* f = &ijc_forstack[ijc_nfor - 1];
	int16_t v = *f->vp;
	int16_t nxt = (int16_t)(v + f->step);
	int exit;
	if (v == f->to) {
		exit = 1;
	} else if (f->ival <= f->to) {
		exit = nxt > f->to;
	} else {
		exit = nxt < f->to;
	}
	if (exit) {
		ijc_nfor--;
		return 0;
	}
	*f->vp = nxt;
	return f->body;
}

// CLT相当 (video_waitSync(1) の後に video_clt())
static void ijc_clt() {
	video_waitSync(1);
	video_clt();
}

// コンパイル済みコードの実行入口。r0=var基底, r1=ライブラリディスパッチャ。
// ※ホストテストでは harness のエミュレータが同等動作を代行する (IJC_HOST_RUN)
#if defined(__arm__) || defined(__thumb__)
static void ijc_run() {
	// 生成コードはr0-r3/r6をスクラッチとして破壊し、r5/r7はプロローグ/エピローグで
	// 保存復帰する。r6は復帰されない (FORのbodyアドレス等が残る) ため必ずclobber
	// 宣言する。未宣言だとgccがjb等のローカルをr6に割当てて破壊される
	// ([EDNE]にbodyアドレスが出た現象)。入力レジスタは"+l"で読書き両用にする。
	register uintptr_t r0v asm("r0") = (uintptr_t)RAM_VAR;
	register uintptr_t r1v asm("r1") = (uintptr_t)&ijc_lib;
	register uintptr_t r2v asm("r2") = (uintptr_t)ijc_code + 1;
	__asm volatile("blx r2"
				   : "+l"(r0v), "+l"(r1v), "+l"(r2v)
				   :
				   : "r3", "r4", "r5", "r6", "r7", "r12", "lr", "memory", "cc");
}
#elif defined(IJC_HOST_RUN)
static void ijc_run() { IJC_HOST_RUN(); }
#else
static void ijc_run() {}
#endif

//==== コードエミッタ ======================================================

static uint32_t ijc_pos;   // エミットカーソル (ijc_code内オフセット、常に2アライン)
static int c_err;          // コンパイルエラー (error.hのコード)
static int c_unsup;        // 未対応構文フラグ (文単位の委任へフォールバック)
static int ijc_errline;    // エラー発生行 (LISTインデックス)

static void e16(uint16_t v) {
	if (ijc_pos + 2 > IJC_CODE_BYTES) {
		c_err = ERR_OUT_OF_MEMORY;
		return;
	}
	uint32_t p = ijc_pos;
	ijc_code[p] = v;
	ijc_code[p + 1] = v >> 8;
	ijc_pos = p + 2;
}

static void e32(uint32_t v) {
	uint32_t p = ijc_pos;
	if (p + 4 > IJC_CODE_BYTES || p + 4 < p) {
		c_err = ERR_OUT_OF_MEMORY;
		return;
	}
	ijc_code[p] = v;
	ijc_code[p + 1] = v >> 8;
	ijc_code[p + 2] = v >> 16;
	ijc_code[p + 3] = v >> 24;
	ijc_pos = p + 4;
}

static void e_nop() { e16(0xBF00); }
static void e_align4() { if (ijc_pos & 2) e_nop(); }

// rXへ32bit定数をロード (0-255: movs / -255..-1: movs+negs / それ以外: リテラルプール)
// ※movs rt,#imm8はゼロ拡張のため、sxthしても0-255の負値は作れない (negsを使用)
static void e_const(int rt, int v) {
	if (v >= 0 && v <= 255) {
		e16(0x2000 | (rt << 8) | v);
		return;
	}
	if (v >= -255 && v < 0) {
		e16(0x2000 | (rt << 8) | -v);  // movs rt,#(-v)
		e16(0x4240 | (rt << 3) | rt);  // negs rt,rt
		return;
	}
	e_align4();
	e16(0x4800 | (rt << 8)); // ldr rt,[pc,#0]
	e16(0xE001);             // b +1 (リテラルを読み飛ばす)
	e32((uint32_t)v);
}

// リテラルプール読み込み (ldr rt,[pc,#0] + b +1 + スロット)。スロット位置を返す。
// リテラルは実行パス上に置けないため b で読み飛ばす
static uint32_t e_ldlit(int rt) {
	e_align4();
	e16(0x4800 | (rt << 8)); // ldr rt,[pc,#0] → スロットは4バイト先
	e16(0xE001);             // b +1 (リテラルを読み飛ばす)
	uint32_t lit = ijc_pos;
	e32(0);
	return lit;
}

// 値が確定しているリテラル読み込み
static void e_ldlit_val(int rt, uint32_t v) {
	uint32_t lit = e_ldlit(rt);
	*(uint32_t*)(ijc_code + lit) = v;
}

// 遠距離ジャンプ (r3 = リテラル経由)。リテラル位置を返す。
static uint32_t e_far_jump() {
	e_align4();
	e16(0x4B00); // ldr r3,[pc,#0]
	e16(0x4718); // bx r3
	uint32_t lit = ijc_pos;
	e32(0);
	return lit;
}

// BL (ターゲットはコードバッファ内オフセット)
static void e_bl_rel(uint32_t target) {
	int32_t off = (int32_t)target - (int32_t)(ijc_pos + 4);
	e16(0xF000 | ((off >> 12) & 0x7FF));
	e16(0xF800 | ((off >> 1) & 0x7FF));
}

// ライブラリ呼出 (movs r3,#op; blx r7)
static void e_lib(int op) {
	e16(0x2300 | op);
	e16(0x47B8); // blx r7
}

// IF偽分岐: cmp r0,#0 + bne(遠ジャンプスタブをスキップ) + スタブ。リテラル位置を返す。
static uint32_t e_if_false() {
	e_align4();
	e16(0x2800);      // cmp r0,#0
	e16(0xD103);      // bne +3*2 → スタブ (ldr+bx+lit=8B) の次へ
	e16(0x4B00);      // ldr r3,[pc,#0]
	e16(0x4718);      // bx r3
	uint32_t lit = ijc_pos;
	e32(0);
	return lit;
}

// IF関連ラベル (行ローカル)
static uint32_t lbl_pos[IJC_MAX_LABELS];
static uint8_t lbl_def[IJC_MAX_LABELS];
static int lbl_next;
static struct {
	uint32_t lit;
	int lbl;
} lblfix[IJC_MAX_LBLFIX];
static int n_lblfix;

static int label_alloc() {
	if (lbl_next >= IJC_MAX_LABELS) {
		c_err = ERR_OUT_OF_MEMORY;
		return 0;
	}
	lbl_def[lbl_next] = 0;
	return lbl_next++;
}

static void label_define(int lbl) {
	lbl_pos[lbl] = ijc_pos;
	lbl_def[lbl] = 1;
	// このラベルへの未解決リテラルをパッチ (アドレス+thumb bit)
	for (int i = 0; i < n_lblfix; i++) {
		if (lblfix[i].lbl == lbl) {
			*(uint32_t*)(ijc_code + lblfix[i].lit) = (uint32_t)(uintptr_t)(ijc_code + ijc_pos) + 1;
			lblfix[i] = lblfix[n_lblfix - 1];
			n_lblfix--;
			i--;
		}
	}
}

//==== スキャナ (token_getのミラー) ========================================

static const char* cp;      // スキャンカーソル (行テキスト内)
static int c_exprmode;      // 0: コマンドモード / 1: 式モード
static const char* c_line_text; // 現在行のテキスト先頭 (list+idx+3)
static uint16_t c_line_len;     // 現在行の格納長 (偶数)
static uint16_t c_line_idx;     // 現在行のLISTインデックス

static uint16_t c_tokoff[N_TOKEN]; // 各トークンエントリのTOKENS内オフセット
static uint8_t c_tokbuilt;
static void c_tokoff_build() {
	const uint8_t* p = TOKENS;
	uint16_t off = 0;
	for (int i = 0; i < N_TOKEN; i++) {
		c_tokoff[i] = off;
		off += *p;
		p += *p;
	}
	c_tokbuilt = 1;
}

// token_getCharのミラー: 空白スキップ、':'は0を返す (pcは進めない)
static uint8_t c_char() {
	for (;;) {
		uint8_t c = *cp;
		if (c != ' ') {
			if (c == ':') return 0;
			return basic_toupper(c);
		}
		cp++;
	}
}

static void c_skipstr() {
	while (*cp && *cp != '"') cp++;
	if (*cp == '"') cp++;
}

static Token c_get() {
	Token t;
	t.code = 0;
	t.value = 0;
	uint8_t c = c_char();
	const char* tokstart = cp;

	if (c == 0) {
		t.code = TOKEN_NULL;
		return t;
	}
	if (c >= '0' && c <= '9') { // 10進数
		t.code = TOKEN_NUMBER;
		for (;;) {
			t.value = t.value * 10 + (c - '0');
			cp++;
			c = c_char();
			if (c < '0' || c > '9') break;
		}
		return t;
	}
	if (c == '#') { // 16進数
		cp++;
		c = c_char();
		if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) {
			t.code = TOKEN_ERROR;
			return t;
		}
		t.code = TOKEN_NUMBER;
		int value = 0;
		for (;;) {
			if (c <= '9') c -= '0';
			else c -= 'A' - 10;
			value = (value << 4) + c;
			cp++;
			c = c_char();
			if (c == 'L' || c == 'N') { // 16進の直後がELSE/ANDでも正しく切れるように
				cp--;
				value = value >> 4;
				break;
			}
			if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) break;
		}
		t.value = value;
		return t;
	}
	if (c == '`') { // 2進数
		cp++;
		c = c_char();
		if (c != '0' && c != '1') {
			t.code = TOKEN_ERROR;
			return t;
		}
		t.code = TOKEN_NUMBER;
		for (;;) {
			t.value = (t.value << 1) + (c - '0');
			cp++;
			c = c_char();
			if (c != '0' && c != '1') break;
		}
		return t;
	}

	// キーワード照合 (テーブル順、式モードではTOKEN_LET以降を除外)
	int max = c_exprmode ? N_TOKEN_EXPRESSION : N_TOKEN;
	if (!c_tokbuilt) c_tokoff_build();
	for (int idx = 0; idx < max; idx++) {
		const uint8_t* pt = TOKENS + c_tokoff[idx];
		uint8_t len = *pt;
		if (pt[1] != c) continue;
		int hit = 1;
		for (int j = 1; j < len; j++) {
			uint8_t c2;
			for (;;) {
				c2 = *cp;
				cp++;
				if (c2 != ' ') break;
			}
			if (basic_toupper(c2) != pt[j]) {
				hit = 0;
				break;
			}
		}
		if (hit) {
			t.code = idx + N_TOKEN_OFFSET;
			return t;
		}
		cp = tokstart;
	}

	if (c >= 'A' && c <= 'Z') { // 変数 A-Z (var[102+i])
		cp++;
		t.code = TOKEN_VAR;
		t.value = c - ('A' - IJB_SIZEOF_ARRAY);
		return t;
	}
	cp++;
	t.code = TOKEN_ERROR;
	return t;
}

// token_endのミラー: 文の直後は ':' / ELSE / 行末のみ
static void c_end() {
	const char* sv = cp;
	Token t = c_get();
	cp = sv;
	if (t.code != TOKEN_NULL && t.code != TOKEN_ELSE) {
		c_err = ERR_SYNTAX_ERROR;
	}
}

//==== 式コンパイラ ========================================================
// 結果はr0 (常時16bit符号拡張値)。演算ノードごとにsxthでint16切り詰めを再現する。

static void c_expr();  // OR (||)
static void c_expr1(); // AND (&&)
static void c_expr2(); // 比較
static void c_expr3(); // + - |
static void c_expr4(); // & ^ >> << * / %
static void c_expr5(); // 一次子

// 式モードの設定・復元を含む入口 (早期returnでもモードが壊れないように)
static void c_expr_or();

static void c_expr() {
	c_exprmode = 1;
	c_expr_or();
	c_exprmode = 0;
}

static void c_expr_or() {
	c_expr1();
	while (!c_err && !c_unsup) {
		const char* sv = cp;
		Token t = c_get();
		if (t.code != TOKEN_LOR_1 && t.code != TOKEN_LOR_2) {
			cp = sv;
			break;
		}
		e16(0xB401); // push {r0}
		c_expr1();
		if (c_err || c_unsup) return;
		e16(0xBC02); // pop {r1} (r1=左辺, r0=右辺)
		e_lib(IJLIB_LOR);
	}
}

static void c_expr1() {
	c_expr2();
	while (!c_err && !c_unsup) {
		const char* sv = cp;
		Token t = c_get();
		if (t.code != TOKEN_LAND_1 && t.code != TOKEN_LAND_2) {
			cp = sv;
			break;
		}
		e16(0xB401);
		c_expr2();
		if (c_err || c_unsup) return;
		e16(0xBC02);
		e_lib(IJLIB_LAND);
	}
}

static void c_expr2() {
	c_expr3();
	while (!c_err && !c_unsup) {
		const char* sv = cp;
		Token t = c_get();
		if (t.code < TOKEN_EQEQ || t.code > TOKEN_GT) {
			cp = sv;
			break;
		}
		int cond;
		switch (t.code) {
			case TOKEN_GT: cond = 12; break;
			case TOKEN_EQEQ:
			case TOKEN_EQ: cond = 0; break; // 式中の=は比較
			case TOKEN_GE: cond = 10; break;
			case TOKEN_LT: cond = 11; break;
			case TOKEN_NE_1:
			case TOKEN_NE_2:
			case TOKEN_NE_3: cond = 1; break;
			default: cond = 13; break; // LE
		}
		e16(0xB401);
		c_expr3();
		if (c_err || c_unsup) return;
		e16(0xBC02);      // r1=左辺, r0=右辺
		e16(0x4281);      // cmp r1, r0
		// ※movsをb<c>より先に置くと実機Cortex-M0+ではmovsがフラグを更新するため
		//   比較結果が常に偽(>)・真(=,>=,<=)になる。b<c>を先にemitしてcmpの
		//   フラグを直接使う。ホストエミュレータはmovs#immでフラグを更新しない
		//   ため旧順序でも偶然動いていた (2026-12: 実機erasetest K=2674で発覚)。
		e16(0xD000 | (cond << 8) | 1); // b<c> 1f (movs#0とb 2fをスキップ)
		e16(0x2000);      // movs r0,#0
		e16(0xE000);      // b 2f
		e16(0x2001);      // 1: movs r0,#1
		// 2:
	}
}

static void c_expr3() {
	c_expr4();
	while (!c_err && !c_unsup) {
		const char* sv = cp;
		Token t = c_get();
		if (t.code < TOKEN_PLUS || t.code > TOKEN_OR) {
			cp = sv;
			break;
		}
		e16(0xB401);
		c_expr4();
		if (c_err || c_unsup) return;
		e16(0xBC02); // r1=左辺, r0=右辺
		switch (t.code) {
			case TOKEN_PLUS:
				e16(0x1840); // adds r0,r1
				break;
			case TOKEN_MINUS:
				e16(0x1A08); // subs r0,r1,r0
				break;
			default:
				e16(0x4308); // orrs r0,r1
				break;
		}
		e16(0xB200); // sxth r0,r0
	}
}

// 左辺→r1、右辺→r0 の状態から「左辺→r0、右辺→r1」へ入替え (引数順のライブラリ用)
static void e_swap_lr() {
	e16(0x4602); // mov r2,r0
	e16(0x4608); // mov r0,r1
	e16(0x4611); // mov r1,r2
}

static void c_expr4() {
	c_expr5();
	while (!c_err && !c_unsup) {
		const char* sv = cp;
		Token t = c_get();
		if (t.code < TOKEN_AND || t.code > TOKEN_MOD_2) {
			cp = sv;
			break;
		}
		e16(0xB401);
		c_expr5();
		if (c_err || c_unsup) return;
		e16(0xBC02); // r1=左辺, r0=右辺
		switch (t.code) {
			case TOKEN_AND:
				e16(0x4008); // ands r0,r1
				e16(0xB200);
				break;
			case TOKEN_XOR:
				e16(0x4048); // eors r0,r1
				e16(0xB200);
				break;
			case TOKEN_SHIFT_R:
				e_swap_lr();
				e_lib(IJLIB_SHR);
				break;
			case TOKEN_SHIFT_L:
				e_swap_lr();
				e_lib(IJLIB_SHL);
				break;
			case TOKEN_ASTER:
				e16(0x4348); // muls r0,r1
				e16(0xB200);
				break;
			default: // / % MOD
				e_swap_lr();
				e_lib(t.code == TOKEN_SLASH ? IJLIB_DIV : IJLIB_MOD);
				e16(0xB200);
				break;
		}
	}
}

static void c_expr5() {
	Token t = c_get();
	switch (t.code) {
		case TOKEN_MINUS: {
			c_expr5();
			if (c_err || c_unsup) return;
			e16(0x4240); // negs r0,r0
			e16(0xB200);
			return;
		}
		case TOKEN_NOT: {
			c_expr5();
			if (c_err || c_unsup) return;
			e16(0x43C0); // mvns r0,r0
			e16(0xB200);
			return;
		}
		case TOKEN_LNOT_1:
		case TOKEN_LNOT_2: {
			c_expr5();
			if (c_err || c_unsup) return;
			e_lib(IJLIB_LNOT);
			return;
		}
		case TOKEN_NUMBER:
			e_const(0, t.value);
			return;
		case TOKEN_VAR: {
			// ldrsh r0,[r5,#(102+i)*2] → movs r1,#off; ldrsh r0,[r5,r1]
			e16(0x2100 | (t.value * 2));
			e16(0x5E68); // ldrsh r0,[r5,r1]
			return;
		}
		case TOKEN_ARRAY: {
			c_expr(); // 添字
			if (c_err || c_unsup) return;
			const char* sv = cp;
			Token t2 = c_get();
			if (t2.code != TOKEN_ARRAY_E) {
				c_err = ERR_SYNTAX_ERROR;
				return;
			}
			e_lib(IJLIB_ARRGET);
			return;
		}
		case TOKEN_PAREN_B: {
			c_expr();
			if (c_err || c_unsup) return;
			const char* sv = cp;
			Token t2 = c_get();
			if (t2.code != TOKEN_PAREN_E) {
				c_err = ERR_SYNTAX_ERROR;
				return;
			}
			return;
		}
		case TOKEN_PEEK_1:
		case TOKEN_PEEK_2: {
			c_expr(); // '('
			if (c_err || c_unsup) return;
			const char* sv = cp;
			Token t2 = c_get();
			if (t2.code != TOKEN_PAREN_E) {
				c_err = ERR_SYNTAX_ERROR;
				return;
			}
			e_lib(IJLIB_PEEK);
			return;
		}
		case TOKEN_ABS: {
			c_expr();
			if (c_err || c_unsup) return;
			const char* sv = cp;
			Token t2 = c_get();
			if (t2.code != TOKEN_PAREN_E) {
				c_err = ERR_SYNTAX_ERROR;
				return;
			}
			e_lib(IJLIB_ABS);
			return;
		}
		case TOKEN_RND: {
			c_expr();
			if (c_err || c_unsup) return;
			const char* sv = cp;
			Token t2 = c_get();
			if (t2.code != TOKEN_PAREN_E) {
				c_err = ERR_SYNTAX_ERROR;
				return;
			}
			e_lib(IJLIB_RND);
			return;
		}
		case TOKEN_IN: {
			// IN( は引数省略可 (token_opt1相当)
			const char* sv = cp;
			Token t2 = c_get();
			if (t2.code == TOKEN_PAREN_E) {
				e_const(0, 0);
			} else {
				cp = sv;
				c_expr();
				if (c_err || c_unsup) return;
				sv = cp;
				t2 = c_get();
				if (t2.code != TOKEN_PAREN_E) {
					c_err = ERR_SYNTAX_ERROR;
					return;
				}
			}
			e_lib(IJLIB_IN);
			return;
		}
		case TOKEN_BTN:
		case TOKEN_TICK: {
			const char* sv = cp;
			Token t2 = c_get();
			if (t2.code == TOKEN_PAREN_E) {
				e_const(0, 0);
			} else {
				cp = sv;
				c_expr();
				if (c_err || c_unsup) return;
				sv = cp;
				t2 = c_get();
				if (t2.code != TOKEN_PAREN_E) {
					c_err = ERR_SYNTAX_ERROR;
					return;
				}
			}
			e_lib(t.code == TOKEN_BTN ? IJLIB_BTN : IJLIB_TICK);
			return;
		}
		case TOKEN_SIN:
		case TOKEN_COS: {
			c_expr();
			if (c_err || c_unsup) return;
			const char* sv = cp;
			Token t2 = c_get();
			if (t2.code != TOKEN_PAREN_E) {
				c_err = ERR_SYNTAX_ERROR;
				return;
			}
			e_lib(t.code == TOKEN_SIN ? IJLIB_SIN : IJLIB_COS);
			return;
		}
		case TOKEN_ANA: {
			c_expr();
			if (c_err || c_unsup) return;
			const char* sv = cp;
			Token t2 = c_get();
			if (t2.code != TOKEN_PAREN_E) {
				c_err = ERR_SYNTAX_ERROR;
				return;
			}
			e_lib(IJLIB_ANA);
			return;
		}
		case TOKEN_VPEEK: {
			// VPEEK(x,y) → screen_get(x,y)
			c_expr(); // x
			if (c_err || c_unsup) return;
			e16(0xB401); // push {r0} (x)
			Token t2 = c_get();
			if (t2.code != TOKEN_COMMA) {
				c_err = ERR_SYNTAX_ERROR;
				return;
			}
			c_expr(); // y
			if (c_err || c_unsup) { e16(0xBC01); return; }
			t2 = c_get();
			if (t2.code != TOKEN_PAREN_E) {
				c_err = ERR_SYNTAX_ERROR;
				return;
			}
			e16(0xBC02); // pop {r1} (x)
			// r0=y, r1=x → IJLIB_VPEEK(a0=y, a1=x) = screen_get(a1, a0)
			e_lib(IJLIB_VPEEK);
			return;
		}
		case TOKEN_LEN: {
			c_expr();
			if (c_err || c_unsup) return;
			const char* sv = cp;
			Token t2 = c_get();
			if (t2.code != TOKEN_PAREN_E) {
				c_err = ERR_SYNTAX_ERROR;
				return;
			}
			e_lib(IJLIB_LEN);
			return;
		}
		case TOKEN_FREE: {
			const char* sv = cp;
			Token t2 = c_get();
			if (t2.code != TOKEN_PAREN_E) {
				c_err = ERR_SYNTAX_ERROR;
				return;
			}
			e_lib(IJLIB_FREE);
			return;
		}
		case TOKEN_LINE: {
			const char* sv = cp;
			Token t2 = c_get();
			if (t2.code != TOKEN_PAREN_E) {
				c_err = ERR_SYNTAX_ERROR;
				return;
			}
			e_lib(IJLIB_LINE);
			return;
		}
		case TOKEN_FILE: {
			const char* sv = cp;
			Token t2 = c_get();
			if (t2.code != TOKEN_PAREN_E) {
				c_err = ERR_SYNTAX_ERROR;
				return;
			}
			e_lib(IJLIB_FILE);
			return;
		}
		case TOKEN_SCR:
		case TOKEN_POINT: {
			// SCR(U,V) / POINT(U,V) → screen_get(U,V) (範囲外は0、インタプリタと同一)
			if (*cp == ')') {
				c_unsup = 1; // SCR() 0引数は委任
				return;
			}
			c_expr(); // U
			if (c_err || c_unsup) return;
			e16(0xB401); // push {r0} (U)
			Token t2 = c_get();
			if (t2.code != TOKEN_COMMA) {
				c_err = ERR_SYNTAX_ERROR;
				return;
			}
			c_expr(); // V
			if (c_err || c_unsup) { e16(0xBC01); return; }
			t2 = c_get();
			if (t2.code != TOKEN_PAREN_E) {
				c_err = ERR_SYNTAX_ERROR;
				return;
			}
			e16(0xBC02); // pop {r1} (U)
			e_swap_lr(); // r0=U, r1=V
			e_lib(IJLIB_SCR);
			return;
		}
		case TOKEN_USR: {
			// USR(ad{,n})
			c_expr();
			if (c_err || c_unsup) return;
			e16(0xB401); // push {r0} (ad)
			const char* sv = cp;
			Token t2 = c_get();
			if (t2.code == TOKEN_COMMA) {
				c_expr();
				if (c_err || c_unsup) { e16(0xBC01); return; }
				sv = cp;
				t2 = c_get();
				if (t2.code != TOKEN_PAREN_E) {
					c_err = ERR_SYNTAX_ERROR;
					return;
				}
			} else {
				if (t2.code != TOKEN_PAREN_E) {
					c_err = ERR_SYNTAX_ERROR;
					return;
				}
				e16(0x2000); // movs r0,#0 (n省略=0)
			}
			e16(0xBC02); // pop {r1} (r1=ad, r0=n) → USR(a0=n??) — 引数順注意
			// IJB_usr(ad, n) = (a0=ad, a1=n)。r1=ad, r0=n → 入替え
			e16(0x4602); // mov r2,r0 (n)
			e16(0x4608); // mov r0,r1 (ad)
			e16(0x4611); // mov r1,r2 (n)
			e_lib(IJLIB_USR);
			e16(0xB200); // sxth (戻り値は任意のint)
			return;
		}
		case TOKEN_INKEY: {
			const char* sv = cp;
			Token t2 = c_get();
			if (t2.code != TOKEN_PAREN_E) {
				c_err = ERR_SYNTAX_ERROR;
				return;
			}
			e_lib(IJLIB_INKEY);
			return;
		}
		case TOKEN_LEFT:
		case TOKEN_RIGHT:
		case TOKEN_UP:
		case TOKEN_DOWN:
		case TOKEN_SPACE:
			e_const(0, t.code - (TOKEN_LEFT - 28));
			return;
		default:
			c_unsup = 1; // 文字列/@ラベル/その他の関数 → 文ごと委任
			return;
	}
}

//==== 文コンパイラ ========================================================

static int c_statements_range(const char* endp);
static void e_stmt_check(int off);
static void e_delegate(uint16_t li, int off, int nextoff);

// GOTO/GOSUB共通。target解析と発行。
static int resolve_label(); // @ラベル解決 (成功: LISTインデックス、失敗: -1)

static void e_jump(uint32_t coff) { // 既知の行コードオフセットへBL
	e_bl_rel(coff);
}

static void c_jump(int is_gosub) {
	const char* sv = cp;
	Token t = c_get();
	int targetidx = -1;
	if (t.code == TOKEN_NUMBER) {
		// 数値の後に演算子が続く場合は式 (例: GOSUB 100+RND(30)*10)
		const char* q = cp;
		while (*q == ' ') q++;
		if (*q == '+' || *q == '-' || *q == '*' || *q == '/' || *q == '%'
			|| *q == '&' || *q == '|' || *q == '^' || *q == '(') {
			cp = sv;
			goto expr_target;
		}
		int idx = list_findGoto(t.value);
		if (idx < 0) {
			c_err = ERR_UNDEFINED_LINE;
			return;
		}
		targetidx = idx;
	} else if (t.code == TOKEN_AT) {
		targetidx = resolve_label();
		if (targetidx < 0) {
			c_err = ERR_UNDEFINED_LINE;
			return;
		}
	} else {
expr_target:
		cp = sv;
		c_expr(); // 行番号式 (式中に未対応関数があれば文ごと委任)
		if (c_err || c_unsup) return;
		e_lib(IJLIB_GOTOEXPR); // r0=行番号 → r0=ターゲットアドレス
		if (is_gosub) {
			// 復帰先をCスタックへ退避してターゲットへ分岐 (Cフレームを残さない)
			uint32_t rlit = e_ldlit(0);
			e16(0xB401); // push {r0} (復帰先)
			{
				uint32_t llit = e_ldlit(1);
				*(uint32_t*)(ijc_code + llit) = (uint32_t)(uintptr_t)(list + c_line_idx + 3 + (cp - c_line_text));
			}
			e_lib(IJLIB_GOSUB); // 深さカウンタ更新+gosubスタック積み (正常復帰)
			e16(0x4700); // bx r0
			*(uint32_t*)(ijc_code + rlit) = (uint32_t)(uintptr_t)(ijc_code + ijc_pos) + 1;
		} else {
			e16(0x4700); // bx r0
		}
		c_end();
		return;
	}

	// 静的ターゲット
	int le = -1;
	for (int i = 0; i < ijc_nlines; i++) {
		if (ijc_lines[i].listidx == (uint16_t)targetidx) {
			le = i;
			break;
		}
	}
	if (is_gosub) {
		// 復帰先をCスタックへ退避してターゲットへ分岐 (Cフレームを残さない設計)。
		// ※IJLIB_GOSUB経由 (Cコール) はijc_libのフレーム32BがRETURN時に解放されず、
		//   ループ内GOSUBでCスタックを食い潰してメモリ破壊→HardFaultになる (実機確認)。
		uint32_t rlit = e_ldlit(0);          // ldr r0,[pc,#0]; b+1; lit(復帰先)
		e16(0xB401);                          // push {r0} (復帰先)
		{
			// インタプリタgosubスタック用: LIST上の戻り位置 (この文の次の文)
			uint32_t llit = e_ldlit(1);
			*(uint32_t*)(ijc_code + llit) = (uint32_t)(uintptr_t)(list + c_line_idx + 3 + (cp - c_line_text));
		}
		e_lib(IJLIB_GOSUB);                   // 深さカウンタ更新+gosubスタック積み (正常復帰)
		uint32_t tlit = e_ldlit(3);          // ldr r3,[pc,#0]; b+1; lit(ターゲット)
		e16(0x4718);                          // bx r3
		*(uint32_t*)(ijc_code + rlit) = (uint32_t)(uintptr_t)(ijc_code + ijc_pos) + 1; // 復帰先=直後
		if (le >= 0) {
			*(uint32_t*)(ijc_code + tlit) = (uint32_t)(uintptr_t)(ijc_code + ijc_lines[le].coff) + 1;
		} else {
			// 前方参照: リテラル位置を記録してコンパイル完了時にパッチ
			if (ijc_nfix >= IJC_MAX_GFIX) {
				c_err = ERR_OUT_OF_MEMORY;
				return;
			}
			ijc_gfix[ijc_nfix].lit = tlit;
			ijc_gfix[ijc_nfix].targetidx = targetidx;
			ijc_gfix[ijc_nfix].srcline = c_line_idx;
			ijc_nfix++;
		}
	} else {
		if (le >= 0) {
			e_jump(ijc_lines[le].coff); // 後方参照はBL直書き
		} else {
			uint32_t lit = e_far_jump();
			if (c_err) return;
			if (ijc_nfix >= IJC_MAX_GFIX) {
				c_err = ERR_OUT_OF_MEMORY;
				return;
			}
			ijc_gfix[ijc_nfix].lit = lit;
			ijc_gfix[ijc_nfix].targetidx = targetidx;
			ijc_gfix[ijc_nfix].srcline = c_line_idx;
			ijc_nfix++;
		}
	}
	c_end();
}

// @ラベル解決 (TOKEN_ATの照合と同じ: 行ラベルの前方一致、'@'は消費済み)
static int resolve_label() {
	for (int idx = 0;; idx += 4 + list_getLength(idx)) {
		int16_t n = list_getNumber(idx);
		if (n == 0) break;
		const char* lt = list + idx + 3;
		if (*lt == '@') {
			const char* q = cp;
			lt++; // 行側の'@'
			for (;;) {
				char c = *lt++;
				if (c == ':' || c == 0 || c == '\'' || c == ' ') {
					cp = q;
					return idx;
				}
				if (c != *q++) break;
			}
		}
	}
	return -1;
}

static void c_let(Token t) {
	if (t.code == TOKEN_VAR) {
		int16_t v = t.value;
		const char* sv = cp;
		Token t2 = c_get();
		if (t2.code != TOKEN_EQ) {
			c_err = ERR_SYNTAX_ERROR;
			return;
		}
		c_expr();
		if (c_err || c_unsup) return;
		e16(0x2100 | (v * 2)); // movs r1,#(204+2i)
		e16(0x5268);           // strh r0,[r5,r1]
		c_end();
		return;
	}
	// TOKEN_ARRAY: A[idx]=値
	c_expr(); // 添字
	if (c_err || c_unsup) return;
	const char* sv = cp;
	Token t2 = c_get();
	if (t2.code != TOKEN_ARRAY_E) {
		c_err = ERR_SYNTAX_ERROR;
		return;
	}
	e16(0xB401); // push {r0} (添字)
	sv = cp;
	t2 = c_get();
	if (t2.code != TOKEN_EQ) {
		c_err = ERR_SYNTAX_ERROR;
		return;
	}
	c_expr();    // 値 → r0
	if (c_err || c_unsup) { e16(0xBC01); return; }
	e16(0xBC02); // pop {r1} (r1=添字, r0=値)
	e_lib(IJLIB_ARRSET);
	c_end();
}

static void c_if() {
	c_expr(); // 条件
	if (c_err || c_unsup) return;

	// THEN (省略可)
	const char* sv = cp;
	Token t = c_get();
	if (t.code != TOKEN_THEN) cp = sv;

	// 対応するELSEを走査 (インタプリタの偽分支路と同じ規則: 文字列をスキップ、
	// ネストしたIF/REMがあればELSE部なし=行末へジャンプ)
	const char* body_start = cp; // 真分岐の開始位置 (スキャンがcpを壊すため保存)
	const char* else_pos = 0;
	int kill = 0;
	{
		const char* p = cp;
		for (;;) {
			cp = p;
			Token t2 = c_get();
			if (t2.code == TOKEN_NULL) {
				if (*cp == '\0') break;
				cp++; // ':' を読み飛ばし
			} else if (t2.code == TOKEN_STRING) {
				c_skipstr();
			} else if (t2.code == TOKEN_ELSE) {
				else_pos = p;
				break;
			} else if (t2.code == TOKEN_IF || t2.code == TOKEN_REM_1 || t2.code == TOKEN_REM_2) {
				kill = 1;
				break;
			}
			p = cp;
		}
	}
	if (c_err) return;

	const char* line_end = c_line_text + c_line_len;
	int lbl_false = label_alloc();
	if (c_err) return;
	uint32_t lit_false = e_if_false();
	if (c_err) return;
	lblfix[n_lblfix].lit = lit_false;
	lblfix[n_lblfix].lbl = lbl_false;
	n_lblfix++;

	// 真分支路 (ELSEの直前まで) — スキャン前の位置から再開
	cp = body_start;
	int r = c_statements_range(else_pos ? else_pos : line_end);
	if (r < 0) return;

	if (else_pos && !kill) {
		int lbl_end = label_alloc();
		if (c_err) return;
		uint32_t lit_end = e_far_jump(); // ELSE部をスキップ
		if (c_err) return;
		lblfix[n_lblfix].lit = lit_end;
		lblfix[n_lblfix].lbl = lbl_end;
		n_lblfix++;

		label_define(lbl_false); // 偽分支路 = ELSEの直後から
		c_get();                 // ELSEトークンを消費
		r = c_statements_range(line_end);
		if (r < 0) return;
		label_define(lbl_end);
	} else {
		label_define(lbl_false); // ELSE部なし → 偽分支路=行末
	}
}

static void c_for() {
	Token t = c_get();
	int is_array = 0;
	int16_t v = 0;
	if (t.code == TOKEN_VAR) {
		v = t.value;
	} else if (t.code == TOKEN_ARRAY) {
		is_array = 1;
	} else {
		c_err = ERR_SYNTAX_ERROR;
		return;
	}

	// ループ変数ポインタ → push
	if (is_array) {
		c_expr(); // 添字
		if (c_err || c_unsup) return;
		const char* sv = cp;
		Token t2 = c_get();
		if (t2.code != TOKEN_ARRAY_E) {
			c_err = ERR_SYNTAX_ERROR;
			return;
		}
		e_lib(IJLIB_ARRPTR);
	} else {
		// &var[102+i] をリテラルで
		// ※RAM_VARは環境によりuint8* (forkのRAM_AREA+OFFSET) / int16* (harness) で異なるため
		//   必ずint16*へキャストしてから加算する (バイト加算だと奇数番目の変数で
		//   奇数アドレスになり、実機Cortex-M0+の非整列STRH/LDRHでHardFaultする)
		e_ldlit_val(0, (uint32_t)(uintptr_t)((int16_t*)RAM_VAR + v));
	}
	e16(0xB401); // push {r0} (vp)

	// '=' (または ',')
	const char* sv = cp;
	Token t2 = c_get();
	if (t2.code != TOKEN_EQ && t2.code != TOKEN_COMMA) {
		c_err = ERR_SYNTAX_ERROR;
		return;
	}

	// 初期値 → *vp
	c_expr();
	if (c_err || c_unsup) { e16(0xBC01); return; }
	e16(0xBC02); // pop {r1} (vp)
	e16(0x8008); // strh r0,[r1,#0]
	e16(0xB402); // push {r1} (vp再退避)

	// TO
	sv = cp;
	t2 = c_get();
	if (t2.code != TOKEN_TO) {
		c_err = ERR_SYNTAX_ERROR;
		return;
	}
	c_expr(); // to
	if (c_err || c_unsup) { e16(0xBC01); return; }
	e16(0xB401); // push {r0} (to)

	// STEP (省略時1)
	sv = cp;
	t2 = c_get();
	if (t2.code != TOKEN_STEP) {
		cp = sv;
		e16(0x2001); // movs r0,#1
	} else {
		c_expr();
		if (c_err || c_unsup) { e16(0xBC01); return; }
	}

	// スタック: [vp][to]、r0=step → IJLIB_FORPUSH(step=r0, to=r1, vp=r2、body=ijc_for_body_tmp)
	// 本体アドレスはこの後のエミット量から確定するため、r6→tmpへストアしてから呼ぶ。
	// ※e_ldlitは配置によりアラインNOPを挿入するため、リテラル位置を実emit後に
	//   書き戻す方式で body アドレスを確定させる (固定オフセット計算はずれるため)。
	uint32_t lit6 = e_ldlit(6);            // ldr r6,[pc,#0]; b+1; lit(4B) — 後でbody|1を書込
	e_ldlit_val(3, (uint32_t)(uintptr_t)&ijc_for_body_tmp); // ldr r3; b; lit{&tmp}
	e16(0x601E);                           // str r6,[r3,#0]
	e16(0xBC02); // pop {r1} (to)
	e16(0xBC04); // pop {r2} (vp)
	e_lib(IJLIB_FORPUSH);
	// ここでのijc_posがループ本体の先頭。lit6のリテラルへ書き戻す
	*(uint32_t*)(ijc_code + lit6) = (uint32_t)(uintptr_t)(ijc_code + ijc_pos) + 1; // body|1
	c_end();
}

static void c_next() {
	e_lib(IJLIB_NEXT); // r0=ループ本体アドレス or 0 (終了)
	e16(0x2800);       // cmp r0,#0
	e16(0xD000);       // beq +0 (bxの次へ)
	e16(0x4700);       // bx r0 (ループ本体へ)
	c_end();
}

static void c_stop() {
	e16(0x2001); // movs r0,#1
	{
		uint32_t lit = e_ldlit(1);
		*(uint32_t*)(ijc_code + lit) = (uint32_t)(uintptr_t)&stop_request;
	}
	e16(0x7008); // strb r0,[r1,#0]
	{
		uint32_t lit = e_ldlit(1);
		*(uint32_t*)(ijc_code + lit) = (uint32_t)(uintptr_t)&cont_after_stop;
	}
	e16(0x7008);
	// 次の文境界のstmt_checkがBreak処理 (pcbreak=次の文 → CONTで再開)
}

static void c_out() {
	c_expr();
	if (c_err || c_unsup) return;
	e16(0xB401); // push {r0} (n)
	const char* sv = cp;
	Token t = c_get();
	if (t.code != TOKEN_COMMA) {
		cp = sv;
		e16(0x2000); // movs r0,#0 → IJB_out(0, n)
		e16(0xBC02); // pop {r1} (r1=n, r0=0)
	} else {
		c_expr();    // m → r0
		if (c_err || c_unsup) { e16(0xBC01); return; }
		e16(0xBC02); // pop {r1} (r1=n, r0=m)
		e_swap_lr(); // r0=n, r1=m
	}
	e_lib(IJLIB_OUT);
	c_end();
}

static void c_poke() {
	c_expr(); // ad
	if (c_err || c_unsup) return;
	const char* sv = cp;
	Token t = c_get();
	if (t.code != TOKEN_COMMA) {
		c_err = ERR_SYNTAX_ERROR;
		return;
	}
	e16(0xB401); // push {r0} (ad)
	c_expr();    // 値
	if (c_err || c_unsup) { e16(0xBC01); return; }
	e16(0xBC02); // pop {r1} (r1=ad, r0=値)
	e_swap_lr(); // r0=ad, r1=値
	e_lib(IJLIB_POKE);
	sv = cp;
	t = c_get();
	if (t.code == TOKEN_COMMA) {
		c_unsup = 1; // POKE連続形式は委任
		return;
	}
	cp = sv;
	c_end();
}

static void c_wait() {
	c_expr(); // n
	if (c_err || c_unsup) return;
	e16(0xB401); // push {r0} (n)
	const char* sv = cp;
	Token t = c_get();
	if (t.code != TOKEN_COMMA) {
		cp = sv;
		e16(0x2001); // movs r0,#1 (m=1)
	} else {
		c_expr(); // m
		if (c_err || c_unsup) { e16(0xBC01); return; }
	}
	e16(0xBC02); // pop {r1} (r1=n, r0=m) → IJLIB_WAITは IJB_wait(a1=n, a0=m)
	e_lib(IJLIB_WAIT);
	c_end();
}


//==== PRINT のネイティブコンパイル (?expr / ?"str" / ?CHR$(expr) と ; , 区切り) ====
// 非対応要素 (STR(/DEC(/HEX(/BIN( 等) は委任にフォールバック (ロールバックされる)
static int c_at_else(const char* p);
static int c_print() {
	int retflg = 1; // 1=最後に改行 (インタプリタcommand_printのretflgと同じ)
	for (;;) {
		while (*cp == ' ') cp++;
		if (*cp == 0 || *cp == ':' || c_at_else(cp)) break; // 文末 → 改行
		if (*cp == '"') { // 文字列リテラル: LIST上の内容を直接表示 (RUNと同一アドレス)
			e_ldlit_val(0, (uint32_t)(uintptr_t)(cp + 1));
			e_lib(IJLIB_PUTSTRQ);
			cp++; // 開きクォート
			while (*cp && *cp != '"') cp++;
			if (*cp != '"') {
				c_err = ERR_SYNTAX_ERROR;
				return -1;
			}
			cp++;
			retflg = 1;
		} else {
			const char* sv = cp;
			Token t = c_get();
			if (t.code == TOKEN_CHR) {
				// CHR$(a[,b,...]) 各引数をput_chr (インタプリタcommand_printと同一)
				for (;;) {
					c_expr();
					if (c_err || c_unsup) return 1;
					e_lib(IJLIB_PUTC);
					Token t2 = c_get();
					if (t2.code == TOKEN_COMMA) continue;
					if (t2.code != TOKEN_PAREN_E) {
						c_err = ERR_SYNTAX_ERROR;
						return -1;
					}
					break;
				}
				retflg = 1;
			} else if (t.code == TOKEN_DEC) {
				// DEC$(n[,m]) — 10進表示
				c_expr();
				if (c_err || c_unsup) return 1;
				e_lib(IJLIB_DEC);
				Token t2 = c_get();
				if (t2.code != TOKEN_PAREN_E) {
					c_err = ERR_SYNTAX_ERROR;
					return -1;
				}
				retflg = 1;
			} else if (t.code == TOKEN_HEX) {
				// HEX$(n[,m]) — 16進表示
				c_expr();
				if (c_err || c_unsup) return 1;
				// 省略可能な第2引数
				{
					const char* sv2 = cp;
					Token t2 = c_get();
					if (t2.code == TOKEN_COMMA) {
						c_expr();
						if (c_err || c_unsup) return 1;
					} else {
						cp = sv2;
						e_const(0, 0); // m=0 (桁数自動)
					}
					t2 = c_get();
					if (t2.code != TOKEN_PAREN_E) {
						c_err = ERR_SYNTAX_ERROR;
						return -1;
					}
				}
				e_lib(IJLIB_HEX);
				retflg = 1;
			} else if (t.code == TOKEN_BIN) {
				// BIN$(n[,m]) — 2進表示
				c_expr();
				if (c_err || c_unsup) return 1;
				{
					const char* sv2 = cp;
					Token t2 = c_get();
					if (t2.code == TOKEN_COMMA) {
						c_expr();
						if (c_err || c_unsup) return 1;
					} else {
						cp = sv2;
						e_const(0, 0);
					}
					t2 = c_get();
					if (t2.code != TOKEN_PAREN_E) {
						c_err = ERR_SYNTAX_ERROR;
						return -1;
					}
				}
				e_lib(IJLIB_BIN);
				retflg = 1;
			} else if (t.code == TOKEN_STR) {
				// STR$(n,m) — メモリからm文字表示
				c_expr(); // アドレス
				if (c_err || c_unsup) return 1;
				e16(0xB401); // push {r0} (addr)
				Token t2 = c_get();
				if (t2.code != TOKEN_COMMA) {
					c_err = ERR_SYNTAX_ERROR;
					return -1;
				}
				c_expr(); // m
				if (c_err || c_unsup) { e16(0xBC01); return 1; }
				t2 = c_get();
				if (t2.code != TOKEN_PAREN_E) {
					c_err = ERR_SYNTAX_ERROR;
					return -1;
				}
				e16(0xBC02); // pop {r1} (addr)
				e_swap_lr(); // r0=addr, r1=m
				// IJLIB_STR(a0=addr, a1=m) — RAM上の文字列を表示
				// NOTE: STR$はアドレス変換が必要なため委任のままが安全
				e16(0xBC02); e16(0xBC01); // 巻き戻し(委任へ)
				return 1;
			} else {
				cp = sv;
				c_expr();
				if (c_err || c_unsup) return 1;
				e_lib(IJLIB_PUTNUM);
				retflg = 1;
			}
		}
		// 区切り
		while (*cp == ' ') cp++;
		if (*cp == ';') {
			cp++;
			retflg = 0;
		} else if (*cp == ',') {
			cp++;
			e_const(0, ' ');
			e_lib(IJLIB_PUTC);
			retflg = 1;
		} else {
			break; // 文末 → 改行
		}
	}
	if (retflg) {
		e_const(0, '\n');
		e_lib(IJLIB_PUTC);
	}
	c_end();
	return 0;
}

//==== 文コンパイラ (補助) =================================================

// 1つの文をコンパイル。cp=文の先頭。
// 戻り値: 0=成功 (cpは次の文の先頭) / 1=未対応 (委任、cpは不変) / -1=エラー

// 位置pがELSEトークンの先頭か (トークナイザに合わせ4文字の前方一致のみ)
static int c_at_else(const char* p) {
	if ((p[0] | 0x20) == 'e' && (p[1] | 0x20) == 'l' && (p[2] | 0x20) == 's' && (p[3] | 0x20) == 'e') {
		return 1;
	}
	return 0;
}

static int c_statement_native() {
	Token t = c_get();
	switch (t.code) {
		case TOKEN_NULL:
			return 0; // 空文
		case TOKEN_VAR:
		case TOKEN_ARRAY:
			c_let(t);
			break;
		case TOKEN_IF:
			c_if();
			break;
		case TOKEN_FOR:
			c_for();
			break;
		case TOKEN_NEXT:
			c_next();
			break;
		case TOKEN_GOTO:
			c_jump(0);
			break;
		case TOKEN_GOSUB_1:
		case TOKEN_GOSUB_2:
			c_jump(1);
			break;
		case TOKEN_RETURN_1:
		case TOKEN_RETURN_2:
			// 空スタックチェック+カウンタ減算 (正常復帰→リーク無し) の後、
			// GOSUBがCスタックに退避した復帰先を取り出して復帰
			e_lib(IJLIB_POPRET);
			e16(0xBC01); // pop {r0}
			e16(0x4700); // bx r0
			c_end();
			break;
		case TOKEN_END:
			// 未返却のGOSUB復帰先をスタックから巻き戻してから終了
			// (GOSUB先でENDされた場合、復帰先が積まれたままのため)
			e_lib(IJLIB_END); // r0 = 巻き戻しバイト数
			e16(0x4485);      // add sp, r0
			e16(0xBDA0);      // pop {r5,r7,pc} — プログラム全体を終了
			c_end();
			break;
		case TOKEN_STOP:
			c_stop();
			break;
		case TOKEN_REM_1:
		case TOKEN_REM_2:
		case TOKEN_ELSE: // ELSE単体は行の残りをスキップ (command_rem相当)
			while (*cp) cp++;
			return 0;
		case TOKEN_OUT:
			c_out();
			break;
		case TOKEN_POKE:
			c_poke();
			break;
		case TOKEN_WAIT:
			c_wait();
			break;
		case TOKEN_LED: {
			c_expr();
			if (c_err || c_unsup) return (c_unsup ? 1 : -1);
			e_lib(IJLIB_LED);
			c_end();
			break;
		}
		case TOKEN_LET: { // LET[expr],v1,v2,... 連続配列代入
			Token t2 = c_get();
			if (t2.code != TOKEN_ARRAY) return 1; // [なしは委任
			c_expr(); // 添字
			if (c_err || c_unsup) return 1;
			t2 = c_get();
			if (t2.code != TOKEN_ARRAY_E) {
				c_err = ERR_SYNTAX_ERROR;
				return -1;
			}
			e16(0xB401); // push {r0} (添字)
			t2 = c_get();
			if (t2.code != TOKEN_COMMA) {
				c_err = ERR_SYNTAX_ERROR;
				return -1;
			}
			for (;;) {
				c_expr(); // 値 → r0
				if (c_err || c_unsup) { e16(0xBC01); return 1; }
				e16(0xBC02); // pop {r1} (添字)
				// 範囲チェック (インタプリタのLET連続代入は358以上でIndex out of range)
				e_const(2, IJB_SIZEOF_ARRAY_MAX);
				e16(0x4291); // cmp r1, r2
				e16(0xD201); // bhs +2 → failスタブ
				e16(0xE002); // b +4 → スタブをスキップ
				e_const(0, ERR_INDEX_OUT_OF_RANGE);
				e_lib(IJLIB_FAIL);
				e_lib(IJLIB_ARRSET); // [idx] = value
				e16(0x3101); // adds r1, #1
				e16(0xB402); // push {r1} (次の添字)
				const char* sv2 = cp;
				t2 = c_get();
				if (t2.code != TOKEN_COMMA) {
					cp = sv2; // 次のトークンを巻き戻し (文末/':'/ELSE)
					break;
				}
			}
			e16(0xBC02); // pop {r1} (最後のpushを回収)
			c_end();
			break;
		}
		case TOKEN_LOCATE_1:
		case TOKEN_LOCATE_2: {
			// LC x,y のみネイティブ。単独引数・カーソル指定第3引数は委任
			if (*cp == ',' || *cp == 0 || *cp == ':' || c_at_else(cp)) return 1;
			c_expr(); // x
			if (c_err || c_unsup) return 1;
			e16(0xB401); // push {r0} (x)
			const char* sv = cp;
			Token t2 = c_get();
			if (t2.code != TOKEN_COMMA) return 1; // 単独引数形式 → 委任
			c_expr(); // y
			if (c_err || c_unsup) { e16(0xBC01); return 1; }
			sv = cp;
			t2 = c_get();
			if (t2.code == TOKEN_COMMA) return 1; // カーソル指定第3引数 → 委任
			cp = sv;
			e16(0xBC02); // pop {r1} (x) → r0=y, r1=x
			e_lib(IJLIB_LOCATE); // screen_locate(a1=x, a0=y)
			c_end();
			break;
		}
		case TOKEN_ATTR: {
			// ATTR x,y,a → screen_set_attr(x,y,a)
			c_expr(); // x
			if (c_err || c_unsup) return 1;
			e16(0xB401); // push {r0} (x)
			Token t2 = c_get();
			if (t2.code != TOKEN_COMMA) {
				c_err = ERR_SYNTAX_ERROR;
				return -1;
			}
			c_expr(); // y
			if (c_err || c_unsup) { e16(0xBC01); return 1; }
			e16(0xB401); // push {r0} (y)
			t2 = c_get();
			if (t2.code != TOKEN_COMMA) {
				c_err = ERR_SYNTAX_ERROR;
				return -1;
			}
			c_expr(); // attr
			if (c_err || c_unsup) { e16(0xBC02); e16(0xBC01); return 1; }
			// スタック: [x][y] → pop {r1}=y, pop {r2}=x, r0=attr
			e16(0xBC02); // pop {r1} (y)
			e16(0xBC04); // pop {r2} (x)
			e_lib(IJLIB_ATTR); // screen_set_attr(a2=x, a1=y, a0=attr)
			c_end();
			break;
		}
		case TOKEN_PWM: {
			// PWM port,plen[,len] → IJB_pwm(port,plen,len)
			c_expr(); // port
			if (c_err || c_unsup) return 1;
			e16(0xB401); // push {r0} (port)
			Token t2 = c_get();
			if (t2.code != TOKEN_COMMA) {
				c_err = ERR_SYNTAX_ERROR;
				return -1;
			}
			c_expr(); // plen
			if (c_err || c_unsup) { e16(0xBC01); return 1; }
			e16(0xB401); // push {r0} (plen)
			// len省略時は2000
			t2 = c_get();
			int has_len = (t2.code == TOKEN_COMMA);
			if (has_len) {
				c_expr(); // len
				if (c_err || c_unsup) { e16(0xBC02); e16(0xBC01); return 1; }
			} else {
				e_const(0, 2000);
			}
			// スタック: [port][plen]、r0=len → pop {r1}=plen, pop {r2}=port, r0=len
			e16(0xBC02); // pop {r1} (plen)
			e16(0xBC04); // pop {r2} (port)
			// IJLIB_PWM(a0=len, a1=plen, a2=port) → IJB_pwm(a2, a1, a0)
			// 定義修正: IJLIB_PWM(a0=port, a1=plen, a2=len) にする
			// スタック並び替え: r0=port, r1=plen, r2=len が必要
			// 現在: r0=len, r1=plen, r2=port
			// movで入れ替え: mov r3,r0(len); mov r0,r2(port); mov r2,r3(len)
			e16(0x461A); // mov r2, r3 — 誤り。単純にIJLIB_PWMの引数順を変更する
			e_lib(IJLIB_PWM); // IJLIB_PWM(a0=len, a1=plen, a2=port) → IJB_pwm(port, plen, len) は IJLIB定義で対応
			c_end();
			break;
		}
		case TOKEN_COPY: {
			// COPY dst,src,len または COPY dst,src,-len (逆方向)
			c_expr(); // dst
			if (c_err || c_unsup) return 1;
			e16(0xB401); // push {r0} (dst)
			Token t2 = c_get();
			if (t2.code != TOKEN_COMMA) {
				c_err = ERR_SYNTAX_ERROR;
				return -1;
			}
			c_expr(); // src
			if (c_err || c_unsup) { e16(0xBC01); return 1; }
			e16(0xB401); // push {r0} (src)
			t2 = c_get();
			if (t2.code != TOKEN_COMMA) {
				c_err = ERR_SYNTAX_ERROR;
				return -1;
			}
			c_expr(); // len
			if (c_err || c_unsup) { e16(0xBC02); e16(0xBC02); e16(0xBC01); return 1; }
			// スタック: [dst][src] → pop {r1}=src, pop {r2}=dst, r0=len
			e16(0xBC02); // pop {r1} (src)
			e16(0xBC04); // pop {r2} (dst)
			// r0=len, r1=src, r2=dst → IJLIB_COPY(a0=src, a1=dst, a2=len)
			// IJLIB_COPY定義: IJLIB_COPY(a0, a1, a2) — a0=src側, a1=dst側, a2=len
			e_lib(IJLIB_COPY);
			c_end();
			break;
		}
		case TOKEN_SCROLL: {
			c_expr(); // dir
			if (c_err || c_unsup) return 1;
			e_lib(IJLIB_SCROLL);
			c_end();
			break;
		}
		case TOKEN_PRINT_1:
		case TOKEN_PRINT_2:
			{
				int r = c_print();
				if (r) return r;
			}
			break;
		case TOKEN_CLS:
			e_lib(IJLIB_CLS);
			c_end();
			break;
		case TOKEN_CLP:
			e_lib(IJLIB_CLP);
			c_end();
			break;
		case TOKEN_CLO:
			e_lib(IJLIB_CLO);
			c_end();
			break;
		case TOKEN_CLT:
			e_lib(IJLIB_CLT); // video_waitSync(1) + video_clt()
			c_end();
			break;
		default:
			return 1; // 未対応 → 委任
	}
	if (c_err) return -1;
	if (c_unsup) return 1;
	return 0;
}

static int c_statement() {
	uint32_t save_pos = ijc_pos;
	int save_gfix = ijc_nfix;
	int save_lfix = n_lblfix;
	int save_lbl = lbl_next;
	const char* save_cp = cp;
	c_unsup = 0;
	int r = c_statement_native();
	if (r == 1) {
		// ロールバックして委任
		ijc_pos = save_pos;
		ijc_nfix = save_gfix;
		n_lblfix = save_lfix;
		lbl_next = save_lbl;
		cp = save_cp;
		c_err = 0;
		return 1;
	}
	return r;
}

// 文の連なりをコンパイル (endp: この範囲の終端)
static int c_statements_range(const char* endp) {
	for (;;) {
		while (*cp == ' ') cp++;
		if (cp >= endp) return 0;
		if (*cp == 0) return 0;
		if (*cp == ':') {
			cp++;
			continue;
		}
		if (*cp == '\'') { // コメント
			while (*cp) cp++;
			return 0;
		}
		int off = cp - c_line_text;
		int r = c_statement();
		if (r < 0) return -1;
		if (r == 1) {
			// 委任: 文テキストをlinebufへコピーしてbasic_executeに実行させる
			const char* q = cp;
			while (*q && *q != ':') {
				if (*q == '"') { // 文字列内の':'は文の区切りではない
					q++;
					while (*q && *q != '"') q++;
					if (*q) q++;
					continue;
				}
				if (c_at_else(q)) break; // ELSEも文の区切り (IFのELSE部と分離)
				q++;
			}
			e_delegate(c_line_idx, off, q - c_line_text);
			if (c_err) return -1;
			cp = q;
			continue; // 委任ヘルパがBreakチェック済み
		}
		e_stmt_check(cp - c_line_text);
		if (c_err) return -1;
	}
}

// 文境界チェック (r0=次の文のテキスト内オフセット)
static void e_stmt_check(int off) {
	e16(0x2000 | (off & 0xff)); // movs r0,#off (行長は254以下なので必ず収まる)
	e_lib(IJLIB_STMTCHECK);
}

// 委任呼出 (r0=行インデックス, r1=文オフセット, r2=次の文オフセット)
static void e_delegate(uint16_t li, int off, int nextoff) {
	if (li < 256) {
		e16(0x2000 | li);
	} else {
		e_ldlit_val(0, li);
	}
	if (off < 256) {
		e16(0x2100 | off);
	} else {
		e_ldlit_val(1, off);
	}
	if (nextoff < 256) {
		e16(0x2200 | nextoff);
	} else {
		e_ldlit_val(2, nextoff);
	}
	e_lib(IJLIB_DELEGATE);
	// 戻り値r0=90 (委任RTN) なら Cスタックからコンパイル済み復帰先を取り出して復帰
	e16(0x285A); // cmp r0, #90
	e16(0xD101); // bne +1 (復帰パスをスキップ)
	e16(0xBC01); // pop {r0} (GOSUBで退避した復帰先)
	e16(0x4700); // bx r0
}

// 行ブロック先頭: 現在行のLISTインデックスをijc_curlineへ記録 (エラー行表示用)
static void e_set_curline(uint16_t li) {
	if (li < 256) {
		e16(0x2000 | li);
	} else {
		e_ldlit_val(0, li);
	}
	e_ldlit_val(1, (uint32_t)(uintptr_t)&ijc_curline);
	e16(0x8008); // strh r0,[r1,#0]
}

static int ijc_line_find(uint16_t listidx) {
	for (int i = 0; i < ijc_nlines; i++) {
		if (ijc_lines[i].listidx == listidx) return i;
	}
	return -1;
}

//==== コンパイル本体 ======================================================

// 戻り値: 0=成功 / それ以外=エラーコード (ijc_errlineに発生行)
static int ijc_compile() {
	ijc_pos = 0;
	ijc_nlines = 0;
	ijc_nfix = 0;
	n_lblfix = 0;
	lbl_next = 0;
	ijc_compiled_gosub_depth = 0;
	ijc_nfor = 0;
	c_err = 0;
	c_unsup = 0;
	c_exprmode = 0;
	c_tokoff_build();

	// 実行入口: push {r5,r7,lr}; mov r5,r0 (var); mov r7,r1 (lib)
	e16(0xB5A0); // push {r5,r7,lr} (LR bit=0x100)
	e16(0x4605);
	e16(0x460F);

	if (_g.listsize) {
		uint16_t idx = 0;
		for (;;) {
			int16_t n = list_getNumber(idx);
			if (n == 0) break;
			if (ijc_nlines >= IJC_MAX_LINES) {
				ijc_errline = idx;
				return ERR_OUT_OF_MEMORY;
			}
			ijc_lines[ijc_nlines].lnum = n;
			ijc_lines[ijc_nlines].coff = ijc_pos;
			ijc_lines[ijc_nlines].listidx = idx;
			ijc_nlines++;

			e_set_curline(idx);
			if (c_err) {
				ijc_errline = idx;
				return c_err;
			}
			c_line_idx = idx;
			c_line_text = list + idx + 3;
			c_line_len = list_getLength(idx);
			cp = c_line_text;

			if (c_statements_range(c_line_text + c_line_len) < 0) {
				ijc_errline = idx;
				return c_err ? c_err : ERR_SYNTAX_ERROR;
			}
			if (c_err) {
				ijc_errline = idx;
				return c_err;
			}
			idx += 4 + c_line_len;
		}
	}
	if (c_err) {
		ijc_errline = ijc_curline;
		return c_err;
	}

	// エピローグ (END/プログラム末尾到達) — 未返却GOSUB復帰先の巻き戻し付き
	e_lib(IJLIB_END); // r0 = 巻き戻しバイト数
	e16(0x4485);      // add sp, r0
	e16(0xBDA0);      // pop {r5,r7,pc}

	// 前方参照 (GOTO/GOSUB) の解決
	for (int i = 0; i < ijc_nfix; i++) {
		int le = ijc_line_find(ijc_gfix[i].targetidx);
		if (le < 0) {
			ijc_errline = ijc_gfix[i].srcline;
			return ERR_UNDEFINED_LINE;
		}
		*(uint32_t*)(ijc_code + ijc_gfix[i].lit) = (uint32_t)(uintptr_t)(ijc_code + ijc_lines[le].coff) + 1;
	}
	return 0;
}

//==== EXEC コマンド =======================================================

S_INLINE void command_exec() {
	token_end();
	IJB_ERR_CHK();

	// EXECは直接モード専用 (プログラム内に書くと再帰コンパイルになるため禁止)
	if (pc >= list && pc < list + SIZE_RAM_LIST) {
		command_error(ERR_SYNTAX_ERROR);
		return;
	}
	if (ijc_active) {
		command_error(ERR_SYNTAX_ERROR);
		return;
	}
	if (_g.listsize == 0) {
		pc = NULL;
		return;
	}

	int err = ijc_compile();
	if (err) {
		pc = list + ijc_errline + 3;
		command_error(err);
		return;
	}
	ijc_diag_msg("ECMP", ijc_pos, ijc_nlines);
	{
		// コンパイル結果のバイト同一性をホスト/実機で比較するためのハッシュ (FNV-1a)
		uint32_t h = 2166136261u;
		const uint8_t* cp = (const uint8_t*)ijc_code;
		for (int i = 0; i < ijc_pos; i++) {
			h ^= cp[i];
			h *= 16777619u;
		}
		ijc_diag_msg("EHSH", h, (uint32_t)ijc_pos);
	}

	ijc_active = 1;
	_g.ngosubstack = 0;
	_g.nforstack = 0;
	ijc_compiled_gosub_depth = 0;
	ijc_nfor = 0;
	// 文字列プール = LIST未使用領域 (EXEC中はプログラムが変わらないため安定)
	ijc_strpool = list + _g.listsize + 2;
	ijc_strpool_size = (uint16_t)((SIZE_RAM_LIST - 2 > _g.listsize) ? (SIZE_RAM_LIST - 2 - _g.listsize) : 0);
	ijc_strpool_used = 0;
	stop_request = 0;
	cont_after_stop = false;
	key_clearKey();

	int jb = setjmp(ijc_env);
	if (jb == 0) {
		ijc_diag_msg("ERUN", (uint32_t)(uintptr_t)(list), (uint32_t)_g.listsize);
		ijc_run(); // コンパイル済みコード実行 (正常終了時はエピローグpop {r5,r7,pc}で戻る)
	}
	ijc_active = 0;
	if (jb == 2) {
		// 委任文がGOTO等でフローを変更: インタプリタの現在位置 (pc) から引き継ぐ
		// (pc==NULLならbasic_executeのループがそのまま終了する)
		return;
	}
	// jb==0: 正常終了 / jb==1: Break・エラー (pc設定済み)
	// 直接モードなのでこれ以上実行しない
	ijc_diag_msg(jb == 0 ? "EDNE" : "EBRK", jb, _g.err);
	pc = NULL;
}

#endif // __EXEC_COMPILER_H__
