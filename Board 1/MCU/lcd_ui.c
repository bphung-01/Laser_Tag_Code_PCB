// lcd_ui.c
// Idle screen and hit animation on the 16x2 LCD. See lcd_ui.h.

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
    UI_IDLE,
    UI_BURST,      // blocks spreading out from the center
    UI_HIT_TEXT,   // clear and write "HIT!"
    UI_FLASH,      // blink the backlight
    UI_RESTORE     // redraw the idle screen
} ui_state_t;

static ui_state_t state = UI_OFF;
static int        step;
static uint32_t   next_ms;

static void drawIdle(void) {
    lcdClear();
    lcdSetCursor(1, 0);                  // 14 characters, centered
    lcdPrint("I <3 Laser Tag");
}

int lcdUiInit(void) {
    if (!lcdInit()) { state = UI_OFF; return 0; }
    drawIdle();
    state = UI_IDLE;
    return 1;
}

void lcdUiHit(uint32_t now) {
    if (state == UI_OFF) return;
    lcdBacklight(1);                     // in case a flash was mid-blink
    state   = UI_BURST;
    step    = 0;
    next_ms = now;                       // first step right away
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
        if (++step >= BURST_STEPS) state = UI_HIT_TEXT;
        next_ms = now + BURST_STEP_MS;
        break;
    }

    case UI_HIT_TEXT:
        lcdClear();
        lcdSetCursor(3, 0);
        lcdPrint("** HIT! **");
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
        drawIdle();
        state = UI_IDLE;
        break;

    default:
        break;
    }
}
