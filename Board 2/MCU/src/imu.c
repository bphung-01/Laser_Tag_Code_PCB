// imu.c
// BMI160 gyro + accelerometer over hardware I2C1. See imu.h.
// Register values: BMI160 data sheet (BST-BMI160-DS000-09).

#include "imu.h"
#include "STM32L432KC_GPIO.h"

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

#define SWING_N (IMU_SWING_WINDOW_MS / IMU_POLL_MS)   // samples in the window

static int      present = 0;
static int16_t  acc[3]  = {0, 0, 0};

// Rotation per sample (millidegrees, per axis) for the last SWING_N samples
static int32_t  swing_buf[SWING_N][3];
static int32_t  swing_sum[3];
static int      swing_idx = 0;
static uint32_t last_poll_ms = 0;
static uint32_t last_sample_ms = 0;
static int      have_sample = 0;

// Microsecond delays (DWT cycle counter)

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

// Hardware I2C1: PB6 = SCL, PB7 = SDA, 100 kHz

#define I2C_TIMING_100K  0x30420F13u   // 100 kHz from the 16 MHz HSI (RM0394)
#define I2C_TIMEOUT_US   2000

// Turns I2C1 off and on again: releases the bus and clears every flag.
static void i2cReset(void) {
    I2C1->CR1 &= ~I2C_CR1_PE;
    (void)I2C1->CR1;                   // PE must stay low for 3 APB cycles
    (void)I2C1->CR1;
    (void)I2C1->CR1;
    I2C1->CR1 |= I2C_CR1_PE;
}

// Waits for `flag` in I2C1->ISR. Returns 0 on a NACK or a timeout.
static int i2cWait(uint32_t flag) {
    uint32_t start = DWT->CYCCNT;
    uint32_t limit = I2C_TIMEOUT_US * (SystemCoreClock / 1000000u);
    while (!(I2C1->ISR & flag)) {
        if (I2C1->ISR & I2C_ISR_NACKF) {
            // No ACK: the hardware sends a STOP by itself
            while (!(I2C1->ISR & I2C_ISR_STOPF) && (DWT->CYCCNT - start) < limit);
            if (!(I2C1->ISR & I2C_ISR_STOPF)) i2cReset();
            I2C1->ICR = I2C_ICR_NACKCF | I2C_ICR_STOPCF;
            return 0;
        }
        if ((DWT->CYCCNT - start) > limit) {
            i2cReset();
            return 0;
        }
    }
    return 1;
}

static int regWrite(uint8_t reg, uint8_t value) {
    I2C1->CR2 = (IMU_I2C_ADDR << 1) | (2u << I2C_CR2_NBYTES_Pos)
              | I2C_CR2_AUTOEND | I2C_CR2_START;
    if (!i2cWait(I2C_ISR_TXIS))  return 0;
    I2C1->TXDR = reg;
    if (!i2cWait(I2C_ISR_TXIS))  return 0;
    I2C1->TXDR = value;
    if (!i2cWait(I2C_ISR_STOPF)) return 0;
    I2C1->ICR = I2C_ICR_STOPCF;
    return 1;
}

// Burst read; the BMI160 increments the register address after each byte.
static int regRead(uint8_t reg, uint8_t *buf, int n) {
    // Send the register address, no STOP...
    I2C1->CR2 = (IMU_I2C_ADDR << 1) | (1u << I2C_CR2_NBYTES_Pos) | I2C_CR2_START;
    if (!i2cWait(I2C_ISR_TXIS)) return 0;
    I2C1->TXDR = reg;
    if (!i2cWait(I2C_ISR_TC))   return 0;

    // ...then a repeated start, read n bytes, STOP
    I2C1->CR2 = (IMU_I2C_ADDR << 1) | ((uint32_t)n << I2C_CR2_NBYTES_Pos)
              | I2C_CR2_RD_WRN | I2C_CR2_AUTOEND | I2C_CR2_START;
    for (int i = 0; i < n; i++) {
        if (!i2cWait(I2C_ISR_RXNE)) return 0;
        buf[i] = (uint8_t)I2C1->RXDR;
    }
    if (!i2cWait(I2C_ISR_STOPF)) return 0;
    I2C1->ICR = I2C_ICR_STOPCF;
    return 1;
}

// Frees the bus if the BMI160 was left holding SDA low after a reset
static void busRecover(void) {
    GPIOB->BSRR = GPIO_BSRR_BS6;
    pinMode(IMU_SCL_PIN, GPIO_OUTPUT);
    pinMode(IMU_SDA_PIN, GPIO_INPUT);
    for (int i = 0; i < 9; i++) {
        GPIOB->BSRR = GPIO_BSRR_BR6; delayUs(5);
        GPIOB->BSRR = GPIO_BSRR_BS6; delayUs(5);
    }
}

static void i2cInit(void) {
    // I2C1 clock: the 16 MHz HSI, so the timing value doesn't depend on SYSCLK
    RCC->CR |= RCC_CR_HSION;
    while (!(RCC->CR & RCC_CR_HSIRDY));
    RCC->CCIPR = (RCC->CCIPR & ~RCC_CCIPR_I2C1SEL) | RCC_CCIPR_I2C1SEL_1;
    RCC->APB1ENR1 |= RCC_APB1ENR1_I2C1EN;

    // PB6/PB7: open drain with weak pull-ups (external pull-ups recommended)
    gpioEnable(GPIO_PORT_B);
    GPIOB->OTYPER |= GPIO_OTYPER_OT6 | GPIO_OTYPER_OT7;
    pinResistor(IMU_SCL_PIN, GPIO_PULL_UP);
    pinResistor(IMU_SDA_PIN, GPIO_PULL_UP);
    busRecover();

    GPIOB->AFR[0] = (GPIOB->AFR[0] & ~(GPIO_AFRL_AFSEL6 | GPIO_AFRL_AFSEL7))
                  | (4u << GPIO_AFRL_AFSEL6_Pos) | (4u << GPIO_AFRL_AFSEL7_Pos);
    pinMode(IMU_SCL_PIN, GPIO_ALT);
    pinMode(IMU_SDA_PIN, GPIO_ALT);

    I2C1->CR1 = 0;
    I2C1->TIMINGR = I2C_TIMING_100K;
    I2C1->CR1 = I2C_CR1_PE;
}

// Integer angle math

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

int imuInit(void) {
#if !IMU_ENABLED
    present = 0;
    return 0;                       // disabled in imu.h: leave the IMU pins alone
#endif
    delayInit();
    delayUs(10000);                 // BMI160 powers up in under 10 ms (2.2)
    i2cInit();

    present = 0;
    have_sample = 0;

    uint8_t id = 0;
    if (!regRead(REG_CHIP_ID, &id, 1)) {
        return 0;
    }
    if (id != CHIP_ID_VALUE) {
        return 0;
    }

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

    // Rotation in millidegrees = raw * dt * 10 / 328 (32.8 LSB per deg/s)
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
}

// Elevation = atan2(gravity along the barrel, the rest)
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

