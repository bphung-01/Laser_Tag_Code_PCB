// fpga.h
// Talks to the FPGA over two interrupt lines:
//
//   HIT   1 ms pulse per hit
//   FIRE  rising edge = this unit fired
//
// Also holds the WiFi ESP click's EN pin high. Pins: see ../PINOUT.md.
//
// The SPI link (arming the blaster, reading the status byte) is removed for
// now: the MCU never talks to the FPGA over SPI, so the FPGA stays armed
// (its reset value) and every SW0 press fires.
//
// The FPGA decides what counts as a hit (only the other player's shots, or
// every packet when SW6 switch 1 is ON for single-board testing).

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
