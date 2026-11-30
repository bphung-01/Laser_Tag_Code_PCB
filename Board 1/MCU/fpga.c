// fpga.c
// SPI + interrupt link to the FPGA. See fpga.h.

#include "fpga.h"
#include "STM32L432KC_GPIO.h"
#include "STM32L432KC_SPI.h"

// SPI chip select, chosen in config.h (FPGA_CS_ON_PA11):
//   PA11 through SW7 switch 5 (original wiring), or
//   PB1 (Nucleo D6) by jumper wire to FPGA P20, SW7 switch 5 OFF.
// On the E155 board PA11 also goes to the mikroBUS socket's CS position,
// which on the WiFi ESP click is the ESP's EN pin, so with CS on PA11 every
// transfer resets the ESP unless the click's EN pin is kept out of the socket.
#include "config.h"
#if FPGA_CS_ON_PA11
#define CS_PIN     PA11
#else
#define CS_PIN     PB1
#define ESP_EN_PIN PA11   // WiFi ESP click EN: held high so the ESP stays on
#endif
#define HIT_PIN    PA6
#define FIRE_PIN   PB0

#define CMD_READ_STATUS 0x00
#define CMD_WRITE_CTRL  0x01

#define SPI_BR_1_25MHZ  5   // 80 MHz / 64

static volatile int hit_edge  = 0;
static volatile int fire_edge = 0;

// The FPGA's armed bit = game_armed AND NOT motion_lock.
static int game_armed  = 1;   // what game.c / main.c asked for (FPGA resets armed)
static int motion_lock = 0;   // 1 while the IMU sees the gun rotating

void fpgaInit(void) {
    gpioEnable(GPIO_PORT_A);
    gpioEnable(GPIO_PORT_B);

#ifdef ESP_EN_PIN
    // ESP enable: high, and never touched again
    digitalWrite(ESP_EN_PIN, PIO_HIGH);
    pinMode(ESP_EN_PIN, GPIO_OUTPUT);
#endif

    // CS idles high (not selected)
    digitalWrite(CS_PIN, PIO_HIGH);
    pinMode(CS_PIN, GPIO_OUTPUT);

    initSPI(SPI_BR_1_25MHZ, 0, 0);   // mode 0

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

// Short delay so the FPGA (24 MHz, 3-clock synchronizer) sees CS change
// before the first SCK edge / after the last one. ~1 us at 80 MHz.
static void csDelay(void) {
    for (volatile int i = 0; i < 20; i++);
}

uint8_t fpgaReadStatus(void) {
    digitalWrite(CS_PIN, PIO_LOW);
    csDelay();
    uint8_t status = spiSendReceive(CMD_READ_STATUS);
    csDelay();
    digitalWrite(CS_PIN, PIO_HIGH);
    csDelay();
    return status;
}

static void writeArmed(void) {
    int armed = game_armed && !motion_lock;
    digitalWrite(CS_PIN, PIO_LOW);
    csDelay();
    spiSendReceive(CMD_WRITE_CTRL);
    spiSendReceive(armed ? 0x01 : 0x00);
    csDelay();
    digitalWrite(CS_PIN, PIO_HIGH);
    csDelay();
}

void fpgaSetArmed(int armed) {
    game_armed = armed ? 1 : 0;
    writeArmed();
}

void fpgaSetMotionLock(int locked) {
    locked = locked ? 1 : 0;
    if (locked == motion_lock) return;   // only send SPI on a change
    motion_lock = locked;
    writeArmed();
}
