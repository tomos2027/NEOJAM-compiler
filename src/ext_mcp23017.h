//MCP23017 (I2C 16bit I/Oエキスパンダ) — MCP.SETUP/DIR/OUT/IN/INIT
//I2C0 (GP4=SDA/GP5=SCL、起動時にi2c0_init()済み) を使用する。
//ENV.IN・EJ (OLED)・外部EEPROM・PCA9685とバスを共有する。
//
//  MCP.SETUP <address>{,<bank>}  I2Cアドレス 0x20-0x27、IOCON.BANK 0/1
//  MCP.DIR <port>,<direction>   port 0=A/1=B、bitごとに0=出力/1=入力
//  MCP.OUT <port>,<value>       OLATへ下位8bitを書込み
//  MCP.IN(<port>)               GPIOを読込み (0-255、I2C失敗時=-1)
//  MCP.INIT <register>,<value>  現在のBANK配置のレジスタへ直接書込み
//
//SETUP必須: 未実行でDIR/OUT/IN/INITを使うとIllegal argument。
//CLVではアドレスを0x20へ戻しSETUP必須状態にする。BANK設定はチップ側と
//同期を保つため保持する。SETUPおよびINITのI2C失敗時はSETUP未実行へ戻す。
//DIR/OUTの転送失敗は無視し、INは-1を返す。
#ifndef __EXT_MCP23017_H__
#define __EXT_MCP23017_H__
#include "all_includes.h"

//BANK=0のレジスタアドレス (ポートA/Bが交互に並ぶ配置)
#define MCP23017_IODIRA_0  0x00
#define MCP23017_IOCON_0   0x0A
#define MCP23017_IOCON2_0  0x0B
#define MCP23017_GPIOA_0   0x12
#define MCP23017_OLATA_0   0x14
//BANK=1のレジスタアドレス (ポートA/Bが別々の領域に並ぶ配置)
#define MCP23017_IODIRA_1  0x00
#define MCP23017_IOCON_1   0x05
#define MCP23017_IOCON2_1  0x15
#define MCP23017_GPIOA_1   0x09
#define MCP23017_OLATA_1   0x0A
#define MCP23017_IOCON_BANK 0x80

static int mcp_addr = 0x20;
static int mcp_bank = 0;
static int mcp_ready = 0;

//CLV/起動時のリセット。BANKは実チップの状態をMCUだけで0へ戻せないため保持する。
void mcp23017_reset(void) {
    mcp_addr = 0x20;
    mcp_ready = 0;
}

//0=成功、1=I2Cエラー
static int mcp_write_reg(int reg, int value) {
    uint8_t buf[2] = { (uint8_t)reg, (uint8_t)value };
    return i2c_write_timeout_us(i2c0, mcp_addr, buf, 2, false, TIMEOUT_US) == 2 ? 0 : 1;
}

//0=成功、1=I2Cエラー。レジスタポインタ設定後にrepeated STARTで読み出す。
static int mcp_read_reg(int reg, uint8_t *value) {
    uint8_t r = (uint8_t)reg;
    if (i2c_write_timeout_us(i2c0, mcp_addr, &r, 1, true, TIMEOUT_US) != 1) {
        return 1;
    }
    return i2c_read_timeout_us(i2c0, mcp_addr, value, 1, false, TIMEOUT_US) == 1 ? 0 : 1;
}

static int mcp_port_reg(int port, int reg_a_bank0, int reg_a_bank1) {
    return mcp_bank ? reg_a_bank1 + port * 0x10 : reg_a_bank0 + port;
}

//MCP.SETUP <address>{,<bank>} — アドレスとIOCON.BANKを設定
S_INLINE void command_mcp_setup() {
    int addr = token_expression();
    IJB_ERR_CHK();
    int bank = token_option1(0);
    IJB_ERR_CHK();
    if (addr < 0x20 || addr > 0x27 || bank < 0 || bank > 1) {
        command_error(ERR_ILLEGAL_ARGUMENT);
        return;
    }
    mcp_addr = addr;
    mcp_ready = 0;
    int reg = mcp_bank ? MCP23017_IOCON_1 : MCP23017_IOCON_0;
    if (mcp_write_reg(reg, bank ? MCP23017_IOCON_BANK : 0)) {
        return; //応答がない場合はSETUP未実行のまま
    }
    mcp_bank = bank;
    mcp_ready = 1;
}

//MCP.DIR <port>,<direction> — IODIRへ書込み (bit=0:出力、1:入力)
S_INLINE void command_mcp_dir() {
    int port = token_expression();
    IJB_ERR_CHK();
    if (token_getCode() != TOKEN_COMMA) {
        command_error(ERR_SYNTAX_ERROR);
        return;
    }
    int direction = token_expression();
    IJB_ERR_CHK();
    token_end();
    IJB_ERR_CHK();
    if (!mcp_ready || port < 0 || port > 1) {
        command_error(ERR_ILLEGAL_ARGUMENT);
        return;
    }
    int reg = mcp_port_reg(port, MCP23017_IODIRA_0, MCP23017_IODIRA_1);
    mcp_write_reg(reg, direction);
}

//MCP.OUT <port>,<value> — OLATへ下位8bitを書込み
S_INLINE void command_mcp_out() {
    int port = token_expression();
    IJB_ERR_CHK();
    if (token_getCode() != TOKEN_COMMA) {
        command_error(ERR_SYNTAX_ERROR);
        return;
    }
    int value = token_expression();
    IJB_ERR_CHK();
    token_end();
    IJB_ERR_CHK();
    if (!mcp_ready || port < 0 || port > 1) {
        command_error(ERR_ILLEGAL_ARGUMENT);
        return;
    }
    int reg = mcp_port_reg(port, MCP23017_OLATA_0, MCP23017_OLATA_1);
    mcp_write_reg(reg, value);
}

//MCP.IN(<port>) — GPIOの8bitを返す。I2Cエラー時は-1
S_INLINE int func_mcp_in() {
    int port = token_paren1();
    IJB_ERR_CHK1(0);
    if (!mcp_ready || port < 0 || port > 1) {
        command_error(ERR_ILLEGAL_ARGUMENT);
        return 0;
    }
    int reg = mcp_port_reg(port, MCP23017_GPIOA_0, MCP23017_GPIOA_1);
    uint8_t value = 0;
    if (mcp_read_reg(reg, &value)) {
        return -1;
    }
    return value;
}

//MCP.INIT <register>,<value> — 現在のBANK配置のレジスタへ直接書込み
//GPPU/IPOL等の設定に使用。IOCONを書き換えた場合はBANK状態も追跡する。
S_INLINE void command_mcp_init() {
    int reg = token_expression();
    IJB_ERR_CHK();
    if (token_getCode() != TOKEN_COMMA) {
        command_error(ERR_SYNTAX_ERROR);
        return;
    }
    int value = token_expression();
    IJB_ERR_CHK();
    token_end();
    IJB_ERR_CHK();
    int valid = mcp_bank ? ((reg >= 0 && reg <= 0x0A) || (reg >= 0x10 && reg <= 0x1A))
                         : (reg >= 0 && reg <= 0x15);
    if (!mcp_ready || !valid) {
        command_error(ERR_ILLEGAL_ARGUMENT);
        return;
    }
    int is_iocon = reg == (mcp_bank ? MCP23017_IOCON_1 : MCP23017_IOCON_0) ||
                   reg == (mcp_bank ? MCP23017_IOCON2_1 : MCP23017_IOCON2_0);
    if (mcp_write_reg(reg, value)) {
        mcp_ready = 0;
        return;
    }
    if (is_iocon) {
        mcp_bank = (value & MCP23017_IOCON_BANK) != 0;
    }
}

#endif // __EXT_MCP23017_H__
