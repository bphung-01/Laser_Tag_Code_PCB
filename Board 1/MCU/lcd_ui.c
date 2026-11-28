// lcd_ui.c
// Resting screen and animations on the 16x2 LCD. See lcd_ui.h.

#include "lcd.h"
#include "lcd_ui.h"

#define BLOCK 0xFF   // solid 5x8 block in the HD44780 character ROM

// Animation timing
#define BURST_STEPS    8     // block columns 7..0 and 8..15
#define BURST_STEP_MS  25
#define FLASH_TOGGLES  6     // backlight off/on 3 times
#define FLASH_STEP_MS  120

typedef enum {
    UI_OFF,        // no LCD found
    UI_IDLE,       // resting screen up, nothing to do
    UI_BURST,      // blocks spreading out from the center
    UI_TEXT,       // clear and write the alert text ("** HIT! **")
    UI_FLASH,      // blink the backlight
    UI_RESTORE     // redraw the resting screen
} ui_state_t;

static ui_state_t state = UI_OFF;
static int        step;
static uint32_t   next_ms;

// Resting screen and current alert text, NUL-terminated
static char rest[2][LCD_COLS + 1] = { "I <3 Laser Tag", "" };
static char alert[LCD_COLS + 1];

static void copyLine(char *dst, const char *src) {
    int i = 0;
    if (src) {
        for (; i < LCD_COLS && src[i]; i++) dst[i] = src[i];
    }
    dst[i] = '\0';
}

static void printCentered(uint8_t row, const char *s) {
    int len = 0;
    while (s[len]) len++;
    if (len == 0) return;
    lcdSetCursor((uint8_t)((LCD_COLS - len) / 2), row);
    lcdPrint(s);
}

static void drawRest(void) {
    lcdClear();
    printCentered(0, rest[0]);
    printCentered(1, rest[1]);
}

int lcdUiInit(void) {
    if (!lcdInit()) { state = UI_OFF; return 0; }
    drawRest();
    state = UI_IDLE;
    return 1;
}

void lcdUiSetRest(const char *line1, const char *line2) {
    copyLine(rest[0], line1);
    copyLine(rest[1], line2);
}

void lcdUiShow(const char *line1, const char *line2) {
    lcdUiSetRest(line1, line2);
    if (state == UI_OFF) return;
    lcdBacklight(1);                     // in case a flash was mid-blink
    drawRest();
    state = UI_IDLE;
}

void lcdUiHit(uint32_t now) {
    if (state == UI_OFF) return;
    copyLine(alert, "** HIT! **");
    lcdBacklight(1);
    state   = UI_BURST;
    step    = 0;
    next_ms = now;                       // first step right away
}

void lcdUiAlert(uint32_t now, const char *text) {
    if (state == UI_OFF) return;
    copyLine(alert, text);
    lcdBacklight(1);
    state   = UI_TEXT;
    next_ms = now;
}

void lcdUiService(uint32_t now) {
    if (state == UI_OFF || state == UI_IDLE) return;
    if ((int32_t)(now - next_ms) < 0) return;   // not time for the next step

    switch (state) {
    case UI_BURST: {
        // Both rows: one block on each side of the center per step.
        uint8_t left  = (uint8_t)(7 - step);
        uint8_t right = (uint8_t)(8 + step);
        for (uint8_t row = 0; row < 2; row++) {
            lcdSetCursor(left, row);  lcdPutc((char)BLOCK);
            lcdSetCursor(right, row); lcdPutc((char)BLOCK);
        }
        if (++step >= BURST_STEPS) state = UI_TEXT;
        next_ms = now + BURST_STEP_MS;
        break;
    }

    case UI_TEXT:
        lcdClear();
        printCentered(0, alert);
        step    = 0;
        state   = UI_FLASH;
        next_ms = now + FLASH_STEP_MS;
        break;

    case UI_FLASH:
        // Even steps turn the backlight off, odd steps back on.
        lcdBacklight(step & 1);
        if (++step >= FLASH_TOGGLES) state = UI_RESTORE;
        next_ms = now + FLASH_STEP_MS;
        break;

    case UI_RESTORE:
        lcdBacklight(1);
        drawRest();
        state = UI_IDLE;
        break;

    default:
        break;
    }
}
