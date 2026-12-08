// fpga.h
// FPGA interrupt lines (HIT, FIRE) and the ESP enable pin.
// The FPGA only reports hits from the other player.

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
