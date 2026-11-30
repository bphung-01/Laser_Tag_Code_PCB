// duel.h
// Cowboy duel. config.h's DUEL_LINKED picks one of two versions.
//
// ---------------------------------------------------------------------------
// DUEL_LINKED 1: two boards over Wi-Fi
// ---------------------------------------------------------------------------
// Each board's ESP click runs ESP8266/lasertag_link; the two pass short
// "#LT:..." lines between the MCUs (web.c). SW6 test mode must be OFF.
//
//   1. On a phone, join the LaserTagDuel Wi-Fi, open http://192.168.4.1 and
//      press Start duel (or press SW3 on either board).
//   2. That board (the leader) picks a random wait and sends START to the
//      other board, which answers ACK. Both play the "wahwah" intro, stay
//      silent for the same random 2-5 s, then play "DRAW!" together. The
//      ACK's round trip tells the leader how late the other board started,
//      and the leader's DRAW is moved later by that much.
//   3. Draw and fire (SW0). One shot each.
//   4. You LOSE if you get hit, misfire (fire or swing big before DRAW, or
//      aim too high/low at the shot) or don't fire within
//      DUEL_SHOT_TIMEOUT_MS. The loser's board sends LOST to the other,
//      which shows YOU WIN. Both lost (both misfired), or nobody lost within
//      DUEL_SHOT_TIMEOUT_MS + 1 s of DRAW (both missed): NO WINNER.
//   No ACK after 3 tries: the leader shows "No link".
//
// ---------------------------------------------------------------------------
// DUEL_LINKED 0: single-board test (the original duel)
// ---------------------------------------------------------------------------
//   1. Press SW3. The "wahwah" intro plays.
//   2. Silence for a random 2-5 s.
//   3. "DRAW!" plays. The reaction clock starts.
//   4. Fire (SW0). The shot hits this board's own IR receiver
//      (FPGA test mode: SW6 switch 1 ON, IR LED aimed at the TSOP4838 or
//      bounced off a wall).
//   5. The result is printed over the debug probe (ITM printf, main.c):
//      DRAW -> shot time, DRAW -> hit time and the angle of the shot.
//
// Misfire (both versions; round ends with a buzz):
//   - the trigger is pulled before DRAW,
//   - before DRAW, the gun swings more than DUEL_SWING_DEG within
//     IMU_SWING_WINDOW_MS (0.5 s). Shifting around in the holster is fine;
//     a big swing (starting to draw) is not.
//   - at the shot, the barrel points more than the allowed amount above or
//     below level (DUEL_AIM_MIN_DEG..DUEL_AIM_MAX_DEG). Set the barrel axis
//     in imu.h (IMU_BARREL_AXIS / IMU_BARREL_SIGN).
// After DRAW, moving is fine: that is the draw.

#ifndef DUEL_H
#define DUEL_H

#include <stdint.h>
#include "config.h"

#define DUEL_START_BTN        PA7    // SW3
#define DUEL_WAIT_MIN_MS     2000    // random silence between intro and DRAW
#define DUEL_WAIT_MAX_MS     5000
#define DUEL_SHOT_TIMEOUT_MS 5000    // no shot this long after DRAW: round over
#define DUEL_HIT_TIMEOUT_MS  1000    // no hit this long after the shot: miss

#define DUEL_SWING_DEG         70    // before DRAW: misfire above this swing
                                     // (holster fidgeting measured ~50)
#define DUEL_AIM_MIN_DEG      -30    // at the shot: allowed barrel elevation
#define DUEL_AIM_MAX_DEG       30    //   (degrees above level; was +/-15)

// Two-board link timing
#define DUEL_ACK_TIMEOUT_MS   300    // leader resends START after this long
#define DUEL_START_TRIES        3    // ...this many times, then "No link"
#define DUEL_RESULT_WINDOW_MS 1500   // after a result, still accept the other
                                     // board's LOST (both lost = NO WINNER)

// Call once after audioInit(), fpgaInit() and imuInit().
void duelInit(int imu_ok);

// Call every main-loop pass, after imuService() and webService().
void duelService(uint32_t now_ms);

// From the web page (web.c): start a round, as SW3 does.
void duelWebStart(uint32_t now_ms);

// A message from the other board (web.c): the text after "#LT:", e.g.
// "START,3400", "ACK,3400", "LOST,1" or, from this board's ESP, "LINK,1".
void duelLinkLine(const char *msg, uint32_t now_ms);

// The duel's state for the web page, as
//   DL,<phase>,<result>,<reason>,<shot_ms>,<player>,<link>,<round>
//   phase  0 idle, 1 get ready (intro / wait), 2 DRAW (waiting for shots),
//          3 round over
//   result 0 none, 1 this board won, 2 this board lost, 3 no winner,
//          4 no link to the other board
//   reason why the loser lost: 1 hit, 2 fired early, 3 swung, 4 aim,
//          5 too slow (for a win: why the other board lost)
//   shot_ms DRAW -> this board's shot, 0 if it didn't fire
//   player 1 or 2 (this board), link 1 = the ESPs are connected
void duelStatusLine(char *buf, int size, uint32_t now_ms);

#endif
