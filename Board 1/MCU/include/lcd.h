// lcd.h
// 16x2 character LCD

#ifndef LCD_H
#define LCD_H

#include <stdint.h>

#define LCD_SCL_PIN  PA8
#define LCD_SDA_PIN  PA12

#define LCD_COLS 16
#define LCD_ROWS 2

// Searchs for I2C device, and returns the 7-bit I2C address, or 0 if nothing answered.
uint8_t lcdInit(void);

void lcdClear(void);
void lcdSetCursor(uint8_t col, uint8_t row);
void lcdPutc(char c);
void lcdPrint(const char *s);
void lcdBacklight(int on);

// Delays (us and ms)
void lcdDelayUs(uint32_t us);
void lcdDelayMs(uint32_t ms);

#endif
