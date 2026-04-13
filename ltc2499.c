/*
 * LTC2499CUHF — 24-bit 16-channel delta-sigma ADC driver (implementation).
 *
 * Uses raw ioctl(I2C_SLAVE) + read()/write() system calls.
 *
 * All functions expect the caller to hold the bus mutex.
 */

#include "ltc2499.h"

#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>

/* ── Config byte: 2x speed mode (bit 3 set), single-ended ── */
#define CONFIG_2X   (0x80 | 0x08)   /* 0x88 */

/*
 * Channel select bytes for single-ended channels 0–15.
 * Follow the LTC2499 datasheet Table 2 encoding:
 *   bit 7   = 1 (single-ended)
 *   bit 6–4 = channel address high bits
 *   bit 3   = odd/even channel select
 *   bit 2–1 = channel address low bits
 *   bit 0   = sign (0 for positive)
 */
static const uint8_t CHANNEL_CMD[LTC2499_NUM_CHANNELS] = {
    0xB0, /* CH0  */  0xB8, /* CH1  */
    0xB1, /* CH2  */  0xB9, /* CH3  */
    0xB2, /* CH4  */  0xBA, /* CH5  */
    0xB3, /* CH6  */  0xBB, /* CH7  */
    0xB4, /* CH8  */  0xBC, /* CH9  */
    0xB5, /* CH10 */  0xBD, /* CH11 */
    0xB6, /* CH12 */  0xBE, /* CH13 */
    0xB7, /* CH14 */  0xBF, /* CH15 */
};

/* ── I2C helper: set slave address ───────────────────────── */

static int set_slave(int fd, uint16_t address)
{
    return ioctl(fd, I2C_SLAVE, address) < 0 ? -1 : 0;
}

/*
 * Extracts the 24-bit ADC code from the 4-byte raw response.
 *
 * The LTC2499 outputs a 32-bit value (see datasheet Table 1):
 *   - Bit  31      (SIG): 1 = positive/zero input, 0 = negative input
 *   - Bit  30      (MSB): together with SIG indicates over/underrange
 *   - Bits [29:6]  24-bit conversion result (two's complement with MSB)
 *   - Bits [5:0]   sub-LSB (noise/extended resolution)
 *
 * SIG=1, MSB=0: normal positive   (0 to +FS-1LSB)
 * SIG=1, MSB=1: positive overrange (VIN >= +FS), bits 29-6 = 0
 * SIG=0, MSB=1: normal negative   (-FS to -1LSB)
 * SIG=0, MSB=0: negative underrange (VIN < -FS)
 *
 * Negative values (SIG=0) are clamped to 0.
 * Positive values are returned as a 24-bit unsigned integer (0 to 16,777,215).
 */
static uint32_t extract_adc_code(const uint8_t raw[4])
{
    uint32_t word = ((uint32_t)raw[0] << 24)
                  | ((uint32_t)raw[1] << 16)
                  | ((uint32_t)raw[2] << 8)
                  |  (uint32_t)raw[3];

    /* Bit 31 (SIG) = 0 means negative input, clamp to 0 */
    if (!(word & 0x80000000u))
        return 0;

    return (word & 0x3FFFFFF0u) >> 6;
}

/* ── Public API ──────────────────────────────────────────── */

int ltc2499_init_conversion(int fd, uint16_t address)
{
    if (set_slave(fd, address) < 0) return -1;

    /* Send [channel_0_select, config_2x_speed] to kick off
     * the first conversion on channel 0. */
    uint8_t cmd[2] = { CHANNEL_CMD[0], CONFIG_2X };
    return (write(fd, cmd, 2) == 2) ? 0 : -1;
}

int ltc2499_read_and_start_next(int fd, uint16_t address,
                                int next_channel, uint32_t *adc_code)
{
    /*
     * Must use I2C_RDWR for a combined write+read with a REPEATED START.
     *
     * With separate write()/read() calls, a STOP is sent after the write,
     * which immediately starts a new conversion on the LTC2499. The device
     * then NACKs the subsequent read because it's busy converting.
     *
     * A repeated start keeps the bus held, so the device clocks out the
     * previous result before the STOP triggers the next conversion.
     */
    uint8_t cmd[2] = { CHANNEL_CMD[next_channel], CONFIG_2X };
    uint8_t raw[4] = {0};

    struct i2c_msg msgs[2] = {
        { .addr = address, .flags = 0,        .len = 2, .buf = cmd },
        { .addr = address, .flags = I2C_M_RD, .len = 4, .buf = raw },
    };
    struct i2c_rdwr_ioctl_data rdwr = { .msgs = msgs, .nmsgs = 2 };

    if (ioctl(fd, I2C_RDWR, &rdwr) < 0)
        return -1;

    *adc_code = extract_adc_code(raw);
    return 0;
}
