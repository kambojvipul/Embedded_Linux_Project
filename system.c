/*
 * System orchestration — owns the I2C bus and spawns all threads
 * (implementation).
 *
 * Three concurrent activities:
 *   1. digital_thread  — 20 ms FIR-filtered digital input reads
 *   2. analog_thread   — pipelined ADC reads with moving average
 *   3. output_loop     — 500 ms: publish inputs to files,
 *                         read output files, write outputs to I2C
 */

#include "system.h"
#include "tca9535.h"
#include "ltc2499.h"
#include "signals.h"
#include "filter.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>

/* ═══════════════════════════════════════════════════════════
 *  Timing helpers
 * ═══════════════════════════════════════════════════════════ */

static long elapsed_us(const struct timespec *start)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (now.tv_sec - start->tv_sec) * 1000000L +
           (now.tv_nsec - start->tv_nsec) / 1000L;
}

static void sleep_us(long us)
{
    if (us <= 0) return;
    struct timespec ts = { us / 1000000, (us % 1000000) * 1000 };
    nanosleep(&ts, NULL);
}

/* ═══════════════════════════════════════════════════════════
 *  System init / cleanup / configure
 * ═══════════════════════════════════════════════════════════ */

int sys_init(I2CSystem *sys)
{
    memset(sys, 0, sizeof(*sys));

    sys->fd = open(I2C_BUS, O_RDWR);
    if (sys->fd < 0) {
        perror("[" PROG_NAME "] open " I2C_BUS);
        return -1;
    }

    pthread_mutex_init(&sys->bus_mtx, NULL);
    pthread_mutex_init(&sys->data_mtx, NULL);
    sys->running = 1;
    return 0;
}

void sys_cleanup(I2CSystem *sys)
{
    if (sys->fd >= 0) close(sys->fd);
    pthread_mutex_destroy(&sys->bus_mtx);
    pthread_mutex_destroy(&sys->data_mtx);
}

void sys_configure(I2CSystem *sys)
{
    pthread_mutex_lock(&sys->bus_mtx);

    if (TCA_OUT_ENABLED) {
        if (tca9535_configure(sys->fd, ADDR_TCA_OUT, 0x00, 0x00) < 0)
            fprintf(stderr, "[" PROG_NAME "] TCA9535 @ 0x%02X configure failed\n",
                    ADDR_TCA_OUT);
    }

    if (TCA_MIX_ENABLED) {
        if (tca9535_configure(sys->fd, ADDR_TCA_MIX,
                              MIX_CFG_P0, MIX_CFG_P1) < 0)
            fprintf(stderr, "[" PROG_NAME "] TCA9535 @ 0x%02X configure failed\n",
                    ADDR_TCA_MIX);
    }

    if (ADC1_ENABLED) {
        if (ltc2499_init_conversion(sys->fd, ADDR_ADC_1) < 0)
            fprintf(stderr, "[" PROG_NAME "] LTC2499 @ 0x%02X init failed\n",
                    ADDR_ADC_1);
    }

    if (ADC2_ENABLED) {
        if (ltc2499_init_conversion(sys->fd, ADDR_ADC_2) < 0)
            fprintf(stderr, "[" PROG_NAME "] LTC2499 @ 0x%02X init failed\n",
                    ADDR_ADC_2);
    }

    pthread_mutex_unlock(&sys->bus_mtx);
}

/* ═══════════════════════════════════════════════════════════
 *  Digital input thread — 20 ms loop
 *
 *  Reads the input pins from TCA9535 @ 0x24, feeds them
 *  through the FIR debounce filter, then maps the filtered
 *  bits to named DigitalInputs signals.
 * ═══════════════════════════════════════════════════════════ */

void *digital_thread(void *arg)
{
    I2CSystem *sys = (I2CSystem *)arg;

    if (!TCA_MIX_ENABLED)
        return NULL;

    DigitalFir fir;
    digital_fir_init(&fir);

    while (sys->running) {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);

        uint8_t p0, p1;
        int ok;

        pthread_mutex_lock(&sys->bus_mtx);
        ok = tca9535_read_inputs(sys->fd, ADDR_TCA_MIX, &p0, &p1);
        pthread_mutex_unlock(&sys->bus_mtx);

        if (ok == 0) {
            uint16_t raw = tca9535_extract_11_inputs(p0, p1);
            digital_fir_push(&fir, raw);
            uint16_t filtered = digital_fir_read(&fir);

            DigitalInputs din;
            signals_extract_din(&din, filtered);

            pthread_mutex_lock(&sys->data_mtx);
            sys->readings.din = din;
            pthread_mutex_unlock(&sys->data_mtx);
        } else {
            fprintf(stderr, "[" PROG_NAME "] digital read error on 0x%02X\n",
                    ADDR_TCA_MIX);
        }

        sleep_us(DIGITAL_PERIOD_US - elapsed_us(&ts));
    }
    return NULL;
}

/* ═══════════════════════════════════════════════════════════
 *  Analog input thread — ~90 ms per channel
 *
 *  Pipelines conversions across both LTC2499s:
 *    1. Lock the bus briefly to read previous result and
 *       start the next channel conversion (for both ADCs)
 *    2. Release the bus lock
 *    3. Wait ~90 ms for the conversion to complete
 *    4. After a full 16-channel sweep, push raw readings into
 *       the moving average filter, convert ADC1 to named
 *       signals with multiplier scaling, and update shared state
 * ═══════════════════════════════════════════════════════════ */

void *analog_thread(void *arg)
{
    I2CSystem *sys = (I2CSystem *)arg;

    if (!ADC1_ENABLED && !ADC2_ENABLED)
        return NULL;

    AnalogAverage avg1, avg2;
    analog_avg_init(&avg1);
    analog_avg_init(&avg2);

    double sweep1[LTC2499_NUM_CHANNELS] = {0};
    double sweep2[LTC2499_NUM_CHANNELS] = {0};

    int ch = 0;

    sleep_us(LTC2499_CONVERSION_US);

    while (sys->running) {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);

        int next_ch = (ch + 1) % LTC2499_NUM_CHANNELS;

        uint32_t code1 = 0, code2 = 0;
        int ok1 = -1, ok2 = -1;

        pthread_mutex_lock(&sys->bus_mtx);
        if (ADC1_ENABLED)
            ok1 = ltc2499_read_and_start_next(sys->fd, ADDR_ADC_1,
                                              next_ch, &code1);
        if (ADC2_ENABLED)
            ok2 = ltc2499_read_and_start_next(sys->fd, ADDR_ADC_2,
                                              next_ch, &code2);
        pthread_mutex_unlock(&sys->bus_mtx);

        if (ADC1_ENABLED) {
            if (ok1 == 0)
                sweep1[ch] = (double)code1;
            else
                fprintf(stderr, "[" PROG_NAME "] adc1 ch%d read error\n", ch);
        }

        if (ADC2_ENABLED) {
            if (ok2 == 0)
                sweep2[ch] = (double)code2;
            else
                fprintf(stderr, "[" PROG_NAME "] adc2 ch%d read error\n", ch);
        }

        if (ch == LTC2499_NUM_CHANNELS - 1) {
            double out1[LTC2499_NUM_CHANNELS];
            double out2[LTC2499_NUM_CHANNELS];

            if (ADC1_ENABLED) {
                analog_avg_push_sweep(&avg1, sweep1);
                analog_avg_read(&avg1, out1);
            }
            if (ADC2_ENABLED) {
                analog_avg_push_sweep(&avg2, sweep2);
                analog_avg_read(&avg2, out2);
            }

            pthread_mutex_lock(&sys->data_mtx);
            if (ADC1_ENABLED)
                signals_convert_analog(&sys->readings.analog, out1);
            if (ADC2_ENABLED)
                memcpy(sys->readings.adc2_raw, out2, sizeof(out2));
            pthread_mutex_unlock(&sys->data_mtx);
        }

        ch = next_ch;
        sleep_us(LTC2499_CONVERSION_US - elapsed_us(&ts));
    }
    return NULL;
}

/* ═══════════════════════════════════════════════════════════
 *  Output loop — 500 ms, runs on main thread
 *
 *  Each tick:
 *    1. Snapshot input signals and publish to /run/ files
 *    2. Read output signals from /run/ files
 *    3. Pack outputs and write to I2C
 *    4. Every 4th tick (2 s): debug print all signals
 * ═══════════════════════════════════════════════════════════ */

static void output_loop(I2CSystem *sys)
{
    int print_counter = 0;
    int wait_counter  = 0;

    while (sys->running) {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);

        /* ── 1. Snapshot input signals ────────────────── */
        AnalogInputs  analog;
        DigitalInputs din;

        pthread_mutex_lock(&sys->data_mtx);
        analog = sys->readings.analog;
        din    = sys->readings.din;
        pthread_mutex_unlock(&sys->data_mtx);

        /* ── 2. Publish inputs to /run/ files ─────────── */
        if (ADC1_ENABLED)
            signals_publish_analog_in(&analog);

        if (TCA_MIX_ENABLED)
            signals_publish_digital_in(&din);

        /* ── 3. Read output signals from /run/ files ──── */
        DigitalOutputs dout;

        pthread_mutex_lock(&sys->data_mtx);
        dout = sys->readings.dout;
        pthread_mutex_unlock(&sys->data_mtx);

        int missing = signals_read_digital_out(&dout);

        /* Print waiting message every 1 s (every 2nd tick) */
        if (missing > 0 && ++wait_counter >= 2) {
            wait_counter = 0;
            printf("[" PROG_NAME "] waiting for output file creation"
                   " (%d/%d missing)\n", missing, NUM_DIGITAL_OUTPUTS);
        }

        pthread_mutex_lock(&sys->data_mtx);
        sys->readings.dout = dout;
        pthread_mutex_unlock(&sys->data_mtx);

        /* ── 4. Write output signals to I2C bus ───────── */
        pthread_mutex_lock(&sys->bus_mtx);
        if (TCA_OUT_ENABLED) {
            uint8_t p0, p1;
            signals_pack_dout_0x20(&dout, &p0, &p1);
            tca9535_write_outputs(sys->fd, ADDR_TCA_OUT, p0, p1);
        }
        if (TCA_MIX_ENABLED) {
            uint8_t p0;
            signals_pack_dout_0x24(&dout, &p0);
            tca9535_write_outputs(sys->fd, ADDR_TCA_MIX, p0, 0x00);
        }
        pthread_mutex_unlock(&sys->bus_mtx);

        /* ── 5. Debug print every 2 seconds ───────────── */
        if (DEBUG_PRINT && ++print_counter >= DEBUG_PRINT_INTERVAL) {
            print_counter = 0;

            printf("══════════════════════════════════════════════════════\n");

            if (ADC1_ENABLED)
                signals_print_analog_in(&analog);

            if (TCA_MIX_ENABLED)
                signals_print_digital_in(&din);

            if (TCA_OUT_ENABLED || TCA_MIX_ENABLED)
                signals_print_digital_out(&dout);

            printf("══════════════════════════════════════════════════════\n\n");
        }

        sleep_us(OUTPUT_PERIOD_US - elapsed_us(&ts));
    }
}

/* ═══════════════════════════════════════════════════════════
 *  sys_run — spawns threads, runs output loop, joins threads
 * ═══════════════════════════════════════════════════════════ */

void sys_run(I2CSystem *sys)
{
    pthread_t dig_tid;
    pthread_create(&dig_tid, NULL, digital_thread, sys);

    pthread_t adc_tid;
    pthread_create(&adc_tid, NULL, analog_thread, sys);

    output_loop(sys);

    pthread_join(dig_tid, NULL);
    pthread_join(adc_tid, NULL);

    /* Turn off all digital outputs before exiting */
    pthread_mutex_lock(&sys->bus_mtx);
    if (TCA_OUT_ENABLED)
        tca9535_write_outputs(sys->fd, ADDR_TCA_OUT, 0x00, 0x00);
    if (TCA_MIX_ENABLED)
        tca9535_write_outputs(sys->fd, ADDR_TCA_MIX, 0x00, 0x00);
    pthread_mutex_unlock(&sys->bus_mtx);
}
