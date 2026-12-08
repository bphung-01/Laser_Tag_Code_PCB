// audio.c
// Sound playback: TIM6 paces the DAC (PA5), DMA1 channel 4 feeds it.

#include "audio.h"
#include "STM32L432KC_GPIO.h"

#define SILENCE 128u

// DAC channel 2 (PA5) and the DMA channel that serves it
#define DAC_PIN        PA5
#define DAC_DHR8R      (DAC1->DHR8R2)
#define DAC_EN         DAC_CR_EN2
#define DAC_TEN        DAC_CR_TEN2
#define DAC_TSEL       DAC_CR_TSEL2
#define DAC_WAVE       DAC_CR_WAVE2
#define DAC_DMAEN      DAC_CR_DMAEN2
#define DAC_MODE       DAC_MCR_MODE2
#define DAC_DMAUDR     DAC_SR_DMAUDR2
#define DMA_CH         DMA1_Channel4
#define DMA_IRQn       DMA1_Channel4_IRQn
#define DMA_IRQHandler DMA1_Channel4_IRQHandler
#define DMA_CSEL_MSK   DMA_CSELR_C4S
#define DMA_CSEL_POS   DMA_CSELR_C4S_Pos
#define DMA_REQUEST    5u
#define DMA_TCIF       DMA_ISR_TCIF4
#define DMA_CGIF       DMA_IFCR_CGIF4

static volatile int playing = 0;

// Put `value` on the DAC output right now (TIM6 must be stopped).
static void dacSetNow(uint8_t value) {
    DAC_DHR8R = value;
    TIM6->EGR = TIM_EGR_UG;   // update event -> TRGO -> DAC loads DHR
    TIM6->SR  = 0;
}

void audioInit(void) {
    // Clocks
    RCC->AHB1ENR  |= RCC_AHB1ENR_DMA1EN;
    RCC->APB1ENR1 |= RCC_APB1ENR1_DAC1EN | RCC_APB1ENR1_TIM6EN;

    gpioEnable(GPIO_PORT_A);
    gpioEnable(GPIO_PORT_B);
    pinMode(DAC_PIN, GPIO_ANALOG);
    pinResistor(DAC_PIN, GPIO_FLOATING);

    // TIM6: one update per sample
    TIM6->CR1 = 0;                        // stopped
    TIM6->PSC = 0;                        // count at the timer clock (80 MHz)
    TIM6->ARR = (SystemCoreClock / AUDIO_SAMPLE_RATE) - 1;   // 80e6/8000 = 10000
    TIM6->CR2 = (TIM6->CR2 & ~TIM_CR2_MMS) | TIM_CR2_MMS_1;  // MMS = 010: update -> TRGO
    TIM6->EGR = TIM_EGR_UG;               // load PSC/ARR now
    TIM6->SR  = 0;

    // DAC
    DAC1->CR  &= ~DAC_EN;                 // config bits only change while disabled
    DAC1->MCR &= ~DAC_MODE;               // normal mode, output buffer on, to pin
    DAC1->CR  &= ~(DAC_TSEL | DAC_WAVE | DAC_DMAEN);  // TSEL = 000: TIM6 TRGO
    DAC1->CR  |= DAC_TEN;
    DAC1->CR  |= DAC_EN;
    for (volatile int i = 0; i < 1000; i++);   // DAC wake-up time (~10 us)
    dacSetNow(SILENCE);                   // idle at mid-scale (~1.65 V)

    // DMA
    DMA_CH->CCR = 0;                      // disabled while configuring
    DMA1_CSELR->CSELR = (DMA1_CSELR->CSELR & ~DMA_CSEL_MSK)
                      | (DMA_REQUEST << DMA_CSEL_POS);
    DMA_CH->CPAR = (uint32_t) &DAC_DHR8R;
    // 8-bit memory -> 32-bit DAC register, memory increments, IRQ at end
    DMA_CH->CCR = DMA_CCR_PSIZE_1 | DMA_CCR_MINC | DMA_CCR_DIR | DMA_CCR_TCIE;

    NVIC_SetPriority(DMA_IRQn, 2);
    NVIC_EnableIRQ(DMA_IRQn);
}

static void stopPlayback(void) {
    TIM6->CR1 &= ~TIM_CR1_CEN;
    DMA_CH->CCR &= ~DMA_CCR_EN;
    DAC1->CR &= ~DAC_DMAEN;
    DMA1->IFCR = DMA_CGIF;
    DAC1->SR = DAC_DMAUDR;                // clear underrun flag if set
}

void audioPlay(const uint8_t *samples, uint32_t length) {
    if (length == 0) return;

    stopPlayback();

    DMA_CH->CMAR  = (uint32_t) samples;
    DMA_CH->CNDTR = length;
    playing = 1;
    DMA_CH->CCR |= DMA_CCR_EN;
    DAC1->CR |= DAC_DMAEN;                // each TIM6 trigger now requests a byte

    TIM6->CNT = 0;
    TIM6->CR1 |= TIM_CR1_CEN;             // go
}

int audioBusy(void) {
    return playing;
}

void audioBeep(uint32_t ms) {
    // TIM6 updates every 1 ms; each update outputs the next half-cycle
    stopPlayback();
    playing = 1;

    TIM6->PSC = (SystemCoreClock / 1000000) - 1;   // 1 us ticks
    TIM6->ARR = 999;                               // update every 1 ms
    TIM6->EGR = TIM_EGR_UG;
    TIM6->SR  = 0;
    TIM6->CR1 |= TIM_CR1_CEN;

    for (uint32_t i = 0; i < ms; i++) {
        DAC_DHR8R = (i & 1) ? 64 : 192;            // 500 Hz square wave
        while (!(TIM6->SR & TIM_SR_UIF));
        TIM6->SR = 0;
    }

    // Back to the audio sample rate, idling at silence
    TIM6->CR1 &= ~TIM_CR1_CEN;
    TIM6->PSC = 0;
    TIM6->ARR = (SystemCoreClock / AUDIO_SAMPLE_RATE) - 1;
    dacSetNow(SILENCE);                            // also reloads PSC/ARR
    playing = 0;
}

// Runs once when DMA has handed the DAC the last sample.
void DMA_IRQHandler(void) {
    if (DMA1->ISR & DMA_TCIF) {
        stopPlayback();
        dacSetNow(SILENCE);   // park the output at mid-scale (no click/DC step)
        playing = 0;
    }
}
