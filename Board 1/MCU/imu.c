// imu.c
// BMI160 gyroscope + accelerometer over software I2C. See imu.h.
//
// Register values from the BMI160 data sheet (BST-BMI160-DS000-09):
//   0x00 CHIP_ID     reads 0xD1                              (2.11.1)
//   0x02 ERR_REG     0 = no configuration error               (2.11.2)
//   0x03 PMU_STATUS  bits 5:4 accel, 3:2 gyro; 01 = normal    (2.11.3)
//   0x0C-0x11        GYR_X, GYR_Y, GYR_Z, LSB first, signed  (2.11.4)
//   0x12-0x17        ACC_X, ACC_Y, ACC_Z, LSB first, signed  (2.11.4)
//   0x40 ACC_CONF    0x28 = normal filter, 100 Hz             (2.11.11)
//   0x41 ACC_RANGE   0x03 = +/-2 g, 16384 LSB/g               (2.11.12)
//   0x42 GYR_CONF    0x28 = normal filter, 100 Hz             (2.11.13)
//   0x43 GYR_RANGE   0x01 = +/-1000 deg/s, 32.8 LSB/(deg/s)   (2.11.14)
//   0x7E CMD         0x11 = accel normal (max 3.8 ms),
//                    0x15 = gyro normal (max 80 ms)           (Table 24)
// Both sensors start in suspend mode, where writes need at least 450 us
// between them (3.2.4). CMD ignores new commands while one is running
// (2.11.38), so each command gets its full time before the next.
//
// The bus runs at about 100 kHz. One read of all six axes (12 bytes) takes
// about 1.3 ms; FIRE/HIT are caught by interrupts and audio runs on DMA, so
// the main loop can afford it.

#include <stdio.h>
#include "imu.h"
#include "STM32L432KC_GPIO.h"

// 1 = at startup, print every I2C address that answers on the IMU pins and
// why imuInit() failed (debug console, same place as the duel results).
#define IMU_DEBUG_PRINT 1

#define REG_CHIP_ID    0x00
#define REG_ERR        0x02
#define REG_PMU_STATUS 0x03
#define REG_GYR_X      0x0C
#define REG_ACC_CONF   0x40
#define REG_ACC_RANGE  0x41
#define REG_GYR_CONF   0x42
#define REG_GYR_RANGE  0x43
#define REG_CMD        0x7E

#define CHIP_ID_VALUE   0xD1
#define CMD_ACC_NORMAL  0x11
#define CMD_GYR_NORMAL  0x15
#define ACC_RANGE_2G    0x03
#define ACC_CONF_100HZ  0x28
#define GYR_RANGE_1000  0x01
#define GYR_CONF_100HZ  0x28
#define LSB_PER_10DPS   328     // 32.8 LSB per deg/s, times 10

#define HALF_BIT_US     5       // 100 kHz SCL

#define SWING_N (IMU_SWING_WINDOW_MS / IMU_POLL_MS)   // samples in the window

static int      present = 0;
static int      locked  = 0;
static int16_t  rate    = 0;
static int16_t  acc[3]  = {0, 0, 0};
static int32_t  yaw_mdeg = 0;          // millidegrees since imuYawZero()

// Rotation per sample (millidegrees, per axis) for the last SWING_N samples
static int32_t  swing_buf[SWING_N][3];
static int32_t  swing_sum[3];
static int      swing_idx = 0;
static uint32_t last_poll_ms = 0;
static uint32_t last_sample_ms = 0;
static int      have_sample = 0;
static uint32_t calm_since_ms = 0;

static GPIO_TypeDef *scl_port, *sda_port;
static uint32_t      scl_mask,  sda_mask;

///////////////////////////////////////////////////////////////////////////////
// Microsecond delays from the Cortex-M4 cycle counter
///////////////////////////////////////////////////////////////////////////////

static void delayInit(void) {
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
}

static void delayUs(uint32_t us) {
    uint32_t start = DWT->CYCCNT;
    uint32_t ticks = us * (SystemCoreClock / 1000000u);
    while ((DWT->CYCCNT - start) < ticks);
}

///////////////////////////////////////////////////////////////////////////////
// Software I2C. Both pins are open drain: writing 1 releases the line and
// the pull-up takes it high, writing 0 pulls it low.
///////////////////////////////////////////////////////////////////////////////

static void sdaHigh(void) { sda_port->BSRR = sda_mask; }
static void sdaLow(void)  { sda_port->BSRR = sda_mask << 16; }
static int  sdaRead(void) { return (sda_port->IDR & sda_mask) != 0; }
static void sclLow(void)  { scl_port->BSRR = scl_mask << 16; }

static void sclHigh(void) {
    scl_port->BSRR = scl_mask;
    // Wait for the line to actually rise (slow pull-up or clock stretching)
    for (int i = 0; i < 1000 && !(scl_port->IDR & scl_mask); i++) delayUs(1);
}

static void i2cStart(void) {        // also works as a repeated start
    sdaHigh();
    sclHigh();
    delayUs(HALF_BIT_US);
    sdaLow();
    delayUs(HALF_BIT_US);
    sclLow();
}

static void i2cStop(void) {
    sdaLow();
    delayUs(HALF_BIT_US);
    sclHigh();
    delayUs(HALF_BIT_US);
    sdaHigh();
    delayUs(HALF_BIT_US);
}

// Sends one byte, MSB first. Returns 1 if the BMI160 acknowledged it.
static int i2cWriteByte(uint8_t byte) {
    for (int i = 7; i >= 0; i--) {
        if (byte & (1u << i)) sdaHigh(); else sdaLow();
        delayUs(HALF_BIT_US);
        sclHigh();
        delayUs(HALF_BIT_US);
        sclLow();
    }
    sdaHigh();                      // release SDA for the ACK bit
    delayUs(HALF_BIT_US);
    sclHigh();
    delayUs(HALF_BIT_US);
    int ack = !sdaRead();
    sclLow();
    return ack;
}

// Reads one byte. ack = 1 asks for another byte, 0 ends the read.
static uint8_t i2cReadByte(int ack) {
    uint8_t byte = 0;
    sdaHigh();
    for (int i = 0; i < 8; i++) {
        delayUs(HALF_BIT_US);
        sclHigh();
        delayUs(HALF_BIT_US);
        byte = (uint8_t)((byte << 1) | sdaRead());
        sclLow();
    }
    if (ack) sdaLow(); else sdaHigh();
    delayUs(HALF_BIT_US);
    sclHigh();
    delayUs(HALF_BIT_US);
    sclLow();
    sdaHigh();
    return byte;
}

// If the MCU reset in the middle of a read, the BMI160 may still be holding
// SDA low. Nine clocks let it finish the byte, then a stop frees the bus.
static void i2cRecover(void) {
    sdaHigh();
    for (int i = 0; i < 9; i++) {
        sclLow();
        delayUs(HALF_BIT_US);
        sclHigh();
        delayUs(HALF_BIT_US);
    }
    i2cStop();
}

static int regWrite(uint8_t reg, uint8_t value) {
    i2cStart();
    int ok = i2cWriteByte(IMU_I2C_ADDR << 1)
          && i2cWriteByte(reg)
          && i2cWriteByte(value);
    i2cStop();
    return ok;
}

// Burst read; the BMI160 increments the register address after each byte.
static int regRead(uint8_t reg, uint8_t *buf, int n) {
    i2cStart();
    int ok = i2cWriteByte(IMU_I2C_ADDR << 1) && i2cWriteByte(reg);
    if (ok) {
        i2cStart();                                   // repeated start
        ok = i2cWriteByte((IMU_I2C_ADDR << 1) | 1);   // read
        if (ok) {
            for (int i = 0; i < n; i++) buf[i] = i2cReadByte(i < n - 1);
        }
    }
    i2cStop();
    return ok;
}

static void pinsInit(void) {
    gpioEnable(gpioPinToPort(IMU_SCL_PIN));
    gpioEnable(gpioPinToPort(IMU_SDA_PIN));

    scl_port = gpioPinToBase(IMU_SCL_PIN);
    sda_port = gpioPinToBase(IMU_SDA_PIN);
    scl_mask = 1u << gpioPinOffset(IMU_SCL_PIN);
    sda_mask = 1u << gpioPinOffset(IMU_SDA_PIN);

    scl_port->OTYPER |= scl_mask;      // open drain
    sda_port->OTYPER |= sda_mask;
    scl_port->BSRR = scl_mask;         // released before becoming outputs
    sda_port->BSRR = sda_mask;
    pinResistor(IMU_SCL_PIN, GPIO_PULL_UP);   // weak; external pull-ups
    pinResistor(IMU_SDA_PIN, GPIO_PULL_UP);   // are still recommended
    pinMode(IMU_SCL_PIN, GPIO_OUTPUT);
    pinMode(IMU_SDA_PIN, GPIO_OUTPUT);
}

///////////////////////////////////////////////////////////////////////////////
// Integer angle math (no floating point, so no FPU or printf-float setup)
///////////////////////////////////////////////////////////////////////////////

static uint32_t isqrt32(uint32_t v) {
    uint32_t r = 0, bit = 1u << 30;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; }
        else              { r >>= 1; }
        bit >>= 2;
    }
    return r;
}

// atan(num/den) in tenths of a degree, for 0 <= num <= den, den > 0.
// atan(x) ~ 45x - x(x-1)(14.02 + 3.80x) degrees; error under 0.1 deg.
static int32_t atanUnitTenths(int64_t num, int64_t den) {
    int64_t x = (num << 16) / den;                  // Q16, 0..65536
    int64_t a = 450 * x;                            // 450x, Q16
    int64_t b = (x * (x - 65536)) >> 16;            // x(x-1), Q16, <= 0
    int64_t c = (1402 * 65536 + 380 * x) / 10;      // 140.2 + 38.0x, Q16
    return (int32_t)((a - ((b * c) >> 16) + 32768) >> 16);
}

// atan2(y, x) in tenths of a degree, -1800..1800.
static int32_t atan2Tenths(int32_t y, int32_t x) {
    int64_t ay = (y < 0) ? -(int64_t)y : y;
    int64_t ax = (x < 0) ? -(int64_t)x : x;
    if (ax == 0 && ay == 0) return 0;
    int32_t a = (ay <= ax) ? atanUnitTenths(ay, ax)
                           : 900 - atanUnitTenths(ax, ay);
    if (x < 0) a = 1800 - a;
    return (y < 0) ? -a : a;
}

///////////////////////////////////////////////////////////////////////////////
// Public functions
///////////////////////////////////////////////////////////////////////////////

#if IMU_DEBUG_PRINT
// Sends each 7-bit address (0x08-0x77) and prints the ones that ACK.
static void i2cScan(void) {
    printf("IMU: scanning I2C, SCL pin %d, SDA pin %d\n", IMU_SCL_PIN, IMU_SDA_PIN);
    printf("IMU: idle lines SCL=%d SDA=%d (both should be 1)\n",
           (scl_port->IDR & scl_mask) != 0, sdaRead());
    int found = 0;
    for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
        i2cStart();
        int ack = i2cWriteByte(addr << 1);
        i2cStop();
        if (ack) {
            printf("IMU: device answered at 0x%X%s\n", addr,
                   addr == 0x68 ? " (BMI160, SAO=GND)" :
                   addr == 0x69 ? " (BMI160, SAO=3.3V: change IMU_I2C_ADDR)" : "");
            found++;
        }
    }
    if (!found) printf("IMU: no device answered (check CS, power, pull-ups, wiring)\n");
}
#endif

int imuInit(void) {
#if !IMU_ENABLED
    present = 0;
    locked  = 0;
    return 0;                       // disabled in imu.h: leave the IMU pins alone
#endif
    delayInit();
    pinsInit();
    delayUs(10000);                 // BMI160 powers up in under 10 ms (2.2)
    i2cRecover();

    present = 0;
    locked  = 0;
    have_sample = 0;

#if IMU_DEBUG_PRINT
    i2cScan();
#endif

    uint8_t id = 0;
    if (!regRead(REG_CHIP_ID, &id, 1)) {
#if IMU_DEBUG_PRINT
        printf("IMU: no ACK at 0x%X\n", IMU_I2C_ADDR);
#endif
        return 0;
    }
    if (id != CHIP_ID_VALUE) {
#if IMU_DEBUG_PRINT
        printf("IMU: chip ID 0x%X, expected 0x%X\n", id, CHIP_ID_VALUE);
#endif
        return 0;
    }
#if IMU_DEBUG_PRINT
    printf("IMU: chip ID 0x%X OK\n", id);
#endif

    // Still in suspend mode here, so leave 1 ms between writes
    regWrite(REG_ACC_RANGE, ACC_RANGE_2G);   delayUs(1000);
    regWrite(REG_ACC_CONF,  ACC_CONF_100HZ); delayUs(1000);
    regWrite(REG_GYR_RANGE, GYR_RANGE_1000); delayUs(1000);
    regWrite(REG_GYR_CONF,  GYR_CONF_100HZ); delayUs(1000);
    regWrite(REG_CMD, CMD_ACC_NORMAL);       delayUs(5000);     // max 3.8 ms
    regWrite(REG_CMD, CMD_GYR_NORMAL);       delayUs(100000);   // max 80 ms

    uint8_t pmu = 0, err = 0;
    if (!regRead(REG_PMU_STATUS, &pmu, 1)) return 0;
    if (!regRead(REG_ERR, &err, 1))        return 0;
#if IMU_DEBUG_PRINT
    printf("IMU: PMU_STATUS 0x%X (want 0x14), ERR 0x%X (want 0x00)\n", pmu, err);
#endif
    if (((pmu >> 4) & 0x3) != 0x1)         return 0;   // accel normal
    if (((pmu >> 2) & 0x3) != 0x1)         return 0;   // gyro normal
    if (err != 0)                          return 0;

    present = 1;
    return 1;
}

int imuPresent(void) { return present; }

void imuService(uint32_t now_ms) {
    if (!present) return;
    if ((now_ms - last_poll_ms) < IMU_POLL_MS) return;
    last_poll_ms = now_ms;

    // GYR_X..Z then ACC_X..Z in one burst (0x0C-0x17)
    uint8_t b[12];
    if (!regRead(REG_GYR_X, b, 12)) return;   // keep last state on a bad read

    int16_t gyr[3];
    for (int i = 0; i < 3; i++) {
        gyr[i] = (int16_t)(b[2 * i]     | (b[2 * i + 1] << 8));
        acc[i] = (int16_t)(b[6 + 2 * i] | (b[6 + 2 * i + 1] << 8));
    }

    // Time since the last sample. deg/s = raw / 32.8, so the rotation over
    // dt ms in millidegrees is raw * dt / 32.8 = raw * dt * 10 / 328.
    uint32_t dt = have_sample ? (now_ms - last_sample_ms) : 0;
    if (dt > 100) dt = 100;              // after a long stall, don't jump
    last_sample_ms = now_ms;
    have_sample = 1;

    // Swing: rotation per axis added up over the last SWING_N samples
    for (int i = 0; i < 3; i++) {
        int32_t inc = (int32_t)(((int64_t)gyr[i] * dt * 10) / LSB_PER_10DPS);
        swing_sum[i] += inc - swing_buf[swing_idx][i];
        swing_buf[swing_idx][i] = inc;
    }
    swing_idx = (swing_idx + 1) % SWING_N;

    // Yaw: rotation about the vertical. The accelerometer gives the "up"
    // direction, so this works however the breakout is mounted:
    // yaw rate = gyro . up / |up|.
    int64_t dot = (int64_t)gyr[0] * acc[0] + (int64_t)gyr[1] * acc[1]
                + (int64_t)gyr[2] * acc[2];
    uint32_t amag = isqrt32((uint32_t)((int32_t)acc[0] * acc[0])
                          + (uint32_t)((int32_t)acc[1] * acc[1])
                          + (uint32_t)((int32_t)acc[2] * acc[2]));
    if (amag > 0) {
        yaw_mdeg += (int32_t)((dot * (int64_t)dt * 10)
                              / ((int64_t)LSB_PER_10DPS * amag));
    }

    // Fastest rotation among the watched axes
    int32_t mag = 0;
    rate = 0;
    for (int axis = 0; axis < 3; axis++) {
        if (!(IMU_AXES & (1 << axis))) continue;
        int32_t m = (gyr[axis] < 0) ? -(int32_t)gyr[axis] : gyr[axis];
        if (m > mag) { mag = m; rate = gyr[axis]; }
    }
    int32_t mag10 = mag * 10;

    if (mag10 > IMU_LOCK_DPS * LSB_PER_10DPS) {
        locked = 1;
        calm_since_ms = now_ms;
    } else if (mag10 > IMU_UNLOCK_DPS * LSB_PER_10DPS) {
        calm_since_ms = now_ms;          // still moving: restart the timer
    } else if (locked && (now_ms - calm_since_ms) >= IMU_UNLOCK_MS) {
        locked = 0;
    }
}

int     imuLocked(void)  { return locked; }
int16_t imuRateRaw(void) { return rate; }

// The accelerometer reads +1 g on an axis pointing up (data sheet 5.2), so
// the barrel's elevation is atan2(up component along the barrel, the rest).
int32_t imuElevationTenths(void) {
    int32_t along = IMU_BARREL_SIGN * (int32_t)acc[IMU_BARREL_AXIS];
    uint32_t rest = 0;
    for (int i = 0; i < 3; i++) {
        if (i != IMU_BARREL_AXIS) rest += (uint32_t)((int32_t)acc[i] * acc[i]);
    }
    return atan2Tenths(along, (int32_t)isqrt32(rest));
}

int32_t imuSwingTenths(void) {
    uint32_t sq = 0;
    for (int i = 0; i < 3; i++) {
        int32_t t = swing_sum[i] / 100;          // millidegrees -> tenths
        sq += (uint32_t)(t * t);
    }
    return (int32_t)isqrt32(sq);
}

void imuSwingReset(void) {
    for (int n = 0; n < SWING_N; n++) {
        swing_buf[n][0] = swing_buf[n][1] = swing_buf[n][2] = 0;
    }
    swing_sum[0] = swing_sum[1] = swing_sum[2] = 0;
    swing_idx = 0;
}

int32_t imuYawTenths(void) { return yaw_mdeg / 100; }
void    imuYawZero(void)   { yaw_mdeg = 0; }
