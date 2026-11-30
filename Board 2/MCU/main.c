// main.c
// Laser tag MCU. config.h picks the build:
//
//   STANDALONE_TEST 1: cowboy duel (duel.c).
//     DUEL_LINKED 1: two boards over Wi-Fi. The phone page (LaserTagDuel
//       Wi-Fi, http://192.168.4.1) or SW3 starts a round on both boards;
//       both play the "wahwah" intro, a shared random wait, then "DRAW!".
//       Each LCD shows YOU WIN / YOU LOSE. Both ESP clicks run
//       ESP8266/lasertag_link; SW6 test mode OFF.
//     DUEL_LINKED 0: single-board test. SW3 starts a round; your shot hits
//       your own receiver (SW6 switch 1 ON).
//     Firing or moving before DRAW is a misfire. Results and times are also
//     printed over the debug probe (ITM printf, see _write below).
//
//   STANDALONE_TEST 0: the scoreboard game (game.c) served through the
//     ESP8266 (web.c). The blaster is disarmed until a game is live, and
//     also while the gun rotates (IMU motion lock).
//
// Pin plan (E155 FA23 Development Board v4, SW7 = MCU <-> FPGA bridges):
//   SW7 1  PA10 <-> P23   USART1 RX  (ESP8266)         ON or OFF (FPGA ignores P23)
//   SW7 2  PA9  <-> P25   USART1 TX  (ESP8266)         ON or OFF (FPGA ignores P25)
//   SW7 3  PA5  <-> P26   DAC audio out                OFF
//   SW7 4  PA6  <-  P27   HIT interrupt (lights D4)    ON
//   SW7 5  PA11 <-> P20   (not used)                   OFF
//   SW7 6  PB5   -> P10   SPI MOSI                     ON
//   SW7 7  PB4  <-  P12   SPI MISO                     ON
//   SW7 8  PB3   -> P21   SPI SCK                      ON
//   PB1   -> FPGA P20     SPI CS                       jumper wire (Nucleo D6)
//   PB0  <- FPGA P18      FIRE interrupt               jumper wire
//   PA11  -> WiFi ESP click EN (mikroBUS CS position), held high. It used to
//           be the SPI CS, which switched the ESP off on every transfer.
//   PA5  -> DAC audio  -> 10 uF -> volume pot -> LM386 pin 3
//   PA9  -> USART1 TX, PA10 <- USART1 RX, 125000 baud to the ESP8266 (E155
//           course web server firmware; TX and RX cross over)
//   PA7  <- SW3 push button: duel build = start a round;
//           scoreboard build = play the hit sound (speaker test)
//   PB6  -- BMI160 SCL, PB7 -- BMI160 SDA (software I2C, J6 pins 17 and 18;
//           Nucleo solder bridges SB16 and SB18 removed)
//   PA8  -- LCD SCL,    PA12 -- LCD SDA   (software I2C, 5 V backpack, lcd.h)
//
// Startup beep: short = IMU found, long = IMU not found.
//
// FIRE (PB0) rising edge: this unit just fired -> shot sound.
// HIT  (PA6) rising edge: this unit got hit    -> hit sound.
// The FPGA decides what counts as a hit: only the other player's shots, or
// every shot (including your own) when SW6 switch 1 is ON (test mode).

#include "config.h"         // STANDALONE_TEST, DUEL_LINKED

// 1 = LCD test only: runs lcdTest() forever and nothing else (no sounds,
//     FPGA or Wi-Fi). LCD on PA8 (SCL) / PA12 (SDA), see lcd.h.
#define LCD_TEST 0

// Scoreboard build only: 1 = play tune.h over and over (speaker/amp test).
#define PLAY_TUNE_ON_REPEAT 0

#include "STM32L432KC.h"
#include "audio.h"
#include "fpga.h"
#include "imu.h"
#include "lcd.h"
#include "lcd_ui.h"
#include "web.h"

// The ESP8266 link: scoreboard build, and the two-board duel
#define USE_ESP (!STANDALONE_TEST || DUEL_LINKED)
#define BAUD_RATE 125000   // fixed by the ESP8266 firmware (course and lasertag_link)

#if STANDALONE_TEST
#include "duel.h"
#else
#include "game.h"
#include "hit_sound.h"
#include "shot_sound.h"

#if HIT_SOUND_RATE != AUDIO_SAMPLE_RATE
#error "hit_sound.h sample rate doesn't match AUDIO_SAMPLE_RATE; re-export at 8000 Hz"
#endif
#if SHOT_SOUND_RATE != AUDIO_SAMPLE_RATE
#error "shot_sound.h sample rate doesn't match AUDIO_SAMPLE_RATE; re-export at 8000 Hz"
#endif

#if PLAY_TUNE_ON_REPEAT
#include "tune.h"   // 110 KB of flash, so only pulled in when used
#endif

#define TEST_BTN_PIN  PA7
#endif

///////////////////////////////////////////////////////////////////////////////
// printf over the debug probe (ITM), no UART needed. From the E155 tutorial
// "Using printf for MCU debugging":
// https://hmc-e155.github.io/tutorials/tutorial-posts/printf-no-uart/
// printf calls _write, which sends each character with ITM_SendChar. The
// output shows up in Segger's debug session. ITM_SendChar returns right away
// when no debugger has turned ITM on, so printf can't hang without one.
///////////////////////////////////////////////////////////////////////////////

int _write(int file, char *ptr, int len) {
    (void)file;
    for (int i = 0; i < len; i++) {
        ITM_SendChar(*ptr++);
    }
    return len;
}

///////////////////////////////////////////////////////////////////////////////
// 1 ms tick (SysTick) for debouncing and game timing
///////////////////////////////////////////////////////////////////////////////

static volatile uint32_t ms_ticks = 0;

void SysTick_Handler(void) {
    ms_ticks++;
}

#if LCD_TEST
///////////////////////////////////////////////////////////////////////////////
// LCD test: shows "I <3 Laser Tag" on line 1.
// If no backpack answers on I2C, the speaker beeps a fault code instead.
///////////////////////////////////////////////////////////////////////////////

static void lcdTest(void) {
    uint8_t addr = lcdInit();
    if (!addr) {
        // Nothing ACKed, even with SDA/SCL swapped. The beep count says why:
        // (Line check uses weak pull-downs, so "low" also means "nothing
        //  with a pull-up is connected to this pin".)
        //   1 beep : both lines see the backpack's pull-ups, but no device
        //            answered -> check GND is shared, VCC on 5 V
        //   2 beeps: SDA (PA12) low -> SDA wire missing / wrong pin
        //   3 beeps: SCL (PA8) low  -> SCL wire missing / wrong pin
        //   4 beeps: both low       -> module not connected or unpowered
        uint8_t lines = lcdLineStatus();
        int beeps;
        if (lines == (LCD_LINE_SCL_HIGH | LCD_LINE_SDA_HIGH)) beeps = 1;
        else if (lines == LCD_LINE_SCL_HIGH)                  beeps = 2;
        else if (lines == LCD_LINE_SDA_HIGH)                  beeps = 3;
        else                                                  beeps = 4;

        audioInit();
        __enable_irq();
        while (1) {
            for (int i = 0; i < beeps; i++) {
                audioTestTone(100);
                lcdDelayMs(150);
            }
            lcdDelayMs(1500);
        }
    }

    lcdSetCursor(1, 0);                  // 14 characters, centered on line 1
    lcdPrint("I <3 Laser Tag");

    while (1) {}
}
#endif

int main(void) {
    configureFlash();
    configureClock();       // 80 MHz from PLL
    SysTick_Config(SystemCoreClock / 1000);

#if LCD_TEST
    lcdTest();              // never returns
#endif

    // First, so PA11 (the ESP's EN) is driven high as early as possible.
    fpgaInit();             // ESP EN high; interrupts on PA6/PB0; SPI idle (CS high)

#if USE_ESP
    // The serial port belongs to the ESP8266: only web.c sends on it.
    USART_TypeDef *uart = initUSART(USART1_ID, BAUD_RATE);
    uartEnableRxInterrupt();
    webInit(uart);
#endif

    audioInit();
    int imu_ok = imuInit(); // ~120 ms; everything still works without it

    // LCD (PA8 SCL / PA12 SDA): resting screen, animates on hits (and, in
    // the duel, on each step of a round). Everything runs the same without it.
    int lcd_ok = lcdUiInit();

#if STANDALONE_TEST
    duelInit(imu_ok);       // SW3 (or, linked, the phone page) starts a round
#else
    gameInit();             // idle, blaster disarmed until a game goes live
    pinMode(TEST_BTN_PIN, GPIO_INPUT);
    pinResistor(TEST_BTN_PIN, GPIO_PULL_UP);
#endif

    __enable_irq();

    // Short beep: MCU and speaker work, IMU found. Long beep: IMU not found.
    audioTestTone(imu_ok ? 150 : 600);

    // No LCD found: after the startup beep, a pause, then the LCD fault code
    // (same as the LCD test): 1 = lines OK but no answer (GND/VCC),
    // 2 = SDA (PA12) not connected, 3 = SCL (PA8) not connected,
    // 4 = neither connected / module unpowered. The game runs anyway.
    if (!lcd_ok) {
        uint8_t lines = lcdLineStatus();
        int beeps;
        if (lines == (LCD_LINE_SCL_HIGH | LCD_LINE_SDA_HIGH)) beeps = 1;
        else if (lines == LCD_LINE_SCL_HIGH)                  beeps = 2;
        else if (lines == LCD_LINE_SDA_HIGH)                  beeps = 3;
        else                                                  beeps = 4;
        lcdDelayMs(700);
        for (int i = 0; i < beeps; i++) {
            audioTestTone(60);
            lcdDelayMs(150);
        }
    }

#if STANDALONE_TEST
    while (1) {
        audioService();
        imuService(ms_ticks);
#if DUEL_LINKED
        webService(ms_ticks);   // phone page requests, messages from the other board
#endif
        duelService(ms_ticks);  // owns FIRE/HIT, sounds, SW3 and LCD screens
        lcdUiService(ms_ticks); // LCD animation, one small step per pass
    }
#else
    // What is playing right now (so a sound is never restarted over itself)
    enum { SND_NONE, SND_SHOT, SND_HIT } playing = SND_NONE;
    int hit_pending = 0;    // hit sound waiting for the shot sound to end

    int      btn_stable = 1, btn_last = 1;
    uint32_t btn_changed_ms = 0;

    while (1) {
        audioService();

        // ---- Motion lock: no firing while the gun is rotating ----
        imuService(ms_ticks);
        fpgaSetMotionLock(imuLocked());

        // ---- Scoreboard page requests and game timing ----
        webService(ms_ticks);
        gameTick(ms_ticks);

#if PLAY_TUNE_ON_REPEAT
        if (!audioBusy()) audioPlay(tune, TUNE_LENGTH);
#endif

        if (!audioBusy()) playing = SND_NONE;

        // ---- This unit fired (FIRE pin) ----
        if (fpgaFirePending()) {
            audioPlay(shot_sound, SHOT_SOUND_LENGTH);
            playing = SND_SHOT;
        }

        // ---- This unit got hit (HIT pin) ----
        // Only counts while a game is live. The page picks up the new lives
        // count the next time it asks for the status.
        if (fpgaHitPending()) {
            if (gameHit(ms_ticks)) {
                hit_pending = 1;
                lcdUiHit(ms_ticks);
            }
        }

        // ---- LCD hit animation, one small step per pass ----
        lcdUiService(ms_ticks);

        // Play a waiting hit once the shot sound is done. If the hit sound is
        // already playing, let it finish instead of restarting it.
        if (hit_pending && playing != SND_SHOT) {
            hit_pending = 0;
            if (playing != SND_HIT) {
                audioPlay(hit_sound, HIT_SOUND_LENGTH);
                playing = SND_HIT;
            }
        }

        // ---- SW3: play the hit sound (speaker test), 30 ms debounce ----
        int btn = digitalRead(TEST_BTN_PIN);
        if (btn != btn_last) {
            btn_last = btn;
            btn_changed_ms = ms_ticks;
        } else if (btn != btn_stable && (ms_ticks - btn_changed_ms) >= 30) {
            btn_stable = btn;
            if (!btn) {             // pressed
                audioPlay(hit_sound, HIT_SOUND_LENGTH);
                playing = SND_HIT;
            }
        }
    }
#endif
}
