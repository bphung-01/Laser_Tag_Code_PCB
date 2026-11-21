// lcd_ui.h
// What the 16x2 LCD shows during play (driver in lcd.c).
//
// Idle screen:   " I <3 Laser Tag"
// On a hit:      a short animation (about 1 s), then back to the idle screen:
//   1. blocks burst out from the center of the screen
//   2. "** HIT! **" with the backlight flashing
//
// The animation runs one small step per call to lcdUiService(), a few ms
// each at most, so shots and hits keep being handled while it plays.

#ifndef LCD_UI_H
#define LCD_UI_H

#include <stdint.h>

// Finds the LCD and draws the idle screen. Returns 1 if the LCD answered.
// Without an LCD, the other functions do nothing.
int  lcdUiInit(void);

// Start (or restart) the hit animation.
void lcdUiHit(uint32_t now);

// Call every main-loop pass with the 1 ms tick count.
void lcdUiService(uint32_t now);

#endif
