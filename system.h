/*
 * System orchestration — owns the I2C bus and spawns all threads.
 *
 * Architecture:
 *
 *   ┌──────────────────────────────────────────────────────────┐
 *   │                    Single Process                        │
 *   │                                                          │
 *   │  ┌─────────────────┐  All threads share one bus_mtx      │
 *   │  │  Digital Thread  │  for bus access (no race condition) │
 *   │  │  (20 ms loop)   │  Reads 9 named inputs from 0x24    │
 *   │  │  FIR filter      │                                    │
 *   │  └─────────────────┘                                     │
 *   │                                                          │
 *   │  ┌─────────────────┐                                     │
 *   │  │  Analog Thread   │  Pipelines conversions on both     │
 *   │  │  (~90 ms/chan)   │  LTC2499 (0x14, 0x16)              │
 *   │  │  Moving average  │  16 channels each, scaled output   │
 *   │  └─────────────────┘                                     │
 *   │                                                          │
 *   │  ┌─────────────────┐                                     │
 *   │  │  Output Loop     │  Publishes inputs to /run/ files   │
 *   │  │  (500 ms)        │  Reads output files → I2C write    │
 *   │  │  main thread     │  Debug print every 2 s             │
 *   │  └─────────────────┘                                     │
 *   └──────────────────────────────────────────────────────────┘
 */

#ifndef SYSTEM_H
#define SYSTEM_H

#include <pthread.h>
#include <stdint.h>

#include "filter.h"
#include "ltc2499.h"
#include "signals.h"

/* ── Program name (used in error messages) ───────────────── */
#define PROG_NAME       "i2c_controller"

/* ── Device addresses ────────────────────────────────────── */
#define ADDR_TCA_OUT    0x20   /* TCA9535 #1: all 16 pins = output        */
#define ADDR_TCA_MIX    0x24   /* TCA9535 #2: 3 out + 9 in (+ unused)    */
#define ADDR_ADC_1      0x14   /* LTC2499 #1: 16-channel ADC             */
#define ADDR_ADC_2      0x16   /* LTC2499 #2: 16-channel ADC (reserved)  */

/* ── Device enable/disable flags ─────────────────────────── *
 * Set to 0 to skip that IC during init, communication,      *
 * and display. Allows safely powering down or disconnecting. */
#define TCA_OUT_ENABLED 1      /* Enable TCA9535 #1 (0x20) — 16 outputs  */
#define TCA_MIX_ENABLED 1      /* Enable TCA9535 #2 (0x24) — 3 out+9 in */
#define ADC1_ENABLED    1      /* Enable LTC2499 #1 (0x14)               */
#define ADC2_ENABLED    0      /* Enable LTC2499 #2 (0x16) — reserved    */

/* ── Debug print flag ────────────────────────────────────── *
 * Set to 1 to print all signal values to the terminal       *
 * every DEBUG_PRINT_INTERVAL iterations. Set to 0 for       *
 * silent operation (file IPC and I2C still run normally).    */
#define DEBUG_PRINT             1

/* Print every N output-loop iterations (N × 500 ms = 2 s)  */
#define DEBUG_PRINT_INTERVAL    4

/* ── Pin configuration for TCA9535 @ 0x24 ──────────────── */
#define MIX_CFG_P0      0xE0   /* P0.0–P0.4 = out, P0.5–P0.7 = in      */
#define MIX_CFG_P1      0xFF   /* P1 = all input                        */

/* ── Timing (microseconds) ───────────────────────────────── */
#define DIGITAL_PERIOD_US   20000     /* 20 ms   */
#define OUTPUT_PERIOD_US    500000    /* 500 ms  */

/* Number of raw packed input bits from tca9535_extract_11_inputs */
#define NUM_RAW_DIG_BITS    11

/* ── I2C bus path ────────────────────────────────────────── */
#define I2C_BUS             "/dev/i2c-1"

/*
 * Shared signal state between threads.
 * Protected by data_mtx so the output loop gets a consistent snapshot.
 */
typedef struct {
    AnalogInputs   analog;      /* scaled analog values from ADC1 (0x14)  */
    DigitalInputs  din;         /* filtered digital inputs from 0x24      */
    DigitalOutputs dout;        /* current output states (0x20 + 0x24)    */
    double         adc2_raw[LTC2499_NUM_CHANNELS]; /* raw ADC2 (reserved) */
} SharedReadings;

/*
 * Main system context — holds the I2C file descriptor, mutexes,
 * filters, shared signal state, and the running flag.
 */
typedef struct {
    int              fd;            /* /dev/i2c-1 file descriptor         */
    pthread_mutex_t  bus_mtx;       /* guards all I2C bus access          */
    pthread_mutex_t  data_mtx;      /* guards SharedReadings              */
    SharedReadings   readings;
    volatile int     running;       /* set to 0 by signal handler         */
} I2CSystem;

/* ── System lifecycle ────────────────────────────────────── */
int  sys_init     (I2CSystem *sys);
void sys_cleanup  (I2CSystem *sys);
void sys_configure(I2CSystem *sys);
void sys_run      (I2CSystem *sys);

/* ── Thread entry points ─────────────────────────────────── */
void *digital_thread(void *arg);
void *analog_thread (void *arg);

#endif /* SYSTEM_H */
