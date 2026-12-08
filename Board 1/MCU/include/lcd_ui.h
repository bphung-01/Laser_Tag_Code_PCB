// lcd_ui.h
// What the 16x2 LCD shows during play.

#ifndef LCD_UI_H
#define LCD_UI_H

#include <stdint.h>

// Buffer size for one LCD line: 16 characters + NUL
#define LCD_UI_LINE 17

// Finds the LCD and draws the resting screen. Returns 1 if the LCD answered.
int  lcdUiInit(void);

// Sets the resting screen and draws it now. Stops any animation.
void lcdUiShow(const char *line1, const char *line2);

// Sets the resting screen without drawing it, for the next animation to end.
void lcdUiSetRest(const char *line1, const char *line2);

// Start / restart the hit animation.
void lcdUiHit(uint32_t now);

// Flash text on line 1 then the resting screen.
void lcdUiAlert(uint32_t now, const char *text);

// Call every main-loop pass 
void lcdUiService(uint32_t now);

#endif
