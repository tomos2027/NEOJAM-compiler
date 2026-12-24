#ifndef __IO_H__
#define __IO_H__
#include "all_includes.h"

//Waveshare RP2040-Zero パッド割り当て
//側面エッジパッド: GP0-15 + GP26-28 (+電源/GND)
//裏面パッド: GP17-25 (本機では未使用)
//GP6/7/8/10/11はSDカード (SPI1) と共有 (SDON中はOUT/PWM/WS.LED/IR.IN/IR.OUTがブロックされる)
//GP16は基板内蔵WS2812 (LEDコマンド/起動・エラー診断用、NEOポート0でも使用可)
#define LED 2   // 側面パッド (OUT7/NEOポート8で使用、通常GPIO)
#define WS2812_PIN 15 // 側面パッド (NEOポート7の外部WS2812データ出力)
#define BTN 28  // 側面パッド (ADC2)  GNDとの間にボタンを接続 (内部プルアップ)
#define IN1 27  // 側面パッド (ADC1)
#define IN2 26  // 側面パッド (ADC0)
#define IN3 6   // 側面パッド (SD CSと共有)
#define IN4 7   // 側面パッド (SDカード検出と共有)
#define OUT1 8  // 側面パッド (SD MISOと共有)
#define OUT2 9  // 側面パッド
#define OUT3 10 // 側面パッド (SD CLKと共有)
#define OUT4 11 // 側面パッド (SD MOSIと共有)
#define OUT5 12 // 側面パッド (IchigoJam_PのGP22から変更: 裏面パッド不使用のため)
#define OUT6 13 // 側面パッド (IchigoJam_PのGP21から変更: 裏面パッド不使用のため)
#define SOUND 14 // 側面パッド (sound.hで定義、IchigoJam_PのGP20から変更)
//GP16: 基板内蔵WS2812 (起動・エラー診断用、LEDコマンド/NEOポート0でも制御)

// ext_ws.h で定義される内蔵WS2812制御関数 (all_includes.h の include 順のため前方宣言)
static void led_builtin_color(uint32_t grb);

#define IO_PIN_NUM 11

#define PLEN_MAX 2000
#define ANA_THRESHOLD (1024 / 4)

//ラズパイの動作クロックはNTSC駆動の157.5MHz
//PWMコマンド: PWM port,plen[,period]
//  period 省略/>=0 : 0.01msec単位 (1MHzカウンタ)。period=2000で20msec (50Hz、サーボ用)
//  period < 0      : 高速モード。plen/|period| は 1/48µs 単位。
//                    例: PWM 5,630,-1260 -> 48MHz/1260 ≈ 38kHz 50%デューティ
//OUT1-6のうち、OUT1/2・OUT3/4・OUT5/6はそれぞれ同じPWMスライスを共有し周期はペア共通
//https://rikei-tawamure.com/entry/2021/02/08/213335#PWM%E7%94%A8%E3%82%AB%E3%82%A6%E3%83%B3%E3%82%BF PWMの計算方法は左記参照
#define PWM_CLKDIV_MHZ() (clock_get_hz(clk_sys) / (1000.0f * 1000.0f))

//分周比を16分固定小数 (int+frac4) で設定する (浮動小数点演算を避ける)
static inline void pwm_set_clkdiv16(uint slice, uint32_t div16) {
    pwm_set_clkdiv_int_frac4(slice, div16 >> 4, div16 & 0xF);
}

//各PWMスライスが高速(48MHz)モードかを記憶する。クロック変更後(io_reconfig_pwm)の再設定用
static uint8 pwm_slice_fast_mode[8] = {0};

void sound_reconfig();//sound.hで定義 (io.hより後ろにincludeされるため前方宣言)
void led_builtin(bool on);//ext_ws.hで定義 (基板内蔵WS2812=GP16を起動/エラー表示に使う、LEDコマンドはGP2)

static uint8 in_pins[] = { IN1, IN2, IN3, IN4, OUT1, OUT2, OUT3, OUT4, BTN, OUT5, OUT6 };
static uint8 out_pins[] = { OUT1, OUT2, OUT3, OUT4, OUT5, OUT6, LED, IN1, IN2, IN3, IN4 };

void IJB_pwm(int port, int plen, int len) {
    if (!(1 <= port && port <= 6)) {
        return;
    }
    if (plen < 0) {
        plen = 0;
    }

    uint8 pin = out_pins[port - 1];
    if (sd_pin_reserved(pin)) {
        return;//SD動作中の共有ピンはPWM化禁止
    }
    gpio_set_function(pin, GPIO_FUNC_PWM);
    uint slice_num = pwm_gpio_to_slice_num(pin);

    uint16_t wrap;
    uint16_t level;

    if (len < 0) {
        // 高速モード: 数2/|数3| = 1/48µs 単位
        int period = -len;
        if (period < 2) period = 2;
        if (period > 65536) period = 65536;
        if (plen > period) plen = period; // level=wrap+1 で常時HIGH(100%)も許容
        wrap = (uint16_t)(period - 1);
        level = (uint16_t)plen;
        // 48MHz相当: sysclk×16/48e6 を切り捨てた16分固定小数 (従来と同じ値)
        pwm_set_clkdiv16(slice_num, clock_get_hz(clk_sys) / 3000000);
        pwm_slice_fast_mode[slice_num] = 1;
    } else {
        // 通常モード: 0.01msec 単位 (1MHz カウンタ)
        int period = len;
        if (period <= 0) period = 2000;   // 省略時/異常値は 20msec
        if (period > PLEN_MAX) period = PLEN_MAX;
        if (plen > PLEN_MAX) plen = PLEN_MAX;
        wrap = (uint16_t)(period * 10 - 1);
        int l = plen * 10;
        if (l > wrap + 1) l = wrap + 1;   // 100% デューティまで
        level = (uint16_t)l;
        // 1MHzカウンタ: sysclk/1e6 (=157.5 → 157+8/16、誤差なし)
        pwm_set_clkdiv16(slice_num, clock_get_hz(clk_sys) / 62500);
        pwm_slice_fast_mode[slice_num] = 0;
    }

    pwm_set_wrap(slice_num, wrap);
    pwm_set_gpio_level(pin, level);
    pwm_set_enabled(slice_num, true);
}

//クロックを変更したときに、PWM出力中のOUTポートとサウンドの分周比を再設定する
void io_reconfig_pwm() {
    uint32_t sys_hz = clock_get_hz(clk_sys);
    uint32_t div_slow = sys_hz / 62500;   // 1MHzカウンタ
    uint32_t div_fast = sys_hz / 3000000; // 48MHz相当 (従来どおり切り捨て)
    for (int i = 0; i < 6; i++) {//OUT1-6
        uint slice = pwm_gpio_to_slice_num(out_pins[i]);
        pwm_set_clkdiv16(slice, pwm_slice_fast_mode[slice] ? div_fast : div_slow);
    }
    sound_reconfig();
}

bool is_adc_pin(uint pin) {
    return 26 <= pin && pin <= 28;//BTN || IN1 || IN2
}

//電圧を0-1023の範囲で返す
int get_adc_volt(uint pin) {
    adc_select_input(pin - 26);
    return adc_read() >> 2;//12ビットから10ビットに
}

bool is_adc_high(uint pin) {
    return get_adc_volt(pin) > ANA_THRESHOLD;
}

/*プルの指定
IN プルアップ(デフォルト)　フロートにも変更可能
OUT 指定しない
ANA 指定しない
*/

void io_init() {
    adc_init();
    for (int i = 0; i < 4; i++) {
        uint8 pin = in_pins[i];
        if (sd_pin_reserved(pin)) {
            continue;//SD動作中の共有ピン (IN3/IN4) はスキップ
        }
        gpio_init(pin);
        gpio_pull_up(pin);
    }
    for (int i = 1; i <= 6; i++) {
        IJB_out(i, 0);//IJB_out内でsd_pin_reservedチェック
    }
    //LED (GP2) は通常GPIO出力として初期化 (LOW=消灯)
    gpio_init(LED);
    gpio_set_dir(LED, GPIO_OUT);
    gpio_put(LED, 0);
    gpio_init(BTN);
    gpio_pull_up(BTN);
}

//keycodeが0でないキーは全て反応する
int IJB_btn(int n) {
    if (n < 0) {
        int res = 0;
        for (uint8_t i = 0; i < 6; i++) {
            uint8_t keycode = prev_report.keycode[i];
            uint8_t ascii = keycode < 128 ? keycode2ascii[keycode][0] : 0;
            switch (ascii) {
            case LEFT:
                res |= 1 << 0;
                break;
            case RIGHT:
                res |= 1 << 1;
                break;
            case UP:
                res |= 1 << 2;
                break;
            case DOWN:
                res |= 1 << 3;
                break;
            case ' ':
                res |= 1 << 4;
                break;
            case 'x'://keycode2ascii[][0]は小文字を取得する
                res |= 1 << 5;
                break;
            }
        }
        return res;
    } else if (n == 0) {
        return !is_adc_high(BTN);
    } else {
        for (uint8_t i = 0; i < 6; i++) {
            uint8_t keycode = prev_report.keycode[i];
            if (0 < keycode && keycode < 128) {
                if (n == keycode2ascii[keycode][0] || n == keycode2ascii[keycode][1]) {
                    return true;
                }
            }
        }
        return false;
    }
}

int IJB_in() {
    int res = 0;
    for (int i = 0; i < IO_PIN_NUM; i++) {
        int pin = in_pins[i];
        if (sd_pin_reserved(pin) || pin == SD_DETECT_PIN) {
            continue;//SD動作中の共有ピンは読まない (意味のない値を返さない)
        }
        bool bit = gpio_get(pin);
        res |= bit << i;
    }
    return res;
}

void IJB_out(int port, int st) {
    if (!(0 <= port && port <= IO_PIN_NUM)) {
        return;
    }
    if (port == 0) {
        for (int i = 0; i < IO_PIN_NUM; i++) {
            if (sd_pin_reserved(out_pins[i])) {
                continue;//SD動作中の共有ピンはブロック
            }
            gpio_put(out_pins[i], st & (1 << i));
        }
    } else {
        uint8 pin = out_pins[port - 1];
        if (sd_pin_reserved(pin)) {
            return;//SD動作中の共有ピン (OUT1/3/4) はブロック
        }
        gpio_init(pin);
        if (st >= 0) {//OUT
            gpio_set_dir(pin, GPIO_OUT);
            gpio_put(pin, st);
        } else if (st == -1) {//IN(フロート)
            gpio_disable_pulls(pin);
        } else if (st == -2) {//IN(プルアップ)
            gpio_pull_up(pin);
        }
    }
}

INLINE void IJB_led(int st) {
    // LED 1: 内蔵WS2812 (GP16) を光度半分の赤色で点灯、LED 0: 消灯
    led_builtin_color(st ? 0x002000u : 0x000000u);
}

INLINE int IJB_ana(int n) {
    if ((0 <= n && n <= 2) || n == 9) {
        if (n == 0) {
            n = 9;
        }
        int pin = in_pins[n - 1];
        bool is_pull_up = gpio_is_pulled_up(pin);
        adc_gpio_init(pin);
        int volt = get_adc_volt(pin);
        is_pull_up ? gpio_pull_up(pin) : gpio_pull_down(pin);
        return volt;
    }
    return 0;
}

//HC-SR04超音波距離センサ: DISTANCE(trig_out, echo_in) — io.h実装 (basic.hから前方宣言)
//TRIG (OUTポート) へ10µs以上のHIGHパルスを送り、ECHO (INポート) のHIGHパルス幅から
//距離を算出する (音速340m/s往復で58µs/cm)。
//戻り値: 距離cm (整数、四捨五入)。応答なし/範囲外=-1。SDON中の共有ピン=-1。
//ポート範囲外=Illegal argumentエラー+0。
//測定中は映像DMA以外の割込みを停止する (SAVEと同じ方式)。全割込みを止めると
//DMA再armが止まりリングが直近チャンクをリピートして映像の垂直同期が乱れるため、
//映像DMA割込み (DMA_IRQ_1) は動作継続させる。測定誤差は映像ハンドラ実行時間分
//(最悪+約1cm) に収まる。
//ECHO幅は「最初に反射が戻るまでの時間」のため個々の測定値は真の距離以下にしか
//ならない (弱エコー/送信バースト干渉/極接近時の反射打ち消しで短く出る)。
//このため10ms間隔で3回測定し最大値を採用して断続的な短読みを補正する
//(最大値も100µs≒1.7cm未満なら-1=範囲外)。タイムアウトは幅0として扱い残りで補正
int IJB_distance(int trig_port, int echo_port) {
    if (!(1 <= trig_port && trig_port <= IO_PIN_NUM) || !(1 <= echo_port && echo_port <= IO_PIN_NUM)) {
        command_error(ERR_ILLEGAL_ARGUMENT);
        return 0;
    }
    uint8 trig = out_pins[trig_port - 1];
    uint8 echo = in_pins[echo_port - 1];
    if (sd_pin_reserved(trig) || sd_pin_reserved(echo)) {
        return -1;//SD動作中の共有ピン (OUT1/3/4、IN3/4) は測定しない
    }
    gpio_init(trig);
    gpio_set_dir(trig, GPIO_OUT);
    gpio_put(trig, 0);
    gpio_init(echo);
    gpio_set_dir(echo, GPIO_IN);
    gpio_pull_down(echo);
    busy_wait_us(60);//センサ安定待ち
    //映像DMA (DMA_IRQ_1) 以外の割込みを停止 (SAVEと同じNVICマスク方式)
    uint32_t nvic_state = nvic_hw->iser;
    nvic_hw->icer = ~(1u << DMA_IRQ_1);
    uint32_t max_us = 0;
    for (int attempt = 0; attempt < 3; attempt++) {
        if (attempt) {
            busy_wait_us(10000);//測定間隔
        }
        gpio_put(trig, 1);
        busy_wait_us(12);//TRIG: 10µs以上のHIGHパルス
        gpio_put(trig, 0);
        uint32_t us = 0;
        //ECHOの立ち上がり待ち (タイムアウト20ms: 障害物なし/配線不良)
        uint64_t t0 = time_us_64();
        uint8_t ok = 0;
        while (!gpio_get(echo)) {
            if (time_us_64() - t0 > 20000ull) {
                break;//応答なし (このサンプルは幅0)
            }
        }
        if (gpio_get(echo)) {
            //ECHOの立ち下がり待ち (パルス幅=距離に比例。タイムアウト25ms≒430cm)
            t0 = time_us_64();
            ok = 1;
            while (gpio_get(echo)) {
                if (time_us_64() - t0 > 25000ull) {
                    ok = 0;
                    break;
                }
            }
            if (ok) {
                us = (uint32_t)(time_us_64() - t0);
            }
        }
        if (us > max_us) {
            max_us = us;
        }
    }
    nvic_hw->iser = nvic_state;
    if (max_us < 100) {//有効なパルスなし (2cm≒116µs未満は反射打ち消し/範囲外)
        return -1;
    }
    return (int)((max_us + 29) / 58);//58µs/cm (四捨五入)
}

INLINE void IJB_clo() {
    io_init();
}

void IJB_dac(int port, int val) {
    //何もしない
}

//BASICのINポート番号→GPIO番号 (4K版、IR.INコマンド用、GivetakeJam_P準拠)
static int ir_port_to_gpio(int port) {
	switch (port) {
		case 1: return IN1;
		case 2: return IN2;
		case 3: return sd_pin_reserved(IN3) ? -1 : IN3;//SD動作中は使用不可
		case 4: return sd_pin_reserved(IN4) ? -1 : IN4;//SD動作中は使用不可
	}
	return -1;
}

//===== NEC赤外線送信 (IR.OUTコマンド用) =====
//38kHzキャリアはPWM高速モードで生成 (PWM port,630,-1260と同一)。
//キャリアON/OFFはコンペアレベル (630=50% ON、0=常LOW) でゲートする。
//PWMはハード自律で動作するため、割り込みを止める必要はなくNTSC表示に影響しない。
#define IR_TX_CARRIER_LEVEL 630 // wrap=1259の50%デューティ
#define IR_TX_CARRIER_WRAP  1259
#define IR_TX_LEADER_ON_US  9000
#define IR_TX_LEADER_OFF_US 4500
#define IR_TX_BIT_ON_US     560
#define IR_TX_BIT0_OFF_US   560
#define IR_TX_BIT1_OFF_US   1690
#define IR_TX_TRAILER_US    560
#define IR_TX_FRAME_GAP_US  40000 // 連送間隔の目安 (全体で約108ms周期になるよう残りは待つ)

//戻り値: 0=成功 -1=ポート不正/SD使用中
static int ir_nec_tx(int port, uint32_t frame /*LSBファースト: addr,~addr,cmd,~cmd*/, int repeat) {
	if (!(1 <= port && port <= 6)) {
		return -1;
	}
	uint8_t pin = out_pins[port - 1];
	if (sd_pin_reserved(pin)) {
		return -1;//SD動作中の共有ピンは出力禁止
	}
	gpio_set_drive_strength(pin, GPIO_DRIVE_STRENGTH_12MA);
	if (repeat < 1) {
		repeat = 1;
	}
	//キャリア設定 (PWM高速モードと同一: 38kHz 50%、ON/OFFはレベルで制御)
	gpio_set_function(pin, GPIO_FUNC_PWM);
	uint slice_num = pwm_gpio_to_slice_num(pin);
	pwm_set_clkdiv16(slice_num, clock_get_hz(clk_sys) / 3000000);
	pwm_set_wrap(slice_num, IR_TX_CARRIER_WRAP);
	pwm_set_gpio_level(pin, 0);       // 最初はLOW (IR LED OFF)
	pwm_set_enabled(slice_num, true); // キャリアを常時稼働させておく
	pwm_slice_fast_mode[slice_num] = 1;

	for (int f = 0; f < repeat; f++) {
		if (f && stopExecute()) {
			break;//連送中のESC中断
		}
		if (f) {
			sleep_us(IR_TX_FRAME_GAP_US);
		}
		//リーダー: ON 9ms → OFF 4.5ms
		pwm_set_gpio_level(pin, IR_TX_CARRIER_LEVEL);
		sleep_us(IR_TX_LEADER_ON_US);
		pwm_set_gpio_level(pin, 0);
		sleep_us(IR_TX_LEADER_OFF_US);
		//データ32ビット (LSBファースト)
		for (int i = 0; i < 32; i++) {
			pwm_set_gpio_level(pin, IR_TX_CARRIER_LEVEL);
			sleep_us(IR_TX_BIT_ON_US);
			pwm_set_gpio_level(pin, 0);
			sleep_us(((frame >> i) & 1) ? IR_TX_BIT1_OFF_US : IR_TX_BIT0_OFF_US);
		}
		//トレーラー: ON 560µs
		pwm_set_gpio_level(pin, IR_TX_CARRIER_LEVEL);
		sleep_us(IR_TX_TRAILER_US);
		pwm_set_gpio_level(pin, 0);
	}
	return 0;
}

#endif
