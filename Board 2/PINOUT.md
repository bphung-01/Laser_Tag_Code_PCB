# Board 2 Pinout

Pin plan for the **E155 FA23 Development Board v4** (UPduino FPGA + NUCLEO-L432KC MCU).
Board 1 and Board 2 use the same pins. The only differences between them are:

| | FPGA `MY_ID` (`FPGA2/ir_test_top.sv`) | MCU `PLAYER` (`MCU/config.h`) |
|---|---|---|
| Board 1 | `4'b1010` (player 1) | `1` |
| Board 2 | `4'b1100` (player 2) | `2` |

## FPGA (`FPGA2/ir_test_top.sv`)

| Signal | FPGA pin | Connects to | Notes |
|---|---|---|---|
| `fire_n` | P34 | SW0 push button | Active low. Press to fire |
| `reset_n` | P43 | SW1 push button | Active low. Hold to reset |
| `test_sw_n` | P32 | SW6 DIP, switch 1 | ON (low) = test mode, own shots count as hits |
| `ir_tx` | P13 | TN2106 gate (IR LED driver) | Moved from P20, which is now SPI CS |
| `ir_rx_n` | P19 | TSOP4838 OUT | |
| `hit_int` | P27 | SW7 switch 4 → MCU PA6 | 1 ms pulse per hit. Also lights D4 |
| `fire_int` | P18 | Jumper wire → MCU PB0 | High while a packet is sent (~19 ms) |
| `spi_cs_n` | P20 | SW7 switch 5 ← MCU | SPI chip select |
| `spi_mosi` | P10 | SW7 switch 6 ← MCU PB5 | |
| `spi_miso` | P12 | SW7 switch 7 → MCU PB4 | |
| `spi_sck` | P21 | SW7 switch 8 ← MCU PB3 | Also lights D5 |

- SW0, SW1 and SW6 connect to GND, so turn on the internal pull-ups for them.
- SW6 switch 3 (P31) is no longer used. The ID is fixed by `MY_ID`.
- P23 and P25 (SW7 switches 1-2) are not used by the FPGA.
- D6-D8 are not driven.

## SW7 (MCU ↔ FPGA bridges)

| SW7 | MCU | FPGA | Use | Switch |
|---|---|---|---|---|
| 1 | PA10 | P23 | USART1 RX (ESP8266) | ON or OFF (FPGA ignores P23) |
| 2 | PA9 | P25 | USART1 TX (ESP8266) | ON or OFF (FPGA ignores P25) |
| 3 | PA5 | P26 | DAC audio out | **OFF** |
| 4 | PA6 | P27 | HIT interrupt, FPGA → MCU (lights D4) | **ON** |
| 5-8 | — | P20, P10, P12, P21 | SPI (not used by the MCU right now) | **OFF** |

The MCU does not talk to the FPGA over SPI at the moment (`fpga.c` never sets
it up), so the FPGA stays armed (its reset value) and every SW0 press fires.

## MCU (NUCLEO-L432KC)

| MCU pin | Nucleo | Direction | Use | Code |
|---|---|---|---|---|
| PA6 | | ← FPGA P27 | HIT interrupt (EXTI6, rising edge), via SW7 switch 4 | `fpga.c` |
| PB0 | | ← FPGA P18 | FIRE interrupt (EXTI0, rising edge), **jumper wire** | `fpga.c` |
| PA11 | | → ESP | WiFi ESP click EN, held high | `fpga.c` |
| PA9 | | → ESP RX | USART1 TX (AF7), 125000 baud | `STM32L432KC_USART.c` |
| PA10 | | ← ESP TX | USART1 RX (AF7) | `STM32L432KC_USART.c` |
| PA5 | | → amp | DAC1_OUT2 audio (DAC channel 2) | `audio.c` |
| PA4 | | → amp | DAC1_OUT1 (alternative, `AUDIO_DAC_CHANNEL 1`) | `audio.c` |
| PA7 | | ← SW3 | Duel build: start a round. Scoreboard build: speaker test | `duel.h`, `main.c` |
| PB6 | D5 (J6 pin 17) | ↔ | BMI160 SCL (software I2C) | `imu.h` |
| PB7 | D4 (J6 pin 18) | ↔ | BMI160 SDA (software I2C) | `imu.h` |
| PA8 | D9 | ↔ | LCD SCL (software I2C) | `lcd.h` |
| PA12 | D2 | ↔ | LCD SDA (software I2C) | `lcd.h` |
| PB3 | | → FPGA P21 | SPI1 SCK (AF5) | `STM32L432KC_SPI.c` |
| PB4 | | ← FPGA P12 | SPI1 MISO (AF5) | `STM32L432KC_SPI.c` |
| PB5 | | → FPGA P10 | SPI1 MOSI (AF5) | `STM32L432KC_SPI.c` |
| PC14/PC15 | | | 32.768 kHz LSE crystal | `STM32L432KC_RCC.c` |

### ESP8266 / WiFi ESP click
- PA11 is also the mikroBUS socket's CS position, which on the WiFi ESP click
  is the ESP's **EN** pin. It must stay high, so it cannot be used for SPI CS.
  `fpgaInit()` drives it high first thing at startup.
- USART1 TX and RX cross over: MCU TX goes to ESP8266 RX.

### Audio (DAC + DMA)
- Channel 2 (default): PA5. SW7 switch 3 connects PA5 to FPGA P26, so keep it **OFF**.
- Channel 1: PA4. It shares a net with the SW2 push button, so don't press SW2 while using it.
- Signal path: PA5 → 10 µF series capacitor → volume pot → LM386 pin 3.
  PA5 idles at about 1.65 V and swings 0 to 3.3 V.

### BMI160 IMU (`imu.h`)
| BMI160 | Connect to |
|---|---|
| SCL | PB6 (J6 pin 17, Nucleo D5) |
| SDA | PB7 (J6 pin 18, Nucleo D4) |
| CS | 3.3 V (selects I2C at power-up) |
| SAO | GND (address 0x68; 3.3 V for 0x69) |
| 3V3 | 3.3 V (not 5 V) |
| GND | GND |
| INT1, INT2, OCS, SCX, SDX | not used |

- Nucleo solder bridges **SB16 (PB6-PA6)** and **SB18 (PB7-PA5)** must be
  removed, or these pins are shorted to HIT and the DAC audio.
- Add 4.7 kΩ pull-ups from SCL and SDA to 3.3 V if the breakout has none.
- PB6/PB7 are also the hardware I2C1 pins (AF4), if the software driver is ever replaced.
- PC15 (J6 pin 14) did not work: no device answered there.
- The IMU has its own bus, separate from the LCD's, because the LCD backpack
  pulls its lines up to 5 V, which the BMI160 can't take.

### LCD (16x2 HD44780 on a PCF8574 I2C backpack, `lcd.h`)
| Backpack | Nucleo |
|---|---|
| GND | GND |
| VCC | 5V (3.3 V gives a blank or faint screen) |
| SDA | PA12 (D2) |
| SCL | PA8 (D9) |

- The backpack has its own pull-ups to 5 V. PA8 and PA12 are 5 V tolerant and
  only ever pulled low (open drain), so no level shifter is needed.
- I2C is bit-banged because every hardware I2C pin pair is already in use
  (PA9/PA10 = USART1, PA7/PB4 = SW3 / SPI MISO, PB6/PB7 = IMU).
- If nothing answers, the driver also tries the pins with SDA and SCL swapped.
- PCF8574 outputs → LCD pins (standard backpack): P0 = RS, P1 = RW, P2 = EN,
  P3 = backlight, P4-P7 = D4-D7.

LCD fault beeps (LCD test, or after the startup beep when no LCD is found):

| Beeps | Meaning |
|---|---|
| 1 | Both lines pulled up but no device answered: check shared GND, VCC on 5 V |
| 2 | SDA (PA12) low: SDA wire missing or on the wrong pin |
| 3 | SCL (PA8) low: SCL wire missing or on the wrong pin |
| 4 | Both low: module not connected or unpowered |

## Wiring checklist

1. SW7 switches 1-2 either way, 3 **OFF**, 4 **ON**, 5-8 **OFF**.
2. Jumper wire from FPGA **P18** to MCU **PB0** (FIRE interrupt).
3. Remove Nucleo solder bridges **SB16** and **SB18**.
4. BMI160 on PB6/PB7 at 3.3 V; LCD backpack on PA8/PA12 at 5 V.
5. PA5 → 10 µF → volume pot → LM386 pin 3.
6. SW6 switch 1: OFF for normal play, ON for single-board test mode.
