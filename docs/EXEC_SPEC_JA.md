# EXEC コマンド仕様

この文書は、`EXEC` コマンド（`src/exec_compiler.h`）の内部動作、
生成コードの構造、対応文/式、委任（フォールバック）機構などをまとめた仕様書です。

---

## 1. 概要

`EXEC` は、IchigoJam BASIC 1.6.1 (4K 版) のプログラムを
Cortex-M0+ (RP2040) 向けの **ARM Thumb-1 ネイティブコード** にコンパイルし、
通常のインタプリタ実行より高速に実行する機能です。

- **対象**: `LIST` 上の BASIC プログラム全体
- **出力**: 内部コードバッファ `ijc_code[]` 上の Thumb-1 機械語
- **実行**: 生成コードを直接 `blx` でジャンプして実行
- **未対応文**: 1 文単位でインタプリタ (`basic_execute`) へ委任

---

## 2. 全体構成

`src/exec_compiler.h` は単一ヘッダで、以下の 6 つのモジュールから構成されます。

| セクション | 主な責務 |
|---|---|
| 1. 定数・ライブラリ番号 | `IJLIB_*` ディスパッチ番号、バッファサイズ |
| 2. 実行時ランタイム | `ijc_lib()`、`ijc_delegate()`、`ijc_for_push()` 等 |
| 3. コードエミッタ | Thumb-1 命令の直書き (`e16`/`e32`/`e_lib` 等) |
| 4. スキャナ | `token_get()` の非破壊ミラー (`c_get()` 等) |
| 5. 式コンパイラ | `c_expr()` 〜 `c_expr5()` |
| 6. 文コンパイラ | `c_statement()`、`c_statements_range()`、`command_exec()` |

---

## 3. レジスタ規約

生成コード内で使用するレジスタは以下の通りです。

| レジスタ | 用途 | 備考 |
|---|---|---|
| R0 | 式評価結果・第1引数 | スクラッチ |
| R1 | 第2引数 | スクラッチ |
| R2 | 第3引数 | スクラッチ |
| R3 | ライブラリ番号 | `movs r3,#op; blx r7` で呼出 |
| R5 | 変数領域基底 (`RAM_VAR`) | callee-saved |
| R6 | スクラッチ | `ijc_run()` の clobber 宣言必須 |
| R7 | ライブラリディスパッチャ `&ijc_lib` | callee-saved |

プロローグ / エピローグ:

```asm
push {r5,r7,lr}
mov  r5, r0       ; var 基底
mov  r7, r1       ; ijc_lib
...
pop  {r5,r7,pc}
```

---

## 4. ライブラリディスパッチャ

生成コードから C 言語ランタイムを呼び出すための統一インタフェースです。

```asm
movs r3, #IJLIB_xxx
blx  r7
```

`ijc_lib(int a0, int a1, int a2, int op)` が呼ばれ、`op` に応じた処理を行います。

### 4.1 主要ライブラリ番号

| 番号 | 名前 | 動作 |
|---|---|---|
| 0 | `IJLIB_DIV` | `calcDiv(a0, a1)`、0 割でエラー |
| 1 | `IJLIB_MOD` | `calcMod(a0, a1)`、0 割でエラー |
| 2 | `IJLIB_RND` | `IJB_random(a0)` |
| 3 | `IJLIB_PEEK` | `IJB_peek(a0)` |
| 4 | `IJLIB_POKE` | `IJB_poke(a0, a1)` |
| 5 | `IJLIB_IN` | `IN(a0)` |
| 6 | `IJLIB_BTN` | `IJB_btn(a0)` |
| 7 | `IJLIB_WAIT` | `IJB_wait(a1, a0)` |
| 8 | `IJLIB_OUT` | `IJB_out(a0, a1)` |
| 9 | `IJLIB_LED` | `IJB_led(a0)` |
| 10 | `IJLIB_ABS` | `\|a0\|` |
| 11 | `IJLIB_LNOT` | `!a0` |
| 12 | `IJLIB_LAND` | `a0 && a1` |
| 13 | `IJLIB_LOR` | `a0 \|\| a1` |
| 14 | `IJLIB_SHL` | IchigoJam シフト左 |
| 15 | `IJLIB_SHR` | IchigoJam シフト右 |
| 16 | `IJLIB_TICK` | `video_tick(a0)` |
| 17 | `IJLIB_USR` | `IJB_usr(a0, a1)` |
| 18 | `IJLIB_SIN` | `sin360(a0)` |
| 19 | `IJLIB_COS` | `sin360(a0+90)` |
| 20 | `IJLIB_INKEY` | `INKEY()` |
| 21 | `IJLIB_ARRGET` | 配列読み出し `[idx]` |
| 22 | `IJLIB_ARRSET` | 配列書き込み `[idx]=value` |
| 23 | `IJLIB_ARRPTR` | 配列ポインタ取得 |
| 24 | `IJLIB_STMTCHECK` | 文境界での Break/ESC チェック |
| 25 | `IJLIB_DELEGATE` | 未対応文の委任実行 |
| 26 | `IJLIB_FORPUSH` | FOR フレーム push |
| 27 | `IJLIB_NEXT` | NEXT → 本体アドレス or 0 |
| 28 | `IJLIB_GOTOEXPR` | 式 GOTO のアドレス解決 |
| 29 | `IJLIB_GOSUB` | コンパイル済み GOSUB 深度更新 |
| 30 | `IJLIB_POPRET` | RETURN 用復帰先取り出し |
| 31 | `IJLIB_FAIL` | 実行時エラー |
| 32 | `IJLIB_CLS` | `screen_clear()` |
| 33 | `IJLIB_CLT` | `video_waitSync(1); video_clt()` |
| 34 | `IJLIB_CLP` | `screen_clp()` |
| 35 | `IJLIB_CLO` | `IJB_clo()` |
| 36 | `IJLIB_END` | 未返却 GOSUB 復帰先の巻き戻し |
| 37 | `IJLIB_PUTNUM` | `put_num(a0)` |
| 38 | `IJLIB_PUTSTRQ` | LIST 上の `"..."` 文字列表示 |
| 39 | `IJLIB_PUTC` | `put_chr(a0 & 0xff)` |
| 40 | `IJLIB_SCR` | `screen_get(a0, a1)` |
| 41 | `IJLIB_LOCATE` | `screen_locate(a1, a0)` |
| 42 | `IJLIB_ATTR` | `screen_set_attr(a2, a1, a0)` |
| 43 | `IJLIB_SCROLL` | `screen_scroll(a0)` |
| 44 | `IJLIB_VPEEK` | `screen_get(a0, a1)` |
| 45 | `IJLIB_LEN` | 文字列長 |
| 46 | `IJLIB_ASC` | 1 文字目コード |
| 47 | `IJLIB_FILE` | `FILE()` (常に 0) |
| 48 | `IJLIB_LINE` | 現在行番号 |
| 49 | `IJLIB_FREE` | LIST 空き容量 |
| 50 | `IJLIB_I2CR` | `I2CR()` |
| 51 | `IJLIB_I2CW` | `I2CW()` |
| 52 | `IJLIB_STR` | `STR$(addr, len)` |
| 53 | `IJLIB_DEC` | `DEC$(n)` |
| 54 | `IJLIB_HEX` | `HEX$(n, m)` |
| 55 | `IJLIB_BIN` | `BIN$(n, m)` |
| 56 | `IJLIB_PWM` | `IJB_pwm(a2, a1, a0)` |
| 57 | `IJLIB_COPY` | メモリコピー |
| 58 | `IJLIB_ANA` | `IJB_ana(a0)` |

---

## 5. 委任（デリゲート）機構

未対応の文は、その文のテキストを一時バッファにコピーし、
`basic_execute()` に 1 文だけ実行させます。

```
生成コード中: movs r0, li; movs r1, off; movs r2, nextoff; blx r7  ; IJLIB_DELEGATE
              cmp r0, #90
              beq 委任RTN復帰パス
```

- 通常終了: コンパイル実行を継続
- 戻り値 `90`: 委任された `RTN/RETURN` → C スタックに退避したコンパイル済み復帰先へ戻る
- `pc` が LIST 内を指す (`longjmp(2)`): 委任文内で `GOTO`/`GOSUB` 等でフローが変わったため、
  以降はインタプリタ実行へ引き継ぐ

### 5.1 委任される主なケース

- 未対応の命令 (`RUN`, `CONT`, `LIST`, `INPUT`, `SAVE`, `LOAD`, `SWITCH`, `SLEEP`, 等)
- 未対応の関数 (`POS`, `RND` 以外の特殊関数、`PAL`, `ATTR` 関数等)
- 文字列リテラルを含む一部の複雑な文
- `LC` のカーソル指定第 3 引数など、特殊な構文

### 5.2 委任できない文

以下は `RUN`/`CONT` 等、プログラムカウンタを書き換えて継続実行するため、
`EXEC` 実行中に使うとコンパイルエラーになります。

- `RUN`, `CONT`
- プログラム内に `EXEC` を書くこと（再帰コンパイル防止）

---

## 6. コンパイルと実行の流れ

```
command_exec()
  └─ ijc_compile()
       ├─ 各行情報テーブル ijc_lines[] を構築
       ├─ 各行を c_statements_range() でコンパイル
       │    ├─ 各文を c_statement() で処理
       │    │    ├─ 対応文 → ネイティブコード生成
       │    │    └─ 未対応文 → 委任ヘルパ生成（ロールバック）
       │    └─ 文境界で e_stmt_check() を挿入
       └─ GOTO/GOSUB 前方参照を ijc_lines[] から解決
  └─ ijc_run()
       └─ 生成コードを blx で実行
```

### 6.1 実行時の復帰 (`setjmp`/`longjmp`)

`ijc_env` を使って以下の制御を行います。

| `longjmp` 値 | 意味 |
|---|---|
| 0 | 正常終了（生成コードがエピローグで戻ってきた） |
| 1 | Break/エラー（`ijc_fail()` または `ijc_stmt_check()` から） |
| 2 | 委任文がフローを変更 → インタプリタに引き継ぎ |

---

## 7. 対応文

`c_statement_native()` でネイティブコンパイルされる文です。

| 文 | 備考 |
|---|---|
| 変数代入 (`A=...`) | スカラー変数 |
| 配列代入 (`[n]=...`) | 単一値および `LET[n],v1,v2,...` 連続代入 |
| `IF ...` | `IF expr THEN` / `IF expr GOTO` / `IF ... ELSE` |
| `FOR ... NEXT` | ネステッド対応、STEP 対応 |
| `GOTO` / `GOSUB` | 行番号リテラルは直接ジャンプ、式は `IJLIB_GOTOEXPR` |
| `RETURN` / `RTN` | コンパイル済み GOSUB からの復帰 |
| `END` | 未返却 GOSUB 復帰先を巻き戻して終了 |
| `STOP` | Break 状態へ移行 |
| `OUT` | `OUT port, val` |
| `POKE` | `POKE ad, val` |
| `WAIT` | `WAIT n` / `WAIT -n` |
| `LED` | `LED n` |
| `LOCATE` | `LC x,y`（第 3 引数カーソル指定は委任） |
| `ATTR` | `ATTR x,y,a` |
| `PWM` | `PWM port, plen[, len]` |
| `COPY` | `COPY dst, src, len`（負値で逆方向） |
| `SCROLL` | `SCROLL dir` |
| `PRINT` / `?` | 数値、文字列リテラル、`CHR$()`、`DEC$()`、`HEX$()`、`BIN$()` |
| `CLS` / `CLP` / `CLO` / `CLT` | 画面制御 |
| `REM` / `'` / `ELSE` 単体 | コメント/スキップ |

### 7.1 未対応で委任される主な文

- `INPUT`, `LIST`, `EDIT`, `NEW`, `RENUM`
- `SAVE`, `LOAD`, `FILES`, `SDON/SDOFF`
- `SLEEP`, `RESET`, `BPS`, `UART`, `KBD`, `DAC`
- `VIDEO`, `COLOR`, `PAL`, `DRAW`, `PSET`, `LINE` 等の画面描画系
- `PLAY`, `TEMPO`, `BEEP`, `SOUND`, `SRND` 等のサウンド系
- `NEO.*`, `NEOSCROLL.*`, `WS.LED`, `IR.*`, `ENV.*`, `EJ.*`, `PCA.*`, `MCP.*`, `HC595.*`, `IOT.*` 等の拡張命令

---

## 8. 対応式・関数

### 8.1 演算子

| 優先度 | 演算子 |
|---|---|
| 1 | `||` (論理 OR) |
| 2 | `&&` (論理 AND) |
| 3 | `=`, `==`, `<>`, `!=`, `<`, `<=`, `>`, `>=` |
| 4 | `+`, `-`, `\|` (ビット OR) |
| 5 | `&`, `^`, `<<`, `>>`, `*`, `/`, `%` |
| 6 | 単項 `-`, `~`, `!`, `()` |

### 8.2 対応関数・一次子

| 種別 | 例 |
|---|---|
| 数値定数 | `123`, `#FF`, `` `1010 `` |
| 変数 | `A` 〜 `Z` |
| 配列 | `[0]` 〜 `[357]` |
| 関数 | `PEEK`, `ABS`, `RND`, `IN`, `BTN`, `TICK`, `SIN`, `COS`, `ANA`, `VPEEK`, `LEN`, `FREE`, `LINE`, `FILE`, `SCR`, `POINT`, `USR`, `INKEY` |
| 定数トークン | `LEFT`, `RIGHT`, `UP`, `DOWN`, `SPACE` |

### 8.3 未対応で委任される主な式

- 文字列リテラル、変数への文字列代入、文字列関数 (`ASC` 以外)
- `@ラベル`
- `POS`, `ANA` 以外のポート関数
- `RND()` 以外の多くの組み込み関数 (`PAL()`, `ATTR()`, `DISTANCE()`, `RGB()`, 等)
- `I2CR/I2CW` は未実装（ライブラリ番号は予約）

---

## 9. FOR / NEXT / GOSUB の実装詳細

### 9.1 FOR

1. ループ変数へ初期値を代入
2. `IJLIB_FORPUSH` で専用スタック `ijc_forstack[]` にフレームを保存
   - 要素: `vp` (変数ポインタ), `to`, `step`, `ival`, `body` (ループ本体先頭)
3. 本体実行後、`IJLIB_NEXT` を呼び出し
4. `NEXT` は終了条件を判定し、継続なら本体アドレスを返す

### 9.2 GOSUB / RETURN

- GOSUB 時: 生成コードが `lr` を C スタックに push してからターゲットへ分岐
- RETURN 時: `IJLIB_POPRET` で深度チェック後、スタックから復帰先を pop して `bx r0`
- 委任された `RTN/RETURN` は `IJLIB_DELEGATE` の戻り値 `90` で検出

### 9.3 GOTO (式)

行番号が式 (`GOTO N*10`) の場合は `IJLIB_GOTOEXPR` で実行時に行テーブルから検索します。

---

## 10. ホスト検証

実機なしで EXEC コンパイラを検証するためのホストビルドがあります。

### 10.1 実機経路ホスト再現 (`tests/host_repro`)

```sh
cd tests/host_repro
gcc -O0 -g -w -std=gnu11 -funsigned-char -I ../.. -I platsrc -I ../../src \
    ijexec_test.c -o ijexec_test
./ijexec_test
```

本物の `basic_execute` + `exec_compiler.h` + Thumb-1 エミュレータを組み合わせ、
実機と同じ `EXEC → 委任 → インタプリタ` の経路を PC 上で再現します。

### 10.2 EXEC コンパイラ ホストハーネス (`tests/host_test`)

```sh
cd tests/host_test
gcc -O1 -g -w -I../../src -I../../IchigoJam_BASIC harness.c -o harness
./harness
```

生成コードをエミュレータで実行し、変数の最終値を検証する回帰テストです。

### 10.3 デバッグ用マクロ

| マクロ | 効果 |
|---|---|
| `IJC_DIAG` | 実機での診断ログを有効化（`[ECMP]`/`[EHSH]`/`[ERUN]`/`[EDNE]`/`[EBRK]` 等） |
| `IJC_TRACE_RW` | 配列/POKE の読み書きトレースを有効化 |
| `IJC_HOST_RUN` | ホストテストでエミュレータ経由の実行を有効化 |

---

## 11. 制限事項

- 生成コードサイズは `IJC_CODE_BYTES` (64KB) に制限されています。
- 行数は `IJC_MAX_LINES` (768) までです。
- 前方参照（GOTO/GOSUB）は `IJC_MAX_GFIX` (512)、IF ラベルは `IJC_MAX_LBLFIX` (256) までです。
- 配列添字の範囲チェックは行わず、インタプリタと同様にメモリ前後にアクセスする可能性があります。
- 16bit 演算を基本とし、オーバーフロー等の挙動はインタプリタに近づけるよう設計されています。

---

## 12. 関連ファイル

| ファイル | 説明 |
|---|---|
| `src/exec_compiler.h` | EXEC コンパイラ本体 |
| `src/init.h` | 60Hz タイマー ISR、NTSC 表示シャドウバッファ |
| `src/main.c` | `command_exec()` 呼出元、メインループ |
| `tests/host_repro/ijexec_test.c` | 実機経路ホスト再現テスト |
| `tests/host_test/harness.c` | EXEC ホスト検証ハーネス |
