// duel.h
// Cowboy duel between two boards over Wi-Fi.

#ifndef DUEL_H
#define DUEL_H

#include <stdint.h>

#define DUEL_START_BTN        PA7    // SW3
#define DUEL_WAIT_MIN_MS     2000    // random wait before DRAW
#define DUEL_WAIT_MAX_MS     5000
#define DUEL_SHOT_TIMEOUT_MS 5000    // no shot by then = too slow

// IMU misfire limits (only used when the IMU is on)
#define DUEL_SWING_DEG         70    // max swing before DRAW
#define DUEL_AIM_MIN_DEG      -30    // allowed barrel angle at the shot
#define DUEL_AIM_MAX_DEG       30

// Link timing
#define DUEL_ACK_TIMEOUT_MS   300    // resend START after this long
#define DUEL_START_TRIES        3    // then give up: "No link"
#define DUEL_RESULT_WINDOW_MS 1500   // still accept the other board's LOST

// Call once at startup.
void duelInit(void);

// Call every main-loop pass.
void duelService(uint32_t now_ms);

// Start button on the web page.
void duelWebStart(uint32_t now_ms);

// Message from the other board, e.g. "START,3400" or "LOST,1".
void duelLinkLine(const char *msg, uint32_t now_ms);

// Status for the web page:
//   DL,<phase>,<result>,<reason>,<shot_ms>,<player>,<link>,<round>
//   phase:  0 idle, 1 get ready, 2 DRAW, 3 over
//   result: 0 none, 1 win, 2 lose, 3 no winner, 4 no link
//   reason: 1 hit, 2 fired early, 3 swung, 4 aim, 5 too slow
void duelStatusLine(char *buf, int size, uint32_t now_ms);

#endif
