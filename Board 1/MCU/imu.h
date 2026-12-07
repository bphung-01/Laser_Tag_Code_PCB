// imu.h
// BMI160 gyroscope + accelerometer on a software (bit-banged) I2C bus.
//   - imuSwingTenths(): how far the gun rotated in the last
//     IMU_SWING_WINDOW_MS, any direction (duel: a big swing before DRAW is a
//     misfire).
//   - imuElevationTenths(): how far the barrel points above (+) or below (-)
//     level, from gravity (duel: aiming too high or low is a misfire).
//   - imuYawTenths(): how far the gun turned left/right since imuYawZero().
//   - imuLocked(): 1 while a watched axis rotates fast (scoreboard build's
//     motion lock).
//
// Wiring (E155 board, both pins only go to the J6 header):
//   BMI160 SCL  -> PB6  (J6 pin 17, Nucleo D5)
//   BMI160 SDA  -> PB7  (J6 pin 18, Nucleo D4)
//   Nucleo solder bridges SB16 (PB6-PA6) and SB18 (PB7-PA5) must be
//   removed, or these pins are shorted to HIT and the DAC audio. PB6/PB7 are
//   also the hardware I2C1 pins (AF4), if this driver is ever replaced.
//   PC15 (J6 pin 14) did not work: no device answered there.
//   This bus is separate from the LCD's (PA8/PA12): the LCD backpack pulls
//   its lines up to 5 V, which the BMI160 can't take.
//   BMI160 CS   -> 3.3 V   (selects I2C at power-up, data sheet 3.2.1)
//   BMI160 SAO  -> GND     (I2C address 0x68; to 3.3 V for 0x69)
//   BMI160 3V3  -> 3.3 V, GND -> GND
//   4.7 kOhm pull-ups from SCL and SDA to 3.3 V if the breakout has none.
//   INT1/INT2 and the bottom row (OCS, SCX, SDX) are not used.

#ifndef IMU_H
#define IMU_H

#include <stdint.h>

// 0 = IMU disabled for now: imuInit() skips the sensor and returns 0, so the
// game runs with no swing/aim misfires, no angles and no motion lock.
// Set back to 1 to turn it on again.
#define IMU_ENABLED   0

#define IMU_SCL_PIN   PB6
#define IMU_SDA_PIN   PB7
#define IMU_I2C_ADDR  0x68    // 0x69 if SAO is tied to 3.3 V

// Which breakout axis points down the barrel, toward the target (axis
// arrows printed on the breakout, data sheet Figure 42), and its sign:
// +1 if the arrow points at the target, -1 if it points back at you.
// With X pointing up and the board on the side of the gun, the barrel is
// along Y. If the reported elevation goes the wrong way when you aim up,
// flip the sign; if it barely changes, try the other axis.
// Current gun: board on the left side, X up, Y arrow pointing back at the
// shooter (aiming up read negative with +1).
#define IMU_BARREL_AXIS   1   // 0 = X, 1 = Y, 2 = Z
#define IMU_BARREL_SIGN   (-1) // +1 or -1

// Swing measurement window (rotation added up over this long).
#define IMU_SWING_WINDOW_MS 500

// Scoreboard-build motion lock: axes to watch, combine with |.
#define IMU_AXIS_X    0x1
#define IMU_AXIS_Y    0x2
#define IMU_AXIS_Z    0x4
#define IMU_AXES      (IMU_AXIS_Z)

#define IMU_LOCK_DPS    60    // locked above this rate (deg/s)
#define IMU_UNLOCK_DPS  30    // unlocked once the rate stays below this...
#define IMU_UNLOCK_MS  150    // ...for this long
#define IMU_POLL_MS     10    // sensor output rate is 100 Hz

// Finds the BMI160 and starts the gyro and accelerometer. Takes about
// 120 ms. Returns 1 on success. If it fails, everything below reads 0.
int imuInit(void);
int imuPresent(void);

// Call every main-loop pass. Reads the sensor every IMU_POLL_MS (~1.3 ms).
void imuService(uint32_t now_ms);

// Angles in tenths of a degree (e.g. 125 = 12.5 deg), from the latest
// reading (at most IMU_POLL_MS old).
int32_t imuSwingTenths(void);      // rotation in the last IMU_SWING_WINDOW_MS
void    imuSwingReset(void);       // forget earlier motion
int32_t imuElevationTenths(void);  // barrel above (+) / below (-) level
int32_t imuYawTenths(void);        // turned left (+) / right (-) since zero
void    imuYawZero(void);

int     imuLocked(void);           // 1 while a watched axis rotates fast
int16_t imuRateRaw(void);          // largest watched-axis reading, 32.8 LSB/(deg/s)

#endif
