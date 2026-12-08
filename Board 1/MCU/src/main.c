// main.c
// Laser tag MCU: cowboy duel between two boards over Wi-Fi.

#include "STM32L432KC.h"
#include "audio.h"
#include "duel.h"
#include "fpga.h"
#include "imu.h"
#include "lcd.h"
#include "lcd_ui.h"
#include "web.h"

#define BAUD_RATE 125000   // fixed by the ESP8266 firmware (lasertag_link)

// 1 ms tick (SysTick)

static volatile uint32_t ms_ticks = 0;

void SysTick_Handler(void) {
    ms_ticks++;
}

int main(void) {
    configureFlash();
    configureClock();       // 80 MHz from PLL
    SysTick_Config(SystemCoreClock / 1000);

    // First, so the ESP's EN goes high early
    fpgaInit();             // ESP EN high; HIT/FIRE interrupts

    // USART1 is the ESP8266 link
    USART_TypeDef *uart = initUSART(USART1_ID, BAUD_RATE);
    uartEnableRxInterrupt();
    webInit(uart);

    audioInit();
    int imu_ok = imuInit(); // ~120 ms; everything still works without it

    // LCD is optional: the duel runs without it
    lcdUiInit();

    duelInit();             // the phone page or SW3 starts a round

    __enable_irq();

    // Startup beep: short = IMU found, long = IMU not found
    audioBeep((imu_ok || !IMU_ENABLED) ? 150 : 600);

    while (1) {
        imuService(ms_ticks);
        webService(ms_ticks);   // phone page requests, messages from the other board
        duelService(ms_ticks);  // owns FIRE/HIT, sounds, SW3 and LCD screens
        lcdUiService(ms_ticks); // LCD animation, one small step per pass
    }
}
