// STM32L432KC_RCC.h
// Header for RCC functions

#ifndef STM32L4_RCC_H
#define STM32L4_RCC_H

#include <stdint.h>
#include <stm32l432xx.h>

///////////////////////////////////////////////////////////////////////////////
// Function prototypes
///////////////////////////////////////////////////////////////////////////////

void configurePLL(void);
void configureClock(void);   // 80 MHz; also trims the MSI to the 32.768 kHz crystal

// 1 if configureClock() locked the MSI to the crystal (0: crystal didn't start)
int clockLockedToCrystal(void);

#endif