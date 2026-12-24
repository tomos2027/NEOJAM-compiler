# IchigoJam RP2040Zero

[English](README.md) | [日本語](README_JA.md) | [マニュアル (Manual)](MANUAL_JA.md)

A port of IchigoJam BASIC 1.6.1 (4K version) for the **Waveshare RP2040-Zero** board, with **NTSC composite video output only**.

- Video: NTSC composite (GP3 + 75Ω + 560pF external circuit)
- Keyboard: USB keyboard on the Type-C port (native USB host)
- **Multi-voice PLAY (up to 3 voices)** via AY-3-8910 (MSX-compatible) PSG emulation, with per-voice `V0-15` volume and `SOUND reg,val` register access (single-voice BEEP/PLAY stays clean hardware PWM)
- **NTSC color text (test/development)**: `VIDEO 9` (32×24) / `VIDEO 10` (42×27) color modes with phyllosoma original 16-color `COLOR f[,b[,c]]` / `COL f[,b[,c]]`, `ATTR x,y,a`, `PAL n,v` / `PAL n,r,g,b` / `PAL(n)` / `PAL RESET`. Display quality is still being tuned.
- SD card: [GivetakeJam_P](https://github.com/Canon-boy4/ichigojam-firm/tree/rp2350-16130) shared-pin design (GP6/7/8/10/11)
- **WS2812**: standard IchigoJam `WS.LED n[,repeat]` (OUT1/GP8 fixed) with GRB data in array `[0]` onward (3 elements per LED)
- **NEO.* / NEOSCROLL.***: Annex WiFi-compatible NeoPixel commands — `NEO.PIXEL`/`NEO.STRIP`/`NEO.ROTATE*` with RGB555 packed colors and color functions (`NEO.RGB()` etc.), `NEO.BRIGHTNESS n` (0-255), plus text rendering and scrolling on 8x8 dot-matrix panels (`NEOSCROLL.SETUP`/`PRINT`/`SCROLL`)
- **`PCA9685.*`**: I2C 16-channel PWM driver (PCA9685) control — 16 servos or 16-channel LED dimming (`PCA9685.SETUP`/`SETFREQ`/`PWM`, see docs/PCA9685_JA.md)
- **`HC595.*`**: 74HC595 shift register control — add 8/16 outputs with 3 signal wires (`HC595.SETUP`/`OUT`/`PIN`/`CLEAR`, see docs/HC595_JA.md)
- **`MCP.*`**: MCP23017 I2C 16-bit I/O expander control — Port A/B direction, output, input, and direct register access (`MCP.SETUP`/`DIR`/`OUT`/`IN()`/`INIT`, see docs/MCP23017_JA.md)
- **`LED 1`/`LED 0` controls the onboard WS2812 (GP16)** — 1 = half-brightness red, 0 = off. GP16 is also used for boot blink and error diagnostics. External strips can use standard `WS.LED` on OUT1/GP8 or `NEO.SETUP` on its selectable ports
- **No back-pad pins (GP17-25) are used** — all functions on side edge pads

## Supported board
- [Waveshare RP2040-Zero](https://www.waveshare.com/rp2040-zero.htm) (RP2040, 2MB flash, Type-C, onboard WS2812)

## Quick start
1. Build or obtain `IchigoJam_RP2040Zero.uf2`
2. Hold **BOOT**, press and release **RESET** → the board enumerates as a `RPI-RP2` drive
3. Drag & drop the UF2 file
4. Connect NTSC video output (GP3 + 75Ω + 560pF) to a TV, USB keyboard to Type-C

## Pin assignment (all side edge pads, GP17-25 unused)

| Function | GP | SD shared | Notes |
|---|---|---|---|
| **NTSC video** | **GP3** | | 75Ω+560pF → video in |
| **SD CS** | **GP6** | **IN3** | SD card DAT3/CS |
| **SD detect** | **GP7** | **IN4** | Card detect (CD→LOW=present) |
| **SD MISO** | **GP8** | **OUT1** | SD card DAT0; standard `WS.LED n[,repeat]` when SDOFF |
| OUT2 | GP9 | | |
| **SD CLK** | **GP10** | **OUT3** | SD card CLK |
| **SD MOSI** | **GP11** | **OUT4** | SD card CMD |
| **OUT5** | **GP12** | | (changed from GP22) |
| **OUT6** | **GP13** | | (changed from GP21) |
| **SOUND** | **GP14** | | BEEP/PLAY/SOUND (changed from GP20) |
| **LED** | **GP16** | onboard | `LED 1`/`LED 0` — half-brightness red on/off for onboard WS2812 |
| **OUT7 / NEO port 8** | **GP2** | side pad | `OUT 7,n`, `NEO.SETUP 8,...` (WS2812) |
| **NEO port 7** | **GP15** | side pad | external WS2812 data out (`NEO.SETUP 7,...`) |
| (onboard WS2812) | GP16 | onboard | boot 1 green blink, `LED`, NEO port 0, red fast blink on error |
| **IN2** | GP26 | | **ADC0** analog |
| **IN1** | GP27 | | **ADC1** analog |
| **BTN** | GP28 | | **ADC2** |
| I2C0 SDA/SCL | GP4/5 | | external EEPROM, ENV.IN, EJ OLED, PCA9685, MCP23017 |
| UART TX/RX | GP0/1 | | 115200bps |

> **WS2812 note**: standard `WS.LED n[,repeat]` outputs on **OUT1/GP8** and is blocked while SDON. For other outputs, use `NEO.SETUP` (port 0=GP16, 7=GP15, 8=GP2). A 5V WS2812 strip requires a level shifter (e.g. 74AHCT125) and a common GND with a separate 5V supply. `WS.LED` data order is **GRB** in array `[0]` onward.
>
> Quick test (1 LED, red, OUT1/GP8): `CLV:LET[0],0,40,0:WS.LED 1`

## Building

> **Step-by-step beginner guide: [docs/BUILD_JA.md](docs/BUILD_JA.md)** (Japanese — required tools, dependency setup, flashing, troubleshooting)
> **Docker-based build: [docs/BUILD_DOCKER_JA.md](docs/BUILD_DOCKER_JA.md)** (Japanese — no compiler installation needed, includes `Dockerfile` and build scripts)

```sh
git clone https://github.com/tomos2027/IchigoJam-RP2040Zero.git
cd IchigoJam-RP2040Zero
# Obtain pico-sdk (2.3.1) and pico-extras, apply the TinyUSB patch (see README_JA.md)
cmake -B build
cmake --build build
```

## License
- Copyright 2014-2026 the IchigoJam authors. All rights reserved. MIT license. https://ichigojam.net/license
- SD card driver based on Canon-boy4's GivetakeJam_P (rp2350-16130, MIT license)
- NTSC output (`src/video/ntscv`) is an **original clean-room implementation (MIT, commercial use OK)**, written from the public NTSC (SMPTE 170M) standard and the pico-sdk only. Credits: PWM+DMA composite generation idea by @lovyan03; functional reference (no code reuse) is KenKen's `rp2040_pwm_ntsc_textgraph`. See `docs/ntsc_video_spec.md` and the legacy API shim `src/ntsc/ntsc_compat.h`

## Trademark
- IchigoJam is a registered trademark of jig.jp co., ltd.
- Raspberry Pi is a registered trademark of the Raspberry Pi Foundation
