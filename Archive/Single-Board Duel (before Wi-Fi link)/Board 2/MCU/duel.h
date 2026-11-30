// duel.h
// Single-board cowboy duel (the STANDALONE_TEST build in main.c).
//
// One round:
//   1. Press SW3. The "wahwah" intro plays.
//   2. Silence for a random 2-5 s.
//   3. "DRAW!" plays. The reaction clock starts.
//   4. Fire (SW0). The shot hits this board's own IR receiver
//      (FPGA test mode: SW6 switch 1 ON, IR LED aimed at the TSOP4838 or
//      bounced off a wall).
//   5. The result is printed over the debug probe (ITM printf, main.c):
//      DRAW -> shot time, DRAW -> hit time and the angle of the shot.
//
// Misfire (round ends with a buzz):
//   - the trigger is pulled before DRAW,
//   - before DRAW, the gun swings more than DUEL_SWING_DEG within
//     IMU_SWING_WINDOW_MS (0.5 s). Shifting around in the holster is fine;
//     a big swing (starting to draw) is not. Every round prints the biggest
//     swing it saw, to help pick the limit.
//   - at the shot, the barrel points more than the allowed amount above or
//     below level (DUEL_AIM_MIN_DEG..DUEL_AIM_MAX_DEG). Set the barrel axis
//     in imu.h (IMU_BARREL_AXIS / IMU_BARREL_SIGN).
// After DRAW, moving is fine: that is the draw.

#ifndef DUEL_H
#define DUEL_H

#include <stdint.h>

#define DUEL_START_BTN        PA7    // SW3
#define DUEL_WAIT_MIN_MS     2000    // random silence between intro and DRAW
#define DUEL_WAIT_MAX_MS     5000
#define DUEL_SHOT_TIMEOUT_MS 5000    // no shot this long after DRAW: round over
#define DUEL_HIT_TIMEOUT_MS  1000    // no hit this long after the shot: miss

#define DUEL_SWING_DEG         70    // before DRAW: misfire above this swing
                                     // (holster fidgeting measured ~50)
#define DUEL_AIM_MIN_DEG      -30    // at the shot: allowed barrel elevation
#define DUEL_AIM_MAX_DEG       30    //   (degrees above level; was +/-15)

// Call once after audioInit(), fpgaInit() and imuInit().
void duelInit(int imu_ok);

// Call every main-loop pass, after imuService().
void duelService(uint32_t now_ms);

#endif
