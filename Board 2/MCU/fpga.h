// fpga.h
// Talks to the FPGA over two interrupt lines:
//
//   PA6  HIT   <- FPGA P27  (SW7 switch 4), 1 ms pulse per hit
//   PB0  FIRE  <- FPGA P18  (jumper wire), rising edge = this unit fired
//   PA11 ESP EN            held high. PA11 is also the mikroBUS socket's CS
//                           position = the WiFi ESP click's EN pin.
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
