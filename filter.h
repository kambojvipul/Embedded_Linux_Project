/*
 * Noise filters for digital and analog signals.
 *
 * Two filter types:
 *
 *   1. DigitalFir — per-bit majority-vote filter for digital inputs.
 *      Keeps a ring buffer of N samples for each bit. A bit's filtered
 *      output is 1 only if more than N/2 of the last N samples were 1.
 *      This acts as a debounce / glitch filter.
 *
 *   2. AnalogAverage — per-channel moving average for analog readings.
 *      Keeps a ring buffer of N samples (raw ADC codes) per channel.
 *      The filtered output is the arithmetic mean of all samples.
 *      No unit conversion is applied — values are raw ADC codes.
 */

#ifndef FILTER_H
#define FILTER_H

#include <stdint.h>
#include "ltc2499.h"

/* ── Digital FIR (majority-vote debounce) ────────────────── */

#define DIGITAL_FIR_LEN     10   /* samples in the ring buffer         */
#define DIGITAL_CHANNELS    11   /* P0.5–P0.7 + P1.0–P1.7             */
#define DIGITAL_THRESHOLD   5    /* majority vote: FIR_LEN / 2         */

/* One ring buffer for a single digital bit */
typedef struct {
    uint8_t ring[DIGITAL_FIR_LEN];
    int     pos;
    int     cnt;
} BitRing;

/* Complete digital FIR filter (all 11 input channels) */
typedef struct {
    BitRing bits[DIGITAL_CHANNELS];
} DigitalFir;

void     digital_fir_init(DigitalFir *f);
void     digital_fir_push(DigitalFir *f, uint16_t raw_bits);
uint16_t digital_fir_read(const DigitalFir *f);

/* ── Analog moving average ───────────────────────────────── */

#define ANALOG_AVG_LEN      5    /* full sweeps to average over        */

/* One ring buffer for a single analog channel's raw ADC readings */
typedef struct {
    double ring[ANALOG_AVG_LEN];
    int    pos;
    int    cnt;
} AnalogRing;

/* Complete analog average filter for one LTC2499 (16 channels) */
typedef struct {
    AnalogRing channels[LTC2499_NUM_CHANNELS];
} AnalogAverage;

void analog_avg_init      (AnalogAverage *a);
void analog_avg_push_sweep(AnalogAverage *a, const double sweep[LTC2499_NUM_CHANNELS]);
void analog_avg_read      (const AnalogAverage *a, double out[LTC2499_NUM_CHANNELS]);

#endif /* FILTER_H */
