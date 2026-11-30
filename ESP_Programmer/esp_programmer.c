// esp_programmer.c
// Turns the NUCLEO-L432KC into a USB-to-serial adapter for the WiFi ESP click,
// so the ESP8266 can be programmed from the Arduino IDE through the Nucleo's
// USB cable. No other files from this repo are needed.
//
//   PC (Arduino IDE) <-USB-> ST-Link virtual COM port
//                            = USART2: PA2 TX, PA15 RX
//   ESP click                = USART1: PA9 TX -> click RX, PA10 RX <- click TX
//
// Every byte received on one port is sent out the other, at 115200 baud.
//
// Debug signs that it's working:
//   - At startup it prints "ESP programmer ready" to the PC. Open the Arduino
//     Serial Monitor at 115200 and replug the USB to see it.
//   - LD3 (the green LED, PB3) blinks slowly (once a second) while the
//     program runs and nothing is passing through.
//   - LD3 flickers fast while bytes pass through (during an upload, or while
//     the ESP prints).
//   - When the ESP resets, its boot message (sent at 74880 baud) shows up as
//     a short burst of garbage characters. Garbage is a good sign here: it
//     means the ESP has power and its TX reaches the Nucleo.
//
// Steps are in README.md next to this file.

#include <stdint.h>
#include <stm32l432xx.h>

// 115200 for uploading. 74880 to read the ESP's own boot message (set the
// Serial Monitor to 74880 too): it shows "boot mode:(1,x)" when the ESP is in
// programming mode (P0 low at reset) and "boot mode:(3,x)" for a normal start.
// ESP receive test. 1 = act like the laser tag MCU for the course web server
// firmware still on the ESP: run at its 125000 baud and answer every web
// request ("/REQ:...\n") with a tiny page. Join the Lab6ESP_xx Wi-Fi on a
// phone and open http://192.168.4.1/ :
//   "Nucleo -> ESP works"     the ESP receives what the Nucleo sends
//   "Could not connect to the MCU..."   it doesn't
// 0 = normal bridge for uploading.
#define ESP_RX_TEST 0

#if ESP_RX_TEST
#define BAUD_RATE 125000
#else
// Uploads go through ESP_Programmer/flash_esp.py, not the Arduino IDE's
// Upload button (see README.md for why).
#define BAUD_RATE 115200
#endif

// Turns the number into text for the startup message
#define STR_(x) #x
#define STR(x)  STR_(x)
#define HSI_FREQ  16000000u   // both USARTs are clocked from HSI16

// Errors that stop reception until they are cleared
#define RX_ERRORS (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE)

// Puts a GPIOA pin into alternate function mode with function `af`.
static void pinAlternate(int pin, int af) {
    GPIOA->MODER &= ~(3u << (2 * pin));
    GPIOA->MODER |=  (2u << (2 * pin));           // 10 = alternate function
    GPIOA->OSPEEDR |= (3u << (2 * pin));          // fast edges
    GPIOA->PUPDR &= ~(3u << (2 * pin));
    GPIOA->PUPDR |=  (1u << (2 * pin));           // pull-up: idle UART line is high

    volatile uint32_t *afr = &GPIOA->AFR[pin / 8];
    int shift = 4 * (pin % 8);
    *afr &= ~(0xFu << shift);
    *afr |=  ((uint32_t)af << shift);
}

// 8 data bits, no parity, 1 stop bit, transmit and receive on.
static void usartInit(USART_TypeDef *usart) {
    usart->CR1 = 0;                               // UE = 0 while configuring
    usart->BRR = (HSI_FREQ + BAUD_RATE / 2) / BAUD_RATE;
    usart->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_UE;
}

// One direction of the bridge: bytes received on `from` wait in a small
// buffer until `to` has room to send them. Nothing ever waits in a loop, so
// a byte arriving on one port is never lost while the other port is busy.
#define BUF_SIZE 256                              // power of 2

typedef struct {
    USART_TypeDef *from, *to;
    uint8_t  buf[BUF_SIZE];
    uint16_t head, tail;                          // head: write, tail: read
    uint32_t bytes;                               // received, for STATS
    uint32_t errors;                              // garbled bytes (wrong speed, noise)
    uint32_t gap_us;                              // min. microseconds between sent bytes
    uint32_t last_tx;                             // TIM2 time (us) of the last send
} pipe_t;

// ESP -> PC pacing. The Nucleo's USB debug chip (ST-Link running J-Link
// firmware) loses or repeats bytes when the ESP's replies arrive back to
// back (seen in an esptool --trace). Spacing them out fixes that. Only short
// replies go this way during an upload, so it costs no upload speed.
#define ESP_TO_PC_GAP_US 400

// Typing STATS in the Serial Monitor prints the byte counts (see main).
static const char STATS_WORD[] = "STATS";
static int stats_match = 0;        // how many letters of STATS matched so far
static int stats_requested = 0;

// Moves at most one byte in and one byte out. Returns 1 if anything moved.
static int pipeService(pipe_t *p) {
    int moved = 0;

    uint32_t isr = p->from->ISR;
    if (isr & RX_ERRORS) {
        p->from->ICR = RX_ERRORS;                     // drop the error, keep going
        p->errors++;
    }
    if (isr & USART_ISR_RXNE) {
        uint8_t c = (uint8_t)p->from->RDR;           // reading RDR clears RXNE
        p->bytes++;
        if (p->from == USART2) {                      // from the PC: watch for STATS
            if (c == (uint8_t)STATS_WORD[stats_match]) {
                if (STATS_WORD[++stats_match] == '\0') {
                    stats_requested = 1;
                    stats_match = 0;
                }
            } else {
                stats_match = (c == (uint8_t)STATS_WORD[0]) ? 1 : 0;
            }
        }
#if ESP_RX_TEST
        // End of a "/REQ:...\n" line from the ESP: answer it like the MCU.
        if (p->from == USART1 && c == '\n') {
            const char *page = "<!DOCTYPE html><html><h1>Nucleo -&gt; ESP works</h1></html>";
            while (*page) {
                while (!(USART1->ISR & USART_ISR_TXE)) {}
                USART1->TDR = (uint8_t)*page++;
            }
        }
#endif
        uint16_t next = (p->head + 1) & (BUF_SIZE - 1);
        if (next != p->tail) {                        // (full: drop; never happens
            p->buf[p->head] = c;                      //  at equal baud rates)
            p->head = next;
        }
        moved = 1;
    }

    if (p->tail != p->head && (p->to->ISR & USART_ISR_TXE) &&
        (TIM2->CNT - p->last_tx) >= p->gap_us) {
        p->last_tx = TIM2->CNT;
        p->to->TDR = p->buf[p->tail];
        p->tail = (p->tail + 1) & (BUF_SIZE - 1);
        moved = 1;
    }
    return moved;
}

static pipe_t pc_to_esp;   // USART2 -> USART1
static pipe_t esp_to_pc;   // USART1 -> USART2

// Sends a string to the PC (USART2).
static void printPC(const char *s) {
    while (*s) {
        while (!(USART2->ISR & USART_ISR_TXE)) {}
        USART2->TDR = (uint8_t)*s++;
    }
}

// Sends a number to the PC in decimal.
static void printNumber(uint32_t v) {
    char digits[11];
    int n = 0;
    do { digits[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    char out[12];
    int i = 0;
    while (n) out[i++] = digits[--n];
    out[i] = '\0';
    printPC(out);
}

// Prints the counts since the last STATS, then zeroes them. The STATS
// message itself (6 bytes with Enter) is not counted.
static void printStats(void) {
    uint32_t pc = pc_to_esp.bytes >= 6 ? pc_to_esp.bytes - 6 : 0;
    printPC("\r\n--- STATS since last time ---\r\n");
    printPC("PC  -> ESP bytes:  ");  printNumber(pc);                  printPC("\r\n");
    printPC("ESP -> PC  bytes:  ");  printNumber(esp_to_pc.bytes);     printPC("\r\n");
    printPC("ESP garbled bytes: ");  printNumber(esp_to_pc.errors);    printPC("\r\n");
    printPC("PC  garbled bytes: ");  printNumber(pc_to_esp.errors);    printPC("\r\n");
    pc_to_esp.bytes = pc_to_esp.errors = 0;
    esp_to_pc.bytes = esp_to_pc.errors = 0;
}

#define LED_TOGGLE()   (GPIOB->ODR ^= (1u << 3))
#define HEARTBEAT_MS   500     // idle blink: toggle every 500 ms = 1 blink/s
#define QUIET_MS       200     // traffic counts as stopped after this long

int main(void) {
    // HSI16 on, for the USART clocks and as the CPU clock (4x the 4 MHz MSI
    // default, so the loop easily keeps up with back-to-back bytes). 16 MHz
    // needs no extra flash wait states.
    RCC->CR |= RCC_CR_HSION;
    while (!(RCC->CR & RCC_CR_HSIRDY)) {}
    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW) | RCC_CFGR_SW_HSI;
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_HSI) {}

    RCC->AHB2ENR  |= RCC_AHB2ENR_GPIOAEN | RCC_AHB2ENR_GPIOBEN;
    RCC->APB2ENR  |= RCC_APB2ENR_USART1EN;
    RCC->APB1ENR1 |= RCC_APB1ENR1_USART2EN;

    // USART1 and USART2 clock source = HSI16 (10)
    RCC->CCIPR &= ~(RCC_CCIPR_USART1SEL | RCC_CCIPR_USART2SEL);
    RCC->CCIPR |=  (2u << RCC_CCIPR_USART1SEL_Pos) | (2u << RCC_CCIPR_USART2SEL_Pos);

    pinAlternate(2,  7);    // PA2  USART2_TX -> ST-Link (PC)
    pinAlternate(15, 3);    // PA15 USART2_RX <- ST-Link (PC)
    pinAlternate(9,  7);    // PA9  USART1_TX -> ESP RX
    pinAlternate(10, 7);    // PA10 USART1_RX <- ESP TX

    // LD3 on PB3: output
    GPIOB->MODER &= ~(3u << (2 * 3));
    GPIOB->MODER |=  (1u << (2 * 3));

    usartInit(USART1);
    usartInit(USART2);

    pc_to_esp.from = USART2;  pc_to_esp.to = USART1;
    esp_to_pc.from = USART1;  esp_to_pc.to = USART2;
    esp_to_pc.gap_us = ESP_TO_PC_GAP_US;

    // TIM2: free-running 32-bit microsecond counter, for the pacing above.
    // (Not the DWT cycle counter: the debugger can switch that off.)
    RCC->APB1ENR1 |= RCC_APB1ENR1_TIM2EN;
    TIM2->PSC = HSI_FREQ / 1000000u - 1u;         // 16 MHz / 16 = 1 MHz
    TIM2->ARR = 0xFFFFFFFFu;
    TIM2->EGR = TIM_EGR_UG;                       // load PSC now
    TIM2->CR1 = TIM_CR1_CEN;

    // 1 ms tick from SysTick, polled (no interrupt). CPU clock = HSI16.
    SysTick->LOAD = HSI_FREQ / 1000u - 1u;
    SysTick->VAL  = 0;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;

    printPC("\r\nESP programmer ready (Nucleo USB <-> ESP click, "
            STR(BAUD_RATE) " baud)\r\n");

    uint32_t ms = 0, last_blink = 0, last_traffic = 0;

    while (1) {
        if (SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk) ms++;   // reading clears it

        int moved = pipeService(&pc_to_esp);
        moved    |= pipeService(&esp_to_pc);

        // Print once the rest of the line (Enter) has arrived and been passed on
        if (stats_requested && (ms - last_traffic) >= 50) {
            stats_requested = 0;
            printStats();
        }

        if (moved) {
            LED_TOGGLE();                         // fast flicker on traffic
            last_traffic = ms;
        } else if ((ms - last_traffic) >= QUIET_MS &&
                   (ms - last_blink) >= HEARTBEAT_MS) {
            LED_TOGGLE();                         // slow heartbeat when idle
            last_blink = ms;
        }
    }
}
