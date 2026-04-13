/*
 * TCA9535PW — 16-bit I2C GPIO expander driver (implementation).
 *
 * Uses raw ioctl(I2C_SLAVE) + read()/write() system calls
 * to communicate over /dev/i2c-1 on the Raspberry Pi.
 *
 * All functions expect the caller to hold the bus mutex.
 */

#include "tca9535.h"

#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/i2c-dev.h>

/* ── I2C helper: set slave address ───────────────────────── */

static int set_slave(int fd, uint16_t address)
{
    return ioctl(fd, I2C_SLAVE, address) < 0 ? -1 : 0;
}

/* ── Public API ──────────────────────────────────────────── */

int tca9535_configure(int fd, uint16_t address,
                      uint8_t cfg_port0, uint8_t cfg_port1)
{
    if (set_slave(fd, address) < 0) return -1;

    /* Write both config registers in one 3-byte transaction:
     * [REG_CONFIG_0, port0_cfg, port1_cfg]
     * The TCA9535 auto-increments the register pointer. */
    uint8_t cfg_buf[3] = { TCA9535_REG_CONFIG_0, cfg_port0, cfg_port1 };
    if (write(fd, cfg_buf, 3) != 3) return -1;

    /* Clear all output pins to LOW */
    uint8_t out_buf[3] = { TCA9535_REG_OUTPUT_0, 0x00, 0x00 };
    if (write(fd, out_buf, 3) != 3) return -1;

    return 0;
}

int tca9535_read_inputs(int fd, uint16_t address,
                        uint8_t *port0, uint8_t *port1)
{
    if (set_slave(fd, address) < 0) return -1;

    /* Send the register address, then read 2 bytes back
     * (port 0 and port 1) via I2C repeated-START. */
    uint8_t reg = TCA9535_REG_INPUT_0;
    if (write(fd, &reg, 1) != 1) return -1;

    uint8_t buf[2];
    if (read(fd, buf, 2) != 2) return -1;

    *port0 = buf[0];
    *port1 = buf[1];
    return 0;
}

int tca9535_write_outputs(int fd, uint16_t address,
                          uint8_t port0, uint8_t port1)
{
    if (set_slave(fd, address) < 0) return -1;

    /* 3-byte write: [register, port0_value, port1_value] */
    uint8_t buf[3] = { TCA9535_REG_OUTPUT_0, port0, port1 };
    return (write(fd, buf, 3) == 3) ? 0 : -1;
}

uint16_t tca9535_extract_11_inputs(uint8_t port0, uint8_t port1)
{
    /* Shift port0 right by 5 to get P0.5–P0.7 into bits 0–2,
     * then place all 8 bits of port1 into bits 3–10. */
    return ((port0 >> 5) & 0x07) | ((uint16_t)port1 << 3);
}
