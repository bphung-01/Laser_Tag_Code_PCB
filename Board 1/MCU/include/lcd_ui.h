// lcd_ui.h
// What the 16x2 LCD (1602 with PCF8574 I2C backpack) shows during play.
// Driver in lcd.c.
//
// The LCD always has a "resting" screen: two lines, each centered. By
// default it is the idle screen " I <3 Laser Tag". Animations play over it
// and then redraw it:
//   lcdUiHit():   blocks burst out from the center, then "** HIT! **" with
//                 the backlight flashing (about 1 s).
//   lcdUiAlert(): the given text with the backlight flashing (about 0.7 s).
//
// The animation runs one small step per call to lcdUiService(), a few ms
// each at most, so shots and hits keep being handled while it plays.
// Drawing a whole screen (lcdUiShow) takes about 10 ms of I2C traffic.

#ifndef LCD_UI_H
#define LCD_UI_H

#include <stdint.h>

// Buffer size for one LCD line: 16 characters + NUL
#define LCD_UI_LINE 17

// Finds the LCD and draws the resting screen. Returns 1 if the LCD answered.
// Without an LCD, the other functions do nothing (lcdUiShow/lcdUiSetRest
// still remember the text).
int  lcdUiInit(void);

// Sets the resting screen (each line up to 16 characters, NULL = blank) and
// draws it now. Stops any animation.
void lcdUiShow(const char *line1, const char *line2);

// Sets the resting screen without drawing it, for the next animation to
// end on.
void lcdUiSetRest(const char *line1, const char *line2);

// Start (or restart) the hit animation.
void lcdUiHit(uint32_t now);

// Flash `text` on line 1 (up to 16 characters), then the resting screen.
void lcdUiAlert(uint32_t now, const char *text);

// Call every main-loop pass with the 1 ms tick count.
void lcdUiService(uint32_t now);

#endif
