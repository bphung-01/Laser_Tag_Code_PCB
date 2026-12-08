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

#define BAUD_RATE 125000

// 1 ms tick (SysTick)

static volatile uint32_t ms_ticks = 0;

void SysTick_Handler(void) {
    ms_ticks++;
}

int main(void) {
    configureFlash();
    configureClock();
    SysTick_Config(SystemCoreClock / 1000);

    // First, so the ESP's EN goes high early
    fpgaInit();

    // USART1 is the ESP8266 link
    USART_TypeDef *uart = initUSART(USART1_ID, BAUD_RATE);
    uartEnableRxInterrupt();
    webInit(uart);

    audioInit();
    int imu_ok = imuInit();

    // LCD is optional: the duel runs without it
    lcdUiInit();

    duelInit();

    __enable_irq();

    // Startup beep: short = IMU found, long = IMU not found
    audioBeep((imu_ok || !IMU_ENABLED) ? 150 : 600);

    while (1) {
        imuService(ms_ticks);
        webService(ms_ticks);
        duelService(ms_ticks);
        lcdUiService(ms_ticks);
    }
}
