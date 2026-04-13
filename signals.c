/*
 * Named I/O signal conversion, file-based IPC, and printing
 * (implementation).
 */

#include "signals.h"
#include "file_io.h"
#include "system.h"

#include <stdio.h>
#include <time.h>

/* ═══════════════════════════════════════════════════════
 *  Multiplier lookup table — indexed by ADC channel 0–15
 * ═══════════════════════════════════════════════════════ */
static const double CHANNEL_MULTIPLIER[NUM_ANALOG_INPUTS] = {
    PRESSURE_MULT,  /* CH0  — ai_bed1SolvPresTop       */
    PRESSURE_MULT,  /* CH1  — ai_bed1SolvPresBottom     */
    PRESSURE_MULT,  /* CH2  — ai_bed2SolvPresTop        */
    PRESSURE_MULT,  /* CH3  — ai_bed2SolvPresBottom     */
    KO_TANK_MULT,   /* CH4  — ai_koTankContinuousFloat  */
    WET_TANK_MULT,  /* CH5  — ai_wetSolvTankLevel       */
    TEMP_MULT,      /* CH6  — ai_bed1TopSolvTemp        */
    TEMP_MULT,      /* CH7  — ai_bed1BottomSolvTemp     */
    TEMP_MULT,      /* CH8  — ai_bed2TopSolvTemp        */
    TEMP_MULT,      /* CH9  — ai_bed2BottomSolvTemp     */
    TEMP_MULT,      /* CH10 — ai_heaterIn               */
    TEMP_MULT,      /* CH11 — ai_heaterOut              */
    TEMP_MULT,      /* CH12 — ai_chilledWaterIn         */
    TEMP_MULT,      /* CH13 — ai_chilledWaterOut        */
    TEMP_MULT,      /* CH14 — ai_bed1OilJacket          */
    TEMP_MULT,      /* CH15 — ai_bed2OilJacket          */
};

/* ═══════════════════════════════════════════════════════
 *  Signal name tables — used by print functions
 * ═══════════════════════════════════════════════════════ */

static const char *ANALOG_NAMES[NUM_ANALOG_INPUTS] = {
    "ai_bed1SolvPresTop",       "ai_bed1SolvPresBottom",
    "ai_bed2SolvPresTop",       "ai_bed2SolvPresBottom",
    "ai_koTankContinuousFloat", "ai_wetSolvTankLevel",
    "ai_bed1TopSolvTemp",       "ai_bed1BottomSolvTemp",
    "ai_bed2TopSolvTemp",       "ai_bed2BottomSolvTemp",
    "ai_heaterIn",              "ai_heaterOut",
    "ai_chilledWaterIn",        "ai_chilledWaterOut",
    "ai_bed1OilJacket",         "ai_bed2OilJacket",
};

static const char *DIN_NAMES[NUM_DIGITAL_INPUTS] = {
    "di_koTankHighSafetyFloat", "di_drySolvTank",
    "di_drySolvTankSafety",     "di_oilExpansionTank",
    "di_gallon55WasteDrum",     "di_wetSolvTankSafety",
    "di_containmentTray",       "di_HtrContactorStatusFb",
    "di_MotorContactorStatusFb",
};

static const char *DOUT_NAMES[NUM_DIGITAL_OUTPUTS] = {
    "do_heaterContactor",       "do_heaterSSR",
    "do_oilPumpContactor",      "do_solventWetInoutBed1",
    "do_solventWetInoutBed2",   "do_solventPumpToBeds",
    "do_solventDryN2Bed1",      "do_solventDryN2Bed2",
    "do_solventDryExit",        "do_koTankDrain",
    "do_koTankPumpSupply",      "do_venturiAirSupply",
    "do_systemVacuumSupply",    "do_koTankVentValve",
    "do_bedVentValve",          "do_n2Supply",
    "do_oilToBeds",             "do_oilFromBeds",
    "do_oilHeatingCoolingValve",
};

/* ═══════════════════════════════════════════════════════
 *  File descriptor tables — paths from signal_IO.xlsx
 *
 *  { signal_name, final_file_path, temp_file_path }
 *  temp_path is NULL for output files (we only read them).
 * ═══════════════════════════════════════════════════════ */

const SignalFileDesc AI_FILES[NUM_ANALOG_INPUTS] = {
    /* CH0–CH5: /run/water_project/ai_pres */
    { "ai_bed1SolvPresTop",       DIR_AI_PRES "/file_ai_bed1SolvPresTop",       DIR_AI_PRES "/tp_ai_bed1SolvPresTop.i2c"       },
    { "ai_bed1SolvPresBottom",    DIR_AI_PRES "/file_ai_bed1SolvPresBottom",    DIR_AI_PRES "/tp_ai_bed1SolvPresBottom.i2c"    },
    { "ai_bed2SolvPresTop",       DIR_AI_PRES "/file_ai_bed2SolvPresTop",       DIR_AI_PRES "/tp_ai_bed2SolvPresTop.i2c"       },
    { "ai_bed2SolvPresBottom",    DIR_AI_PRES "/file_ai_bed2SolvPresBottom",    DIR_AI_PRES "/tp_ai_bed2SolvPresBottom.i2c"    },
    { "ai_koTankContinuousFloat", DIR_AI_PRES "/file_ai_koTankContinuousFloat", DIR_AI_PRES "/tp_ai_koTankContinuousFloat.i2c" },
    { "ai_wetSolvTankLevel",      DIR_AI_PRES "/file_ai_wetSolvTankLevel",      DIR_AI_PRES "/tp_ai_wetSolvTankLevel.i2c"      },
    /* CH6–CH15: /run/water_project/ai_temp */
    { "ai_bed1TopSolvTemp",       DIR_AI_TEMP "/file_ai_bed1TopSolvTemp",       DIR_AI_TEMP "/tp_ai_bed1TopSolvTemp.i2c"       },
    { "ai_bed1BottomSolvTemp",    DIR_AI_TEMP "/file_ai_bed1BottomSolvTemp",    DIR_AI_TEMP "/tp_ai_bed1BottomSolvTemp.i2c"    },
    { "ai_bed2TopSolvTemp",       DIR_AI_TEMP "/file_ai_bed2TopSolvTemp",       DIR_AI_TEMP "/tp_ai_bed2TopSolvTemp.i2c"       },
    { "ai_bed2BottomSolvTemp",    DIR_AI_TEMP "/file_ai_bed2BottomSolvTemp",    DIR_AI_TEMP "/tp_ai_bed2BottomSolvTemp.i2c"    },
    { "ai_heaterIn",              DIR_AI_TEMP "/file_ai_heaterIn",              DIR_AI_TEMP "/tp_ai_heaterIn.i2c"              },
    { "ai_heaterOut",             DIR_AI_TEMP "/file_ai_heaterOut",             DIR_AI_TEMP "/tp_ai_heaterOut.i2c"             },
    { "ai_chilledWaterIn",        DIR_AI_TEMP "/file_ai_chilledWaterIn",        DIR_AI_TEMP "/tp_ai_chilledWaterIn.i2c"        },
    { "ai_chilledWaterOut",       DIR_AI_TEMP "/file_ai_chilledWaterOut",       DIR_AI_TEMP "/tp_ai_chilledWaterOut.i2c"       },
    { "ai_bed1OilJacket",         DIR_AI_TEMP "/file_ai_bed1OilJacket",         DIR_AI_TEMP "/tp_ai_bed1OilJacket.i2c"        },
    { "ai_bed2OilJacket",         DIR_AI_TEMP "/file_ai_bed2OilJacket",         DIR_AI_TEMP "/tp_ai_bed2OilJacket.i2c"        },
};

const SignalFileDesc DI_FILES[NUM_DIGITAL_INPUTS] = {
    /* All 9 DI: /run/water_project/di_float */
    { "di_koTankHighSafetyFloat",  DIR_DI_FLOAT "/file_di_koTankHighSafetyFloat",  DIR_DI_FLOAT "/tp_di_koTankHighSafetyFloat.i2c"  },
    { "di_drySolvTank",            DIR_DI_FLOAT "/file_di_drySolvTank",            DIR_DI_FLOAT "/tp_di_drySolvTank.i2c"            },
    { "di_drySolvTankSafety",      DIR_DI_FLOAT "/file_di_drySolvTankSafety",      DIR_DI_FLOAT "/tp_di_drySolvTankSafety.i2c"      },
    { "di_oilExpansionTank",       DIR_DI_FLOAT "/file_di_oilExpansionTank",       DIR_DI_FLOAT "/tp_di_oilExpansionTank.i2c"       },
    { "di_gallon55WasteDrum",      DIR_DI_FLOAT "/file_di_gallon55WasteDrum",      DIR_DI_FLOAT "/tp_di_gallon55WasteDrum.i2c"      },
    { "di_wetSolvTankSafety",      DIR_DI_FLOAT "/file_di_wetSolvTankSafety",      DIR_DI_FLOAT "/tp_di_wetSolvTankSafety.i2c"      },
    { "di_containmentTray",        DIR_DI_FLOAT "/file_di_containmentTray",        DIR_DI_FLOAT "/tp_di_containmentTray.i2c"        },
    { "di_HtrContactorStatusFb",   DIR_DI_FLOAT "/file_di_HtrContactorStatusFb",   DIR_DI_FLOAT "/tp_di_HtrContactorStatusFb.i2c"   },
    { "di_MotorContactorStatusFb", DIR_DI_FLOAT "/file_di_MotorContactorStatusFb", DIR_DI_FLOAT "/tp_di_MotorContactorStatusFb.i2c" },
};

const SignalFileDesc DO_FILES[NUM_DIGITAL_OUTPUTS] = {
    /* 3 relays: /run/water_project/do_relays */
    { "do_heaterContactor",        DIR_DO_RELAYS "/file_do_heaterContactor",        NULL },
    { "do_heaterSSR",              DIR_DO_RELAYS "/file_do_heaterSSR",              NULL },
    { "do_oilPumpContactor",       DIR_DO_RELAYS "/file_do_oilPumpContactor",       NULL },
    /* 16 valves: /run/water_project/do_valves */
    { "do_solventWetInoutBed1",    DIR_DO_VALVES "/file_do_solventWetInoutBed1",    NULL },
    { "do_solventWetInoutBed2",    DIR_DO_VALVES "/file_do_solventWetInoutBed2",    NULL },
    { "do_solventPumpToBeds",      DIR_DO_VALVES "/file_do_solventPumpToBeds",      NULL },
    { "do_solventDryN2Bed1",       DIR_DO_VALVES "/file_do_solventDryN2Bed1",       NULL },
    { "do_solventDryN2Bed2",       DIR_DO_VALVES "/file_do_solventDryN2Bed2",       NULL },
    { "do_solventDryExit",         DIR_DO_VALVES "/file_do_solventDryExit",         NULL },
    { "do_koTankDrain",            DIR_DO_VALVES "/file_do_koTankDrain",            NULL },
    { "do_koTankPumpSupply",       DIR_DO_VALVES "/file_do_koTankPumpSupply",       NULL },
    { "do_venturiAirSupply",       DIR_DO_VALVES "/file_do_venturiAirSupply",       NULL },
    { "do_systemVacuumSupply",     DIR_DO_VALVES "/file_do_systemVacuumSupply",     NULL },
    { "do_koTankVentValve",        DIR_DO_VALVES "/file_do_koTankVentValve",        NULL },
    { "do_bedVentValve",           DIR_DO_VALVES "/file_do_bedVentValve",           NULL },
    { "do_n2Supply",               DIR_DO_VALVES "/file_do_n2Supply",               NULL },
    { "do_oilToBeds",              DIR_DO_VALVES "/file_do_oilToBeds",              NULL },
    { "do_oilFromBeds",            DIR_DO_VALVES "/file_do_oilFromBeds",            NULL },
    { "do_oilHeatingCoolingValve", DIR_DO_VALVES "/file_do_oilHeatingCoolingValve", NULL },
};

/* ═══════════════════════════════════════════════════════
 *  Analog conversion: raw ADC codes → scaled values
 * ═══════════════════════════════════════════════════════ */

void signals_convert_analog(AnalogInputs *ai,
                            const double raw_adc[NUM_ANALOG_INPUTS])
{
    double *out = (double *)ai;
    for (int i = 0; i < NUM_ANALOG_INPUTS; i++)
        out[i] = (raw_adc[i] / ADC_RESOLUTION) * CHANNEL_MULTIPLIER[i];
}

/* ═══════════════════════════════════════════════════════
 *  Digital input extraction: filtered bits → named signals
 * ═══════════════════════════════════════════════════════ */

void signals_extract_din(DigitalInputs *di, uint16_t filtered_bits)
{
    di->di_koTankHighSafetyFloat   = (int16_t)((filtered_bits >> 0) & 1);
    di->di_drySolvTank             = (int16_t)((filtered_bits >> 1) & 1);
    di->di_drySolvTankSafety       = (int16_t)((filtered_bits >> 2) & 1);
    di->di_oilExpansionTank        = (int16_t)((filtered_bits >> 3) & 1);
    di->di_gallon55WasteDrum       = (int16_t)((filtered_bits >> 4) & 1);
    di->di_wetSolvTankSafety       = (int16_t)((filtered_bits >> 5) & 1);
    di->di_containmentTray         = (int16_t)((filtered_bits >> 6) & 1);
    di->di_HtrContactorStatusFb    = (int16_t)((filtered_bits >> 7) & 1);
    di->di_MotorContactorStatusFb  = (int16_t)((filtered_bits >> 8) & 1);
}

/* ═══════════════════════════════════════════════════════
 *  Digital output packing: named signals → port bytes
 * ═══════════════════════════════════════════════════════ */

void signals_pack_dout_0x20(const DigitalOutputs *dout,
                            uint8_t *port0, uint8_t *port1)
{
    *port0 = (uint8_t)(
          ((dout->do_heaterContactor      & 1) << 0)
        | ((dout->do_heaterSSR            & 1) << 1)
        | ((dout->do_oilPumpContactor     & 1) << 2)
        | ((dout->do_solventWetInoutBed1  & 1) << 3)
        | ((dout->do_solventWetInoutBed2  & 1) << 4)
        | ((dout->do_solventPumpToBeds    & 1) << 5)
        | ((dout->do_solventDryN2Bed1     & 1) << 6)
        | ((dout->do_solventDryN2Bed2     & 1) << 7));

    *port1 = (uint8_t)(
          ((dout->do_solventDryExit       & 1) << 0)
        | ((dout->do_koTankDrain          & 1) << 1)
        | ((dout->do_koTankPumpSupply     & 1) << 2)
        | ((dout->do_venturiAirSupply     & 1) << 3)
        | ((dout->do_systemVacuumSupply   & 1) << 4)
        | ((dout->do_koTankVentValve      & 1) << 5)
        | ((dout->do_bedVentValve         & 1) << 6)
        | ((dout->do_n2Supply             & 1) << 7));
}

void signals_pack_dout_0x24(const DigitalOutputs *dout, uint8_t *port0)
{
    *port0 = (uint8_t)(
          ((dout->do_oilToBeds               & 1) << 0)
        | ((dout->do_oilFromBeds             & 1) << 1)
        | ((dout->do_oilHeatingCoolingValve  & 1) << 2));
}

/* ═══════════════════════════════════════════════════════
 *  File-based IPC: publish inputs to /run/
 * ═══════════════════════════════════════════════════════ */

void signals_publish_analog_in(const AnalogInputs *ai)
{
    const double *vals = (const double *)ai;
    time_t now = time(NULL);

    for (int i = 0; i < NUM_ANALOG_INPUTS; i++) {
        if (file_write_float(AI_FILES[i].file_path,
                             AI_FILES[i].temp_path,
                             now, vals[i]) < 0) {
            fprintf(stderr, "[" PROG_NAME "] write error: %s (%s)\n",
                    AI_FILES[i].name, AI_FILES[i].file_path);
        }
    }
}

void signals_publish_digital_in(const DigitalInputs *di)
{
    const int16_t *vals = (const int16_t *)di;
    time_t now = time(NULL);

    for (int i = 0; i < NUM_DIGITAL_INPUTS; i++) {
        if (file_write_short(DI_FILES[i].file_path,
                             DI_FILES[i].temp_path,
                             now, vals[i]) < 0) {
            fprintf(stderr, "[" PROG_NAME "] write error: %s (%s)\n",
                    DI_FILES[i].name, DI_FILES[i].file_path);
        }
    }
}

/* ═══════════════════════════════════════════════════════
 *  File-based IPC: read outputs from /run/
 *
 *  Never crashes. On error, logs a message and keeps
 *  the current value in the struct.
 * ═══════════════════════════════════════════════════════ */

int signals_read_digital_out(DigitalOutputs *dout)
{
    int16_t *vals = (int16_t *)dout;
    int missing = 0;

    for (int i = 0; i < NUM_DIGITAL_OUTPUTS; i++) {
        int16_t val;
        int rc = file_read_short(DO_FILES[i].file_path, &val);

        if (rc == 1) {
            vals[i] = val;
        } else if (rc == 0) {
            missing++;
        } else {
            fprintf(stderr, "[" PROG_NAME "] read error: %s (%s)\n",
                    DO_FILES[i].name, DO_FILES[i].file_path);
        }
    }
    return missing;
}

/* ═══════════════════════════════════════════════════════
 *  Print functions — one signal per line
 * ═══════════════════════════════════════════════════════ */

void signals_print_analog_in(const AnalogInputs *ai)
{
    const double *vals = (const double *)ai;
    printf("── Analog Inputs (LTC2499 @ 0x14) ─────────────────\n");
    for (int i = 0; i < NUM_ANALOG_INPUTS; i++)
        printf("  %-30s = %10.4f\n", ANALOG_NAMES[i], vals[i]);
}

void signals_print_digital_in(const DigitalInputs *di)
{
    const int16_t *vals = (const int16_t *)di;
    printf("── Digital Inputs (TCA9535 @ 0x24) ─────────────────\n");
    for (int i = 0; i < NUM_DIGITAL_INPUTS; i++)
        printf("  %-30s = %d\n", DIN_NAMES[i], vals[i]);
}

void signals_print_digital_out(const DigitalOutputs *dout)
{
    const int16_t *vals = (const int16_t *)dout;
    printf("── Digital Outputs (0x20 + 0x24) ───────────────────\n");
    for (int i = 0; i < NUM_DIGITAL_OUTPUTS; i++)
        printf("  %-30s = %d\n", DOUT_NAMES[i], vals[i]);
}
