/*
 * I2C multi-device controller for Raspberry Pi 5.
 *
 * Manages 4 ICs on the same I2C bus:
 *
 *   TCA9535 @ 0x20  — 16-pin digital output  (relays + solenoids)
 *   TCA9535 @ 0x24  — 3 digital outputs + 9 digital inputs
 *   LTC2499 @ 0x14  — 16-channel analog input (pressure, level, temp)
 *   LTC2499 @ 0x16  — 16-channel analog input (reserved)
 *
 * Three threads run concurrently:
 *   1. Digital thread  (20 ms)  — FIR-debounced digital input reads
 *   2. Analog thread   (~90 ms) — pipelined ADC reads, moving average
 *   3. Output loop     (500 ms) — publishes inputs to /run/ files,
 *                                  reads output files, writes I2C
 *
 * All threads share a single pthread_mutex_t to prevent bus collisions.
 */

#include "system.h"
#include "signals.h"
#include "file_io.h"

#include <stdio.h>
#include <stdlib.h>
#include <signal.h>

static I2CSystem *g_sys = NULL;

static void on_signal(int sig)
{
    (void)sig;
    if (g_sys) g_sys->running = 0;
}

int main(void)
{
    I2CSystem sys;

    if (sys_init(&sys) < 0)
        return EXIT_FAILURE;

    sys_configure(&sys);

    /* Create IPC directories under /run/water_project/ */
    if (file_io_create_dirs() < 0) {
        fprintf(stderr, "[" PROG_NAME "] Failed to create IPC directories\n");
        sys_cleanup(&sys);
        return EXIT_FAILURE;
    }

    /* ── Startup banner (only when DEBUG_PRINT is enabled) ── */
    if (DEBUG_PRINT) {
        printf("══════════════════════════════════════════════════════\n");
        printf("         %s\n", PROG_NAME);
        printf("══════════════════════════════════════════════════════\n");
        printf("  TCA9535  0x%02X  |  %2d digital outputs  [%s]\n",
               ADDR_TCA_OUT, 16, TCA_OUT_ENABLED ? "ENABLED" : "DISABLED");
        printf("  TCA9535  0x%02X  |  %2d out + %d in       [%s]\n",
               ADDR_TCA_MIX, 3, NUM_DIGITAL_INPUTS,
               TCA_MIX_ENABLED ? "ENABLED" : "DISABLED");
        printf("  LTC2499  0x%02X  |  %2d analog inputs    [%s]\n",
               ADDR_ADC_1, NUM_ANALOG_INPUTS,
               ADC1_ENABLED ? "ENABLED" : "DISABLED");
        printf("  LTC2499  0x%02X  |  %2d analog (reserved)[%s]\n",
               ADDR_ADC_2, LTC2499_NUM_CHANNELS,
               ADC2_ENABLED ? "ENABLED" : "DISABLED");
        printf("──────────────────────────────────────────────────────\n");
        printf("  IPC base      |  %s\n", SHM_BASE);
        printf("  Output loop   |  %d ms\n", OUTPUT_PERIOD_US / 1000);
        printf("  Debug print   |  every %d s\n",
               (OUTPUT_PERIOD_US / 1000) * DEBUG_PRINT_INTERVAL / 1000);
        printf("  Signals       |  %d AI  %d DI  %d DO\n",
               NUM_ANALOG_INPUTS, NUM_DIGITAL_INPUTS, NUM_DIGITAL_OUTPUTS);
        printf("══════════════════════════════════════════════════════\n");
        printf("  Press Ctrl+C to stop\n");
        printf("══════════════════════════════════════════════════════\n\n");
    }

    g_sys = &sys;
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    sys_run(&sys);

    if (DEBUG_PRINT)
        printf("\n[" PROG_NAME "] All outputs set to LOW. Exiting.\n");
    sys_cleanup(&sys);
    return EXIT_SUCCESS;
}
