/*
 * LTC2499CUHF — 24-bit 16-channel delta-sigma ADC driver.
 *
 * The LTC2499 converts one channel at a time. Each conversion takes
 * ~90 ms in 2x speed mode or ~145 ms in 1x mode.
 *
 * Communication protocol (pipelined):
 *   1. Send a 2-byte command: [channel_select, config_byte]
 *      This starts a conversion on the selected channel.
 *   2. Wait for the conversion to complete (~90 ms at 2x speed).
 *   3. Read 4 bytes back — this is the result of the PREVIOUS conversion,
 *      while simultaneously sending the NEXT channel command.
 *
 * The 4-byte ADC result format (MSB first):
 *   Byte 0 [31:24] — includes sign/overflow bits
 *   Byte 1 [23:16]
 *   Byte 2 [15:8]
 *   Byte 3 [7:0]   — lowest nibble is sub-LSB noise
 *
 * This driver returns the raw 24-bit ADC code as a uint32_t
 * (0 to 16,777,215).  Negative readings (SIG bit = 0) are clamped to 0.
 * No voltage/current/unit conversion is applied —
 * the caller decides how to interpret the value.
 *
 * All functions expect the caller to hold the bus mutex.
 */

#ifndef LTC2499_H
#define LTC2499_H

#include <stdint.h>

/* ── LTC2499 constants ───────────────────────────────────── */
#define LTC2499_NUM_CHANNELS    16       /* single-ended channels */
#define LTC2499_CONVERSION_US   90000    /* ~90 ms in 2x speed   */

/*
 * Starts the very first conversion on channel 0 so the pipeline
 * has something to read on the next cycle.
 *
 * Returns 0 on success, -1 on error.
 */
int ltc2499_init_conversion(int fd, uint16_t address);

/*
 * Reads the result of the previously started conversion, while
 * simultaneously commanding the next channel to start converting.
 *
 * On success: *adc_code receives the raw 24-bit value, returns 0.
 * On failure: returns -1.
 */
int ltc2499_read_and_start_next(int fd, uint16_t address,
                                int next_channel, uint32_t *adc_code);

#endif /* LTC2499_H */
