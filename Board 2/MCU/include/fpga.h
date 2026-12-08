// fpga.h
// Talks to the FPGA over two interrupt lines:
//
//   HIT   1 ms pulse per hit
//   FIRE  rising edge = this unit fired
//
// Also holds the WiFi ESP click's EN pin high. Pins: see the PINOUT file in Readme Files.
//
// Every SW0 press fires; the FPGA has no other link to the MCU.
//
// The FPGA decides what counts as a hit: only the other player's shots.

#ifndef FPGA_H
#define FPGA_H

#include <stdint.h>

// Set up the HIT (EXTI6) and FIRE (EXTI0) interrupt pins and hold the ESP's
// EN pin high. Call after configureClock().
void fpgaInit(void);

// 1 once per hit (HIT rising edge). Reading it clears it.
int fpgaHitPending(void);

// 1 once per shot fired (FIRE rising edge). Reading it clears it.
int fpgaFirePending(void);

#endif
