/*
 * Named I/O signal definitions, hardware mapping, and file-based IPC.
 *
 * Maps I2C hardware channels/pins to named process variables:
 *
 *   Analog inputs  — LTC2499 @ 0x14, channels 0–15, scaled by multiplier
 *   Digital inputs — TCA9535 @ 0x24, pins P0.5–P0.7 + P1.0–P1.5
 *   Digital outputs — TCA9535 @ 0x20 (16 pins) + TCA9535 @ 0x24 (P0.0–P0.2)
 *
 * File-based IPC:
 *   Each signal has a file in /run/ for inter-process communication.
 *   Inputs are published (written) by this process.
 *   Outputs are read from files written by other processes.
 */

#ifndef SIGNALS_H
#define SIGNALS_H

#include <stdint.h>

/* ── ADC resolution (2^24) ────────────────────────────── */
#define ADC_RESOLUTION          16777216.0

/* ── Analog multiplier parameters ─────────────────────── *
 * Change these values to match your sensor scaling.       *
 * scaled = (raw_code / ADC_RESOLUTION) * MULTIPLIER       */
#define PRESSURE_MULT           30.0    /* Pressure transducers, CH0–CH3     */
#define KO_TANK_MULT            100.0   /* KO tank continuous float, CH4     */
#define WET_TANK_MULT           100.0   /* Wet solvent tank level, CH5       */
#define TEMP_MULT               500.0   /* All thermocouples, CH6–CH15       */

/* ── Signal counts ────────────────────────────────────── */
#define NUM_ANALOG_INPUTS       16
#define NUM_DIGITAL_INPUTS      9
#define NUM_DIGITAL_OUTPUTS     19

/* ═══════════════════════════════════════════════════════
 *  Signal structs
 * ═══════════════════════════════════════════════════════ */

/* Analog input signals — LTC2499 @ 0x14, ordered by channel */
typedef struct {
    double ai_bed1SolvPresTop;          /* CH0  */
    double ai_bed1SolvPresBottom;       /* CH1  */
    double ai_bed2SolvPresTop;          /* CH2  */
    double ai_bed2SolvPresBottom;       /* CH3  */
    double ai_koTankContinuousFloat;    /* CH4  */
    double ai_wetSolvTankLevel;         /* CH5  */
    double ai_bed1TopSolvTemp;          /* CH6  */
    double ai_bed1BottomSolvTemp;       /* CH7  */
    double ai_bed2TopSolvTemp;          /* CH8  */
    double ai_bed2BottomSolvTemp;       /* CH9  */
    double ai_heaterIn;                 /* CH10 */
    double ai_heaterOut;                /* CH11 */
    double ai_chilledWaterIn;           /* CH12 */
    double ai_chilledWaterOut;          /* CH13 */
    double ai_bed1OilJacket;            /* CH14 */
    double ai_bed2OilJacket;            /* CH15 */
} AnalogInputs;

/* Digital input signals — TCA9535 @ 0x24, values are 0 or 1 */
typedef struct {
    int16_t di_koTankHighSafetyFloat;   /* P0.5 */
    int16_t di_drySolvTank;             /* P0.6 */
    int16_t di_drySolvTankSafety;       /* P0.7 */
    int16_t di_oilExpansionTank;        /* P1.0 */
    int16_t di_gallon55WasteDrum;       /* P1.1 */
    int16_t di_wetSolvTankSafety;       /* P1.2 */
    int16_t di_containmentTray;         /* P1.3 */
    int16_t di_HtrContactorStatusFb;    /* P1.4 */
    int16_t di_MotorContactorStatusFb;  /* P1.5 */
} DigitalInputs;

/* Digital output signals — 16 on TCA9535 @ 0x20 + 3 on TCA9535 @ 0x24 */
typedef struct {
    int16_t do_heaterContactor;         /* 0x20 P0.0 */
    int16_t do_heaterSSR;               /* 0x20 P0.1 */
    int16_t do_oilPumpContactor;        /* 0x20 P0.2 */
    int16_t do_solventWetInoutBed1;     /* 0x20 P0.3 */
    int16_t do_solventWetInoutBed2;     /* 0x20 P0.4 */
    int16_t do_solventPumpToBeds;       /* 0x20 P0.5 */
    int16_t do_solventDryN2Bed1;        /* 0x20 P0.6 */
    int16_t do_solventDryN2Bed2;        /* 0x20 P0.7 */
    int16_t do_solventDryExit;          /* 0x20 P1.0 */
    int16_t do_koTankDrain;             /* 0x20 P1.1 */
    int16_t do_koTankPumpSupply;        /* 0x20 P1.2 */
    int16_t do_venturiAirSupply;        /* 0x20 P1.3 */
    int16_t do_systemVacuumSupply;      /* 0x20 P1.4 */
    int16_t do_koTankVentValve;         /* 0x20 P1.5 */
    int16_t do_bedVentValve;            /* 0x20 P1.6 */
    int16_t do_n2Supply;                /* 0x20 P1.7 */
    int16_t do_oilToBeds;               /* 0x24 P0.0 */
    int16_t do_oilFromBeds;             /* 0x24 P0.1 */
    int16_t do_oilHeatingCoolingValve;  /* 0x24 P0.2 */
} DigitalOutputs;

/* ═══════════════════════════════════════════════════════
 *  Signal file descriptor — maps signal to IPC file paths
 * ═══════════════════════════════════════════════════════ */

typedef struct {
    const char *name;       /* signal name (for debug messages)          */
    const char *file_path;  /* final file path in /run/                  */
    const char *temp_path;  /* temp file path for atomic write (or NULL) */
} SignalFileDesc;

/* File descriptor tables — defined in signals.c */
extern const SignalFileDesc AI_FILES[NUM_ANALOG_INPUTS];
extern const SignalFileDesc DI_FILES[NUM_DIGITAL_INPUTS];
extern const SignalFileDesc DO_FILES[NUM_DIGITAL_OUTPUTS];

/* ═══════════════════════════════════════════════════════
 *  Conversion functions
 * ═══════════════════════════════════════════════════════ */

void signals_convert_analog(AnalogInputs *ai,
                            const double raw_adc[NUM_ANALOG_INPUTS]);

void signals_extract_din(DigitalInputs *di, uint16_t filtered_bits);

void signals_pack_dout_0x20(const DigitalOutputs *dout,
                            uint8_t *port0, uint8_t *port1);

void signals_pack_dout_0x24(const DigitalOutputs *dout, uint8_t *port0);

/* ═══════════════════════════════════════════════════════
 *  File-based IPC — publish inputs, read outputs
 * ═══════════════════════════════════════════════════════ */

/*
 * Publishes all 16 analog input signals to /run/ files.
 * Uses atomic temp+rename. Errors are logged to stderr.
 */
void signals_publish_analog_in(const AnalogInputs *ai);

/*
 * Publishes all 9 digital input signals to /run/ files.
 * Uses atomic temp+rename. Errors are logged to stderr.
 */
void signals_publish_digital_in(const DigitalInputs *di);

/*
 * Reads all 19 digital output signals from /run/ files.
 * On success: updates the corresponding field in dout.
 * On file-not-found: keeps the current value (no error).
 * On parse error: logs to stderr, keeps current value, never crashes.
 *
 * Returns the number of files that were NOT found (0 = all present).
 */
int signals_read_digital_out(DigitalOutputs *dout);

/* ═══════════════════════════════════════════════════════
 *  Print functions — one signal per line
 * ═══════════════════════════════════════════════════════ */

void signals_print_analog_in (const AnalogInputs *ai);
void signals_print_digital_in(const DigitalInputs *di);
void signals_print_digital_out(const DigitalOutputs *dout);

#endif /* SIGNALS_H */
