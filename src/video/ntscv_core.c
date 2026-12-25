/*----------------------------------------------------------------------------

ntscv_core.c — PWM+DMA映像出力エンジン (docs/ntsc_video_spec.md §5)

Copyright (c) 2026 the IchigoJam-RP2040Zero authors. MIT license.

構成: 4つのDMAチャネルが2走査線分 (NTSCV_CHUNK_SAMPLES) ずつをPWMのCC比較
レジスタへ供給し、完了ごとに次のチャネルへ相互chainで即再始動する
(4チャネルリング)。各チャネルは4スロット (=508µs) ごとに1度だけ
ストリームするため、バッファ再構築の期限は508µsあり、WS2812送信等の
割込み禁止 (最大約31µs) や compose の遅れが重なっても大幅な余裕がある
(2チャネル+127µs期限では IJ合成~92µs+31µs が期限すれすれになり、
はずれた際にバッファ終端の外側 (ガード値・隣接RAM) が信号として
再生されて白いノイズラインが出ることがある → 4リング化で解消)。

期限を超えた場合に備え、リングの直後に「安全チャンク」(黒い有効な
2走査線分) を置く。万一バッファ終端からはみ出して再生しても白い
ゴミではなく黒い2ラインとして出る。

完了割込み (DMA_IRQ_1、最高優先度0) で「次に表示するチャンク」の
内容を完了した側のバッファへ書き込む (arm_next[] = 各チャネルが次に
表示するチャンクの先頭ライン。1チャンク=8ライン間隔で+8進行し、
525ライン (=262.5チャンク、境界チャンクは折返し合成) のフレーム境界も
mod 525の算術が自動的に追跡する (gcd(8,525)=1のため全ライン値を巡回))。

割込み合流 (508µs以上の割込み停止) が起きた場合は、その時点で
ストリーミング中 (BUSY) のチャネルは内容の再構築を諦めて目標だけ
進め、アイドルのチャネルだけ再構築する → 垂直位相は保たれる。
通常運用では合流はフラッシュ書込時のみで、その後 ntscv_init() で
位相を合わせ直す。

----------------------------------------------------------------------------*/

#include "ntscv.h"
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/pwm.h"
#include "hardware/dma.h"
#include "hardware/irq.h"
#include "hardware/uart.h"
#include <assert.h>

#define NTSCV_DMA_CHANNELS 4

// 診断: シリアルログ (storage.hと同名の別TUローカル実装)。
// 通常ビルドでは出力を無効化する (IJB_DIAG定義時のみ有効)。
#ifndef IJB_DIAG
static void diag_log(const char *s) {
    (void)s;
}
#else
static void diag_log(const char *s) {
    while (*s) {
        uart_putc_raw(uart0, *s++);
    }
    uart_putc_raw(uart0, '\r');
    uart_putc_raw(uart0, '\n');
}
#endif

volatile uint16_t ntscv_frame_seq = 0;
volatile uint8_t ntscv_mode = NTSCV_MODE_COLOR_TEXT;
volatile uint8_t ntscv_ij_zoom = 1;
volatile uint8_t ntscv_ij_cursor_xor = 0;
volatile int16_t ntscv_ij_cursor_cell = -1;
volatile uint8_t ntscv_running = 0;

/* DMAチャンクバッファ (1チャネル分=2走査線) ×4 + 安全チャンク。
   前後のガード値でバッファ境界の破壊を検知する。
   安全チャンクは期限超過時のはみ出し再生が「黒い有効ライン」に
   なるよう黑色で埋めておく (起動時に1度だけ) */
typedef struct {
    volatile uint32_t guard_a;
    uint16_t chunk[NTSCV_DMA_CHANNELS][NTSCV_CHUNK_SAMPLES];
    uint16_t safe_chunk[NTSCV_CHUNK_SAMPLES];
    volatile uint32_t guard_b;
} ntscv_bufs_t;

static ntscv_bufs_t ntscv_dma_bufs __attribute__((aligned(4)));

static uint dma_ch[NTSCV_DMA_CHANNELS];
static uint pwm_slice_num;
static uint out_pin;
static bool engine_inited = false;
static bool irq_handler_installed = false;
static void (*line_hook_cb)(void);

/* 次に各チャネルのバッファへ詰めるチャンクの先頭ライン番号。
   各チャネルは4チャンク (8ライン) 先を担当する */
static volatile uint16_t arm_next[NTSCV_DMA_CHANNELS];

/* 診断: 割込み合流 (長期割込み遅延) の累積回数 */
static volatile uint16_t merge_events = 0;

/* 診断: DMA IRQハンドラ呼出累計 (フラッシュ書込み中の割込み継続確認用) */
volatile uint32_t ntscv_irq_count = 0;

static inline uint16_t advance_chunk(uint16_t n)
{
    /* 1チャネルは4スロット (2ライン×4=8ライン) 先のチャンクを担当する。
       mod 525 (525と8は互いに素 → 全チャンク値を67ステップ弱で巡回する) */
    n = (uint16_t)(n + NTSCV_CHUNK_LINES * NTSCV_DMA_CHANNELS);
    return n < NTSCV_LINES_PER_FRAME ? n : (uint16_t)(n - NTSCV_LINES_PER_FRAME);
}

static void __not_in_flash_func(arm_channel)(int idx)
{
    uint16_t first = arm_next[idx];
    ntscv_compose_chunk(ntscv_dma_bufs.chunk[idx], first);
    dma_channel_set_read_addr(dma_ch[idx], ntscv_dma_bufs.chunk[idx], false);
    arm_next[idx] = advance_chunk(first);
}

static void __not_in_flash_func(ntscv_dma_irq_handler)(void)
{
    ntscv_irq_count++;
    uint32_t done = dma_hw->ints1;
    dma_hw->ints1 = done;

    for (int i = 0; i < NTSCV_DMA_CHANNELS; i++) {
        uint32_t m = 1u << dma_ch[i];
        if (!(done & m)) continue;
        if (dma_channel_is_busy(dma_ch[i])) {
            /* 割込みが合流してこのチャネルは既に次チャンクを再生中:
               内容の再構築は諦めて目標だけ進める (垂直位相は保たれる) */
            merge_events++;
            arm_next[i] = advance_chunk(arm_next[i]);
        } else {
            arm_channel(i);
        }
    }

    /* 走査ラインごとのフック (TICK相当)。1チャンク=2ラインなので2回呼ぶ */
    if (line_hook_cb) {
        line_hook_cb();
        line_hook_cb();
    }
}

void ntscv_init(uint8_t gpio)
{
    if (engine_inited) ntscv_release();
    diag_log("[B0] ntscv_init");

    /* クロック: 呼び出し側でNTSCクロック設定済みのこと (未設定ならここで設定)。
       157.5MHz = 整数kHzなのでset_sys_clock_khzを使う (全プリセット共通)。 */
    if (clock_get_hz(clk_sys) != NTSCV_SYS_CLOCK_HZ) {
        set_sys_clock_khz(157500, true);
    }
    diag_log("[B0a] clock ok");

    ntscv_dma_bufs.guard_a = NTSCV_GUARD_A_VALUE;
    ntscv_dma_bufs.guard_b = NTSCV_GUARD_B_VALUE;

    /* 安全チャンク: 同期信号+黒画面の有効な2走査線 (はみ出し再生用) */
    ntscv_compose_safety_chunk(ntscv_dma_bufs.safe_chunk);

    if (ntscv_mode == 0) ntscv_mode = NTSCV_MODE_COLOR_TEXT;

    ntscv_render_boot_init(); /* ライン変換表 (割込み内の割り算排除) */
    ntscv_palette_default(); /* 既定パレット (RGB+半輝度+白+背景黒) */
    diag_log("[B0b] tables ok");

    out_pin = gpio;
    pwm_slice_num = pwm_gpio_to_slice_num(gpio);
    uint pwm_chan = pwm_gpio_to_channel(gpio); /* ピン偶奇 → スライスのA/B */

    gpio_set_function(gpio, GPIO_FUNC_PWM);
    pwm_config cfg = pwm_get_default_config();
    pwm_config_set_clkdiv(&cfg, 1.f);
    pwm_init(pwm_slice_num, &cfg, false);
    pwm_set_wrap(pwm_slice_num, NTSCV_PWM_WRAP); /* 11サイクル = 1サンプル */
    diag_log("[B1] dma cfg");

    /* DMAの書込先: CCレジスタの該当チャネル半分 (16ビット) */
    volatile void *cc_half = (pwm_chan == PWM_CHAN_A)
        ? (volatile void *)&pwm_hw->slice[pwm_slice_num].cc
        : (volatile void *)((uintptr_t)&pwm_hw->slice[pwm_slice_num].cc + 2);

    for (int i = 0; i < NTSCV_DMA_CHANNELS; i++) {
        dma_ch[i] = dma_claim_unused_channel(true);
    }
    for (int i = 0; i < NTSCV_DMA_CHANNELS; i++) {
        uint next = dma_ch[(i + 1) % NTSCV_DMA_CHANNELS];
        dma_channel_config c = dma_channel_get_default_config(dma_ch[i]);
        channel_config_set_transfer_data_size(&c, DMA_SIZE_16);
        channel_config_set_read_increment(&c, true);
        channel_config_set_write_increment(&c, false);
        channel_config_set_dreq(&c, DREQ_PWM_WRAP0 + pwm_slice_num);
        channel_config_set_chain_to(&c, next); /* 完了で次チャネルを即始動 */
        dma_channel_configure(dma_ch[i], &c,
                              cc_half,
                              ntscv_dma_bufs.chunk[i],
                              NTSCV_CHUNK_SAMPLES,
                              false);
    }

    /* 先頭4チャンク (ライン0-7) を用意し、各チャネルは4スロット先を作る */
    ntscv_running = 1;
    diag_log("[B2] chunks");
    for (int i = 0; i < NTSCV_DMA_CHANNELS; i++) {
        ntscv_compose_chunk(ntscv_dma_bufs.chunk[i],
                           (uint16_t)(i * NTSCV_CHUNK_LINES));
        arm_next[i] = (uint16_t)((NTSCV_DMA_CHANNELS + i) * NTSCV_CHUNK_LINES);
    }

    uint32_t mask = 0;
    for (int i = 0; i < NTSCV_DMA_CHANNELS; i++) mask |= 1u << dma_ch[i];
    /* 最高優先度にする。USB等より優先しないとチャンクのバッファ更新が
       間に合わず走査位相がずれて画面が流れる */
    irq_set_priority(DMA_IRQ_1, 0);
    if (!irq_handler_installed) {
        irq_set_exclusive_handler(DMA_IRQ_1, ntscv_dma_irq_handler);
        irq_handler_installed = true;
    }
    /* Do not inherit a completion/pending interrupt from a previous engine. */
    dma_hw->ints1 = mask;
    irq_clear(DMA_IRQ_1);
    dma_set_irq1_channel_mask_enabled(mask, true);
    irq_set_enabled(DMA_IRQ_1, true);
    diag_log("[B3] irq arm");

    pwm_set_enabled(pwm_slice_num, true);
    diag_log("[B4] dma start");
    dma_channel_start(dma_ch[0]);
    engine_inited = true;
    diag_log("[B5] ntscv_init done");
}

void ntscv_release(void)
{
    if (!engine_inited) return;
    uint32_t mask = 0;
    for (int i = 0; i < NTSCV_DMA_CHANNELS; i++) mask |= 1u << dma_ch[i];

    ntscv_running = 0;
    /* RP2040-E13: abort may raise a spurious completion.  Disable both the
       DMA sources and NVIC before touching the chained channels, then clear
       pending state after abort so an old IRQ cannot run against new slots. */
    dma_set_irq1_channel_mask_enabled(mask, false);
    irq_set_enabled(DMA_IRQ_1, false);
    pwm_set_enabled(pwm_slice_num, false);
    for (int i = 0; i < NTSCV_DMA_CHANNELS; i++) {
        dma_channel_abort(dma_ch[i]);
    }
    dma_hw->ints1 = mask;
    irq_clear(DMA_IRQ_1);

    for (int i = 0; i < NTSCV_DMA_CHANNELS; i++) {
        dma_channel_unclaim(dma_ch[i]);
    }
    /* Keep the RAM-resident handler registered for the next initialization.
       Repeatedly removing/rebuilding IRQ chain slots can lose video after a
       game-to-menu transition.  The IRQ remains disabled while released. */
    gpio_set_function(out_pin, GPIO_FUNC_NULL);
    engine_inited = false;
}

/* フラッシュ書込前の安全同期出力: 4チャンネルバッファを垂直同期領域
   （ライン0-7）で埋め、合成を停止する。DMAハードウェアは自動連鎖を
   続けるため、CPUを長時間止めてもTVは同期を保つ。 */
void ntscv_freeze_vsync(void)
{
    if (!engine_inited) return;
    for (int i = 0; i < NTSCV_DMA_CHANNELS; i++) {
        ntscv_compose_chunk(ntscv_dma_bufs.chunk[i],
                           (uint16_t)(i * NTSCV_CHUNK_LINES));
    }
    ntscv_running = 0;
}

void ntscv_unfreeze(void)
{
    ntscv_running = 1;
}

/* ソフトリセット: PWM/DMAを止めずにDMAリングをフィールド先頭から再構成する。
   フラッシュ書込後の位相再整合用。停止時間を極力短縮し、TVの同期ロックを維持する。 */
void ntscv_resync(void)
{
    if (!engine_inited) {
        ntscv_init(out_pin);
        return;
    }

    uint32_t mask = 0;
    for (int i = 0; i < NTSCV_DMA_CHANNELS; i++) mask |= 1u << dma_ch[i];

    /* DMA割込みを一時停止。NVIC/DMA両方のペンディングをクリアする */
    irq_set_enabled(DMA_IRQ_1, false);
    irq_clear(DMA_IRQ_1);
    dma_hw->ints1 = mask;

    /* 実行中のチャネルを安全に停止 */
    for (int i = 0; i < NTSCV_DMA_CHANNELS; i++) {
        dma_channel_abort(dma_ch[i]);
    }
    /* RP2040-E13: clear the spurious completion that abort may generate. */
    dma_hw->ints1 = mask;
    irq_clear(DMA_IRQ_1);

    /* フィールド先頭から4チャンクを再構成し、arm_nextも初期状態に戻す */
    for (int i = 0; i < NTSCV_DMA_CHANNELS; i++) {
        ntscv_compose_chunk(ntscv_dma_bufs.chunk[i],
                           (uint16_t)(i * NTSCV_CHUNK_LINES));
        arm_next[i] = (uint16_t)((NTSCV_DMA_CHANNELS + i) * NTSCV_CHUNK_LINES);
    }

    /* 各チャネルの読み出しアドレスと転送回数をリセット (設定・chainは不変) */
    for (int i = 0; i < NTSCV_DMA_CHANNELS; i++) {
        dma_channel_set_read_addr(dma_ch[i], ntscv_dma_bufs.chunk[i], false);
        dma_channel_set_transfer_count(dma_ch[i], NTSCV_CHUNK_SAMPLES, false);
    }

    /* 割込みを再有効化してchannel0から再開 */
    irq_set_enabled(DMA_IRQ_1, true);
    dma_channel_start(dma_ch[0]);
}

void ntscv_stop(void)
{
    /* 完全停止: DMA/PWM/割込みを解放して同期信号も出さない (ntscv.hの方針どおり)。
       フラグだけ立てて合成を止めると、4チャネルリングが同じ8走査線分の
       バッファを再生し続けてフィールドが崩れ、TVが定期的に再同期して
       画面がフラッシュする。再開は ntscv_init (video_on が自動で行う)。 */
    ntscv_release();
}

void ntscv_resume(void)
{
    ntscv_running = 1;
}

bool ntscv_active(void)
{
    return ntscv_running != 0;
}

void ntscv_set_line_hook(void (*cb)(void))
{
    line_hook_cb = cb;
}

uint16_t __not_in_flash_func(ntscv_debug_scanline)(void)
{
    /* 現在表示中の走査ライン ≈ ch0の次回表示チャンク先頭 - 8 (mod 525)。
       破壊検知のため1回の引き算のみ (結果が525以上なら呼び出し側で検知) */
    uint16_t n = arm_next[0];
    n = (uint16_t)(n + NTSCV_LINES_PER_FRAME
                          - NTSCV_CHUNK_LINES * NTSCV_DMA_CHANNELS);
    return n >= NTSCV_LINES_PER_FRAME ? (uint16_t)(n - NTSCV_LINES_PER_FRAME) : n;
}

// RAM配置必須: SAVE等のフラッシュ書込み中 (XIP停止) にコア0のハートビートから呼ばれる
uint16_t __attribute__((noinline)) __not_in_flash_func(ntscv_debug_events)(void)
{
    return merge_events;
}

uint32_t __attribute__((noinline)) __not_in_flash_func(ntscv_debug_irq_count)(void)
{
    return ntscv_irq_count;
}

uint32_t __not_in_flash_func(ntscv_guard_a)(void)
{
    return ntscv_dma_bufs.guard_a;
}

uint32_t __not_in_flash_func(ntscv_guard_b)(void)
{
    return ntscv_dma_bufs.guard_b;
}

/*---- 仕様の整合性をコンパイル時に確認 ----*/

#if NTSCV_SIG_PRESET == 0
static_assert(NTSCV_SYS_PLL_VCO_HZ == 0u,
              "S_D: システムクロックはset_sys_clock_khz(157500)で設定 (元ドライバと同一)");
#endif
#if NTSCV_SIG_PRESET == 0
static_assert((NTSCV_PWM_WRAP + 1) * NTSCV_SAMPLES_PER_LINE == 10010,
              "S_D: 1走査線 = 10010サイクル = 63.5556us (PWM 11サイクル×910サンプル)");
#else
static_assert((NTSCV_PWM_WRAP + 1) * NTSCV_SAMPLES_PER_LINE == 9999,
              "1走査線 = 9999サイクル = 63.4857us (PWM 11サイクル×909サンプル)");
#endif

#if NTSCV_FIELDS_PER_FRAME == 2
/* インターレース: フレームは奇数ライン (525) — 境界を跨ぐチャンク (524, 0) は
   compose_chunk内のライン折返しで処理する (mod LINESの算術が全ラインを自動追跡) */
static_assert(NTSCV_LINES_PER_FRAME % 2 == 1, "インターレースフレームは奇数ライン");
#else
/* プログレッシブ: フレームは偶数ライン (262) — チャンク列が割り切れる */
static_assert(NTSCV_LINES_PER_FRAME % 2 == 0, "プログレッシブフレームは偶数ライン");
#endif

/* フィールド周期 = (LINES/FIELDS) × ラインサイクル数 (S_D:10010、その他:9999)。 */
#define NTSCV_FIELD_CYCLES ((uint32_t)NTSCV_LINES_PER_FRAME * NTSCV_SAMPLES_PER_LINE \
                            * (NTSCV_PWM_WRAP + 1u) / NTSCV_FIELDS_PER_FRAME)
#if NTSCV_SIG_PRESET == 0
/* 標準NTSC 59.94005994Hz (157.5MHz、サブキャリア規格値も維持) */
static_assert(NTSCV_SYS_CLOCK_HZ * 1000ull / NTSCV_FIELD_CYCLES == 59940ull,
              "S_D: フィールドレートは標準NTSC 59.94006Hz");
#elif NTSCV_SIG_PRESET == 3
/* S_C: 60.006Hz (909サンプル/525ライン真インターレース) */
static_assert(NTSCV_SYS_CLOCK_HZ * 1000ull / NTSCV_FIELD_CYCLES == 60006ull,
              "S_C: フィールドレートは約60.006Hz");
#else
/* S_A/S_B: 60.1205Hz (909サンプル/262ラインプログレッシブ) */
static_assert(NTSCV_SYS_CLOCK_HZ * 1000ull / NTSCV_FIELD_CYCLES == 60120ull,
              "S_A/S_B: フィールドレートは約60.1205Hz");
#endif
static_assert(NTSCV_CHUNK_SAMPLES <= 0xffff, "DMA転送カウントは16bit範囲内であること");
