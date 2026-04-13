/*
 * Noise filters for digital and analog signals (implementation).
 */

#include "filter.h"

#include <string.h>

/* ═══════════════════════════════════════════════════════════
 *  Digital FIR (majority-vote debounce)
 * ═══════════════════════════════════════════════════════════ */

void digital_fir_init(DigitalFir *f)
{
    memset(f, 0, sizeof(*f));
}

void digital_fir_push(DigitalFir *f, uint16_t raw)
{
    /* Push each bit into its own ring buffer independently */
    for (int i = 0; i < DIGITAL_CHANNELS; i++) {
        BitRing *b = &f->bits[i];
        b->ring[b->pos] = (raw >> i) & 1;
        b->pos = (b->pos + 1) % DIGITAL_FIR_LEN;
        if (b->cnt < DIGITAL_FIR_LEN)
            b->cnt++;
    }
}

uint16_t digital_fir_read(const DigitalFir *f)
{
    /* A bit is 1 only if more than half of its recent samples were 1 */
    uint16_t out = 0;
    for (int i = 0; i < DIGITAL_CHANNELS; i++) {
        const BitRing *b = &f->bits[i];
        int sum = 0;
        for (int j = 0; j < b->cnt; j++)
            sum += b->ring[j];
        if (sum > DIGITAL_THRESHOLD)
            out |= (1u << i);
    }
    return out;
}

/* ═══════════════════════════════════════════════════════════
 *  Analog moving average
 * ═══════════════════════════════════════════════════════════ */

void analog_avg_init(AnalogAverage *a)
{
    memset(a, 0, sizeof(*a));
}

void analog_avg_push_sweep(AnalogAverage *a, const double sweep[LTC2499_NUM_CHANNELS])
{
    /* Store one complete sweep of 16 raw ADC readings */
    for (int i = 0; i < LTC2499_NUM_CHANNELS; i++) {
        AnalogRing *r = &a->channels[i];
        r->ring[r->pos] = sweep[i];
        r->pos = (r->pos + 1) % ANALOG_AVG_LEN;
        if (r->cnt < ANALOG_AVG_LEN)
            r->cnt++;
    }
}

void analog_avg_read(const AnalogAverage *a, double out[LTC2499_NUM_CHANNELS])
{
    /* Compute the arithmetic mean of all stored readings per channel */
    for (int i = 0; i < LTC2499_NUM_CHANNELS; i++) {
        const AnalogRing *r = &a->channels[i];
        if (r->cnt == 0) {
            out[i] = 0.0;
            continue;
        }
        double sum = 0.0;
        for (int j = 0; j < r->cnt; j++)
            sum += r->ring[j];
        out[i] = sum / r->cnt;
    }
}
