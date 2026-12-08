# MCU

MCU firmware, Wi-Fi communication, and scoreboard code.

## Pin plan (E155 dev board)

SW7 connects MCU pins to FPGA pins:

| SW7 | MCU | FPGA | Use | Switch |
|---|---|---|---|---|
| 1 | PA10 | P23 | USART1 RX (ESP8266) | ON or OFF (FPGA ignores P23) |
| 2 | PA9 | P25 | USART1 TX (ESP8266) | ON or OFF (FPGA ignores P25) |
| 3 | PA5 | P26 | DAC audio out | **OFF** |
| 4 | PA6 | P27 | HIT interrupt, FPGA → MCU (lights D4) | **ON** |
| 5 | PA11 | P20 | not used (PA11 = WiFi ESP click EN, see below) | **OFF** |
| 6 | PB5 | P10 | SPI MOSI | **ON** |
| 7 | PB4 | P12 | SPI MISO | **ON** |
| 8 | PB3 | P21 | SPI SCK (lights LD3/D5) | **ON** |

Other pins:
- **Jumper wire MCU PB1 (Nucleo D6) → FPGA P20**: SPI CS. It used to be PA11
  through SW7 switch 5, but on the E155 board PA11 also goes to the mikroBUS
  socket's CS position, which on the WiFi ESP click is the ESP's **EN** pin:
  every SPI transfer switched the ESP off. PA11 is now held high (ESP on).
- **Jumper wire FPGA P18 → MCU PB0**: FIRE interrupt (one rising edge per shot).
- FPGA **P13**: IR LED driver (TN2106 gate). It moved from P20, which is now CS.
- FPGA P19: TSOP4838 output.
- MCU PA7: SW3, plays the hit sound (speaker test).
- MCU PB6 and PB7: IMU I2C. Nucleo solder bridges SB16 (PB6-PA6) and SB18
  (PB7-PA5) must be removed.
- USART1 (PA9 TX, PA10 RX) runs at 125000 baud to the ESP8266. TX and RX cross
  over: MCU TX goes to ESP8266 RX.
- BMI160 IMU on software I2C (`imu.c`): **PB6 = SCL** (J6 pin 17, Nucleo D5),
  **PB7 = SDA** (J6 pin 18, Nucleo D4). Tie BMI160 CSB to 3.3 V (selects I2C) and SDO
  to GND (address 0x68). Power it from 3.3 V, not 5 V. Add 4.7 kΩ pull-ups
  to 3.3 V on SCL and SDA if the breakout has none.

## Build settings (`config.h`)

| `STANDALONE_TEST` | `DUEL_LINKED` | Build |
|---|---|---|
| 1 | 1 | Two-board cowboy duel over Wi-Fi (default) |
| 1 | 0 | Single-board test duel |
| 0 | – | Scoreboard game |

The MCU code is the same for Board 1 and Board 2 except `PLAYER` in
`config.h` (1 or 2), which must match the FPGA's `MY_ID`.

## Two-board cowboy duel (`DUEL_LINKED 1`)

Both boards' ESP clicks run `ESP8266/lasertag_link` (Board 1's as host). See
`ESP8266/README.md` for flashing them and for how to play: join the
**LaserTagDuel** Wi-Fi on a phone, open http://192.168.4.1 and press
**Start duel**. **SW6 test mode OFF** on both boards.

- Both boards play the intro and DRAW together. The board that started the
  round sends START; the other answers ACK, and the round trip time moves
  the leader's DRAW so the two line up.
- You lose if you get hit, misfire (fire or swing big before DRAW, aim too
  high/low at the shot) or don't fire within 5 s. Your board tells the other
  one, which shows YOU WIN. Both lost, or both missed: NO WINNER.
- Sounds at the end of a round: the winner hears "you win" (after their
  "pew", or right away, cutting the intro, if the other board misfired before
  DRAW). The loser hears the hit sound or the misfire buzz, then "you lose".
- One shot each per round.
- The clock is locked to the Nucleo's 32.768 kHz crystal
  (`STM32L432KC_RCC.c`), so both boards count the random wait the same.
  The debug output at startup says whether the crystal started.
- Messages between the boards are `#LT:` lines on the ESP serial link
  (`web.c`); the list is at the top of the two-board code in `duel.c`.

## Single-board test duel (`DUEL_LINKED 0`)

Single-board test of the duel. Turn **SW6 switch 1 ON** (FPGA test mode) so
your own shot counts as a hit, and aim the IR LED at the TSOP4838 or bounce
it off a wall.

1. Press **SW3**. The intro plays.
2. Keep the gun holstered. After a random 2-5 s, "DRAW!" plays.
3. Draw and fire with **SW0**.

A **misfire** (a buzz, and the round ends) is any of:
- firing before DRAW;
- before DRAW, the gun swinging more than **70°** within **0.5 s** (any
  direction). Shifting around in the holster (measured up to about 50°) is
  fine;
- at the shot, the barrel pointing more than **15°** above or below level.

The limits are `DUEL_SWING_DEG`, `DUEL_AIM_MIN_DEG` and `DUEL_AIM_MAX_DEG`
in `duel.h`, and `IMU_SWING_WINDOW_MS` in `imu.h`. Every round prints the
biggest swing it saw before DRAW, to help pick the swing limit.

Elevation needs to know which breakout axis points down the barrel:
`IMU_BARREL_AXIS` and `IMU_BARREL_SIGN` in `imu.h`. The current gun has the
board on its left side with X up and the Y arrow pointing back at the
shooter, so the setting is −Y.

Results print over the debug probe with ITM, no UART needed (`_write` in
`main.c`, from the E155 tutorial
[Using printf for MCU debugging](https://hmc-e155.github.io/tutorials/tutorial-posts/printf-no-uart/)).
They only show up while running in debug mode:
```
Round 1: DRAW -> shot 412 ms, DRAW -> hit 427 ms
  Aim: elevation +3.5 deg (allowed -15 to 15), turned +24.0 deg since DRAW
  Biggest swing before DRAW: 12.3 deg in 500 ms (misfire above 70)
```
Elevation comes from gravity (accelerometer), so a fast draw that is still
moving when it fires can read a few degrees off. "Turned" is rotation about
the vertical since DRAW (gyro), whatever way the board is mounted. The hit
arrives about 14 ms after the shot, because that is how long one IR packet
takes.

At startup a short beep means the IMU was found; a long beep means it was
not (no swing or aim misfires, no angles).

## Motion lock (`imu.c`, `STANDALONE_TEST 0`)

In the scoreboard build the blaster is disarmed while the gun rotates
about a watched axis faster than 60 °/s, and re-armed once it stays under
30 °/s for 150 ms. `fpga.c` combines this lock with the game's own
arm/disarm, so neither overrides the other.

## Scoreboard page (`web.c`, `game.c`)

The ESP8266 keeps the E155 course web server firmware. The MCU sends it the
scoreboard page and answers the page's requests.

1. Power the board, join the `Lab6ESP_xx` Wi-Fi network on a laptop.
2. Open `http://192.168.4.1/` (http, not https). The page takes a second or two
   to load.
3. Enter the player names and press **Start game**. After a 3 second countdown
   the game is live: the blaster is armed and each hit costs one of 3 lives.
4. **Reset** puts the board back to idle with full lives.

The blaster is disarmed and hits are ignored unless a game is live, so with
this firmware there is no shot or hit sound until a game is started from the
page. (SW3 still plays the hit sound as a speaker test.)

How it talks to the ESP8266:
- For each browser request the ESP8266 sends one line, `/REQ:<path>`.
  `/start` arrives as `/REQ:start`, the home page as `/REQ:`.
- The MCU replies and the ESP8266 forwards the reply once it sees `</html>`.
- `/state`, `/start` and `/reset` get a short status reply,
  `<!DOCTYPE html><html>LT,<phase>,<lives>,<hits>,<player>,<ms></html>`
  (phase: 0 idle, 1 countdown, 2 live, 3 over). Anything else gets the page.
- The ESP8266 never speaks first, so the page asks for `/state` twice a second.
  A hit shows on the page within about half a second.

This is a one-board demo: the page shows both players, but only this board's
player loses lives. Which player the board is comes from `PLAYER` in
`config.h`, which must match the FPGA's `MY_ID` in `FPGA2/ir_test_top.sv`
(1010 = player 1, 1100 = player 2).

### Editing the page

The page is `../Web/scoreboard.html`. The MCU sends the copy stored in
`webpage.h`, so regenerate that after every edit:
```
python tools/make_webpage.py
```
It strips comments and spacing, and minifies the script if
[bun](https://bun.sh) is installed.

To try the page without the board:
```
python tools/mock_board.py
```
then open `http://127.0.0.1:8155/`. Press Enter in the terminal to fake a hit.
Opening `scoreboard.html` directly as a file runs it as a stand-alone demo.

## FPGA → MCU events (`fpga.c`)

Two interrupt lines, one per event.
- **FIRE (P18 → PB0, jumper wire):** a rising edge means this unit just fired,
  so the MCU plays the pew.
- **HIT (P27 → PA6, SW7 switch 4):** a 1 ms pulse per hit, so the MCU plays the
  hit sound.

The FPGA decides what counts as a hit: only the other player's shots. Turn
**SW6 switch 1 (P32)** ON for test mode, where your own shots count too, so one
board can test hits.

The SPI link (`STM32L432KC_SPI.c`, `FPGA2/mcu_spi.sv`) is used by `game.c` to
arm and disarm the blaster and to read which player this board is. SPI mode 0
at 1.25 MHz: `0x00` reads the status byte, `0x01 <ctrl>` writes the control
register (bit 0 = armed, which is 1 after an FPGA reset).

## Sounds (DAC + DMA)

`main.c` plays `shot_sound` when this unit fires and `hit_sound` when it's hit.

How it works: TIM6 overflows at 8 kHz and triggers DAC channel 2. Each trigger,
DMA1 channel 4 moves the next byte into `DAC1->DHR8R2`. The CPU only starts the
sound, and gets one interrupt when it ends (`audio.c`).

PA5 idles at about 1.65 V and swings 0 to 3.3 V. Put a capacitor (about 10 µF) in
series and a volume pot or divider in front of the LM386 input. The LM386 only
needs a few hundred mV.

### Making sounds in Audacity

1. Set the project rate (bottom left) to **8000 Hz** and make the track mono.
2. File > Export Audio > WAV, Encoding: **Unsigned 8-bit PCM**.
3. Convert it:
   ```
   python tools/wav_to_c.py sounds/hit.wav --name hit_sound -o hit_sound.h
   ```

`shot_sound.h` comes from a voice recording. Silence is trimmed, the volume is
normalized, and the 48 kHz file is resampled to 8 kHz automatically:
```
python tools/wav_to_c.py "../Wave Files/Pew_Joaquin.wav" --name shot_sound -o shot_sound.h
```

The draw sound comes from the WAV in the repository root, and the intro,
win and lose sounds from the distorted recordings in `Wave Files/`:
```
python tools/wav_to_c.py ../../draw.wav --name draw_sound -o draw_sound.h
python tools/wav_to_c.py "../../Wave Files/untitled_distorted.wav" --name intro_sound -o intro_sound.h
python tools/wav_to_c.py "../../Wave Files/youwin_distorted.wav"   --name win_sound   -o win_sound.h
python tools/wav_to_c.py "../../Wave Files/youlose_distorted.wav"  --name lose_sound  -o lose_sound.h
```
Silence trimming cut them to 0.40 s, 2.29 s, 2.70 s and 3.66 s. A sound can be at most
65535 samples (8.1 s), the DMA transfer limit.

Right now `hit_sound.h` comes from a synthesized stand-in,
`sounds/hit_sound.wav`, which is in the same format Audacity exports:
```
python tools/wav_to_c.py --synth-hit  sounds/hit_sound.wav  --name hit_sound  -o hit_sound.h
```
(The old synthesized shot sound is still in `sounds/shot_sound.wav` if needed.)
