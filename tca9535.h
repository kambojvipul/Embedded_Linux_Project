/*
 * TCA9535PW — 16-bit I2C GPIO expander driver.
 *
 * The TCA9535 has two 8-bit ports (Port 0 and Port 1).
 * Each pin can be individually configured as input or output
 * via the configuration registers.
 *
 * Register map:
 *   0x00 / 0x01  — Input  Port 0 / 1  (read current pin levels)
 *   0x02 / 0x03  — Output Port 0 / 1  (set output pin levels)
 *   0x04 / 0x05  — Polarity Inversion  (not used here)
 *   0x06 / 0x07  — Configuration 0 / 1 (0 = output, 1 = input)
 *
 * All functions expect the caller to hold the bus mutex.
 */

#ifndef TCA9535_H
#define TCA9535_H

#include <stdint.h>

/* ── TCA9535 register addresses ──────────────────────────── */
#define TCA9535_REG_INPUT_0   0x00
#define TCA9535_REG_OUTPUT_0  0x02
#define TCA9535_REG_CONFIG_0  0x06

/*
 * Configures a TCA9535: sets pin directions and clears outputs.
 *
 * Writes:
 *   1. Config registers (0x06, 0x07) — each pin as input or output
 *   2. Output registers (0x02, 0x03) — all outputs to LOW
 *
 * Returns 0 on success, -1 on error.
 */
int tca9535_configure(int fd, uint16_t address,
                      uint8_t cfg_port0, uint8_t cfg_port1);

/*
 * Reads both input port registers (port 0 and port 1).
 *
 * On success: *port0 and *port1 contain the pin levels, returns 0.
 * On failure: returns -1.
 */
int tca9535_read_inputs(int fd, uint16_t address,
                        uint8_t *port0, uint8_t *port1);

/*
 * Writes output values to port 0 and port 1 in one transaction.
 * The TCA9535 auto-increments the register pointer.
 *
 * Returns 0 on success, -1 on error.
 */
int tca9535_write_outputs(int fd, uint16_t address,
                          uint8_t port0, uint8_t port1);

/*
 * Extracts the 11 input bits from a TCA9535 configured with
 * P0.0–P0.4 as outputs and P0.5–P0.7 + P1.0–P1.7 as inputs.
 *
 * Mapping:
 *   result bit  0     = P0.5
 *   result bit  1     = P0.6
 *   result bit  2     = P0.7
 *   result bits 3–10  = P1.0–P1.7
 */
uint16_t tca9535_extract_11_inputs(uint8_t port0, uint8_t port1);

#endif /* TCA9535_H */
