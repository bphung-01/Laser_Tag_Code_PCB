// imu.h
// BMI160 gyroscope + accelerometer on a software (bit-banged) I2C bus.
//   - imuSwingTenths(): how far the gun rotated in the last
//     IMU_SWING_WINDOW_MS, any direction (duel: a big swing before DRAW is a
//     misfire).
//   - imuElevationTenths(): how far the barrel points above (+) or below (-)
//     level, from gravity (duel: aiming too high or low is a misfire).
//
// Pins and wiring: see the PINOUT file in Readme Files.

#ifndef IMU_H
#define IMU_H

#include <stdint.h>

// 0 = IMU disabled for now: imuInit() skips the sensor and returns 0, so the
// duel runs with no swing/aim misfires and no angles.
// Set back to 1 to turn it on again.
#define IMU_ENABLED   0

#define IMU_SCL_PIN   PB6
#define IMU_SDA_PIN   PB7
#define IMU_I2C_ADDR  0x68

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

#endif
