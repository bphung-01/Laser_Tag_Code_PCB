// imu.h
// BMI160 gyro + accelerometer on hardware I2C1. Gives the gun's swing and
// barrel angle for the duel's misfire checks.

#ifndef IMU_H
#define IMU_H

#include <stdint.h>

#define IMU_ENABLED   0      // 0 = IMU off (no swing/aim misfires), 1 = on

#define IMU_SCL_PIN   PB6    // I2C1 pins, fixed
#define IMU_SDA_PIN   PB7
#define IMU_I2C_ADDR  0x68

// Sensor axis along the barrel, and +1/-1 if its arrow points at/away from
// the target. Current gun: Y arrow points back at the shooter, X down.
#define IMU_BARREL_AXIS   1    // 0 = X, 1 = Y, 2 = Z
#define IMU_BARREL_SIGN   (-1)

#define IMU_SWING_WINDOW_MS 500   // swing is measured over this long
#define IMU_POLL_MS          10   // sensor runs at 100 Hz

// Starts the sensor (~120 ms). Returns 1 if found.
int imuInit(void);
int imuPresent(void);

// Call every main-loop pass.
void imuService(uint32_t now_ms);

// Angles in tenths of a degree (125 = 12.5 deg)
int32_t imuSwingTenths(void);      // rotation in the last IMU_SWING_WINDOW_MS
void    imuSwingReset(void);       // forget earlier motion
int32_t imuElevationTenths(void);  // barrel above (+) / below (-) level

#endif
