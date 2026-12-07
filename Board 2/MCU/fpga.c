// fpga.c
// Interrupt link to the FPGA. See fpga.h.
// (The SPI link was removed for now; the FPGA stays armed after its reset.)

#include "fpga.h"
#include "STM32L432KC_GPIO.h"

#define ESP_EN_PIN PA11   // WiFi ESP click EN (mikroBUS CS position): held high
#define HIT_PIN    PA6
#define FIRE_PIN   PB0

static volatile int hit_edge  = 0;
static volatile int fire_edge = 0;

void fpgaInit(void) {
    gpioEnable(GPIO_PORT_A);
    gpioEnable(GPIO_PORT_B);

    // ESP enable: high, and never touched again
    digitalWrite(ESP_EN_PIN, PIO_HIGH);
    pinMode(ESP_EN_PIN, GPIO_OUTPUT);

    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;

    // HIT: PA6 -> EXTI line 6, rising edge
    pinMode(HIT_PIN, GPIO_INPUT);
    pinResistor(HIT_PIN, GPIO_PULL_DOWN);   // stays low if SW7 switch 4 is OFF
    SYSCFG->EXTICR[1] &= ~SYSCFG_EXTICR2_EXTI6;   // 000 = port A
    EXTI->RTSR1 |= EXTI_RTSR1_RT6;
    EXTI->FTSR1 &= ~EXTI_FTSR1_FT6;
    EXTI->PR1    = EXTI_PR1_PIF6;                 // clear anything stale
    EXTI->IMR1  |= EXTI_IMR1_IM6;

    // FIRE: PB0 -> EXTI line 0, rising edge
    pinMode(FIRE_PIN, GPIO_INPUT);
    pinResistor(FIRE_PIN, GPIO_PULL_DOWN);  // stays low if the jumper is missing
    SYSCFG->EXTICR[0] = (SYSCFG->EXTICR[0] & ~SYSCFG_EXTICR1_EXTI0)
                      | SYSCFG_EXTICR1_EXTI0_PB;  // 001 = port B
    EXTI->RTSR1 |= EXTI_RTSR1_RT0;
    EXTI->FTSR1 &= ~EXTI_FTSR1_FT0;
    EXTI->PR1    = EXTI_PR1_PIF0;
    EXTI->IMR1  |= EXTI_IMR1_IM0;

    NVIC_SetPriority(EXTI9_5_IRQn, 1);
    NVIC_EnableIRQ(EXTI9_5_IRQn);
    NVIC_SetPriority(EXTI0_IRQn, 1);
    NVIC_EnableIRQ(EXTI0_IRQn);
}

void EXTI9_5_IRQHandler(void) {
    if (EXTI->PR1 & EXTI_PR1_PIF6) {
        EXTI->PR1 = EXTI_PR1_PIF6;   // write 1 to clear
        hit_edge = 1;
    }
}

void EXTI0_IRQHandler(void) {
    if (EXTI->PR1 & EXTI_PR1_PIF0) {
        EXTI->PR1 = EXTI_PR1_PIF0;   // write 1 to clear
        fire_edge = 1;
    }
}

int fpgaHitPending(void) {
    // HIT is a 1 ms pulse per hit; the EXTI catches its rising edge.
    if (hit_edge) {
        hit_edge = 0;
        return 1;
    }
    return 0;
}

int fpgaFirePending(void) {
    if (fire_edge) {
        fire_edge = 0;
        return 1;
    }
    return 0;
}
