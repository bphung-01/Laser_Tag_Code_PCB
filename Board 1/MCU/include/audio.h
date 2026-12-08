// audio.h
// Plays 8-bit mono sounds through the DAC on PA5 (DAC channel 2).
//
// TIM6 ticks once per sample (8 kHz). On each tick, DMA hands the DAC the
// next byte. Samples are unsigned: 128 = silence (about 1.65 V).

#ifndef AUDIO_H
#define AUDIO_H

#include <stdint.h>
#include <stm32l432xx.h>

#define AUDIO_SAMPLE_RATE 8000   // Hz, must match the sound files

// Sets up the DAC, TIM6 and DMA. Call after configureClock().
void audioInit(void);

// Starts playing a sound, stopping any sound already playing.
// Returns right away.
void audioPlay(const uint8_t *samples, uint32_t length);

// Returns 1 while a sound is playing.
int audioBusy(void);

// Plays a 500 Hz beep for `ms` milliseconds. Waits until it is done.
void audioBeep(uint32_t ms);

#endif
