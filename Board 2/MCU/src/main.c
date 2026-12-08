// main.c
// Laser tag MCU: cowboy duel between two boards over Wi-Fi (duel.c).
//
// The phone page (LaserTagDuel Wi-Fi, http://192.168.4.1) or SW3 starts a
// round on both boards; both play the intro, a shared random wait, then
// "DRAW!". Each LCD shows YOU WIN / YOU LOSE. Both ESP clicks run
// ESP8266/lasertag_link. Firing or moving before DRAW is a misfire. Results
// and times are also printed over the debug probe (ITM printf, see _write
// below).
//
// Pins and wiring: see the PINOUT file in Readme Files.
//
// Startup beep: short = IMU found, long = IMU not found.
//
// FIRE rising edge: this unit just fired -> shot sound.
// HIT  rising edge: this unit got hit    -> hit sound.
// The FPGA decides what counts as a hit: only the other player's shots.

#include "STM32L432KC.h"
#include "audio.h"
#include "duel.h"
#include "fpga.h"
#include "imu.h"
#include "lcd.h"
#include "lcd_ui.h"
#include "web.h"

#define BAUD_RATE 125000   // fixed by the ESP8266 firmware (lasertag_link)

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
// 1 ms tick (SysTick) for debouncing and duel timing
///////////////////////////////////////////////////////////////////////////////

static volatile uint32_t ms_ticks = 0;

void SysTick_Handler(void) {
    ms_ticks++;
}

int main(void) {
    configureFlash();
    configureClock();       // 80 MHz from PLL
    SysTick_Config(SystemCoreClock / 1000);

    // First, so the ESP's EN is driven high as early as possible.
    fpgaInit();             // ESP EN high; HIT/FIRE interrupts

    // The serial port belongs to the ESP8266: only web.c sends on it.
    USART_TypeDef *uart = initUSART(USART1_ID, BAUD_RATE);
    uartEnableRxInterrupt();
    webInit(uart);

    audioInit();
    int imu_ok = imuInit(); // ~120 ms; everything still works without it

    // LCD: resting screen, animates on each step of a round. Everything runs
    // the same without it.
    int lcd_ok = lcdUiInit();

    duelInit(imu_ok);       // the phone page or SW3 starts a round

    __enable_irq();

    // Short beep: MCU and speaker work, IMU found. Long beep: IMU not found.
    audioTestTone((imu_ok || !IMU_ENABLED) ? 150 : 600);

    // No LCD found: after the startup beep, a pause, then a fault code:
    // 1 = lines OK but no answer (GND/VCC), 2 = SDA not connected,
    // 3 = SCL not connected, 4 = neither connected / module unpowered.
    // The duel runs anyway.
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

    while (1) {
        audioService();
        imuService(ms_ticks);
        webService(ms_ticks);   // phone page requests, messages from the other board
        duelService(ms_ticks);  // owns FIRE/HIT, sounds, SW3 and LCD screens
        lcdUiService(ms_ticks); // LCD animation, one small step per pass
    }
}
