#ifndef BMS_MEASUREMENTS_H
#define BMS_MEASUREMENTS_H

#include "bms_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Stable CSV field order. Units are part of each name; status fields are raw. */
typedef enum {
    BMS_MEAS_CELL1_V, BMS_MEAS_CELL2_V, BMS_MEAS_CELL3_V, BMS_MEAS_CELL4_V,
    BMS_MEAS_PACK_V, BMS_MEAS_PACK_A,
    BMS_MEAS_TEMP1_C, BMS_MEAS_TEMP2_C, BMS_MEAS_TEMP3_C, BMS_MEAS_TEMP4_C,
    BMS_MEAS_CHARGER_TEMP_C,
    BMS_MEAS_SOC_PCT, BMS_MEAS_REMAINING_MAH, BMS_MEAS_SOH_PCT,
    BMS_MEAS_INPUT_V, BMS_MEAS_INPUT_A, BMS_MEAS_CHARGE_A,
    BMS_MEAS_GAUGE_STATUS, BMS_MEAS_CHARGER_STATE, BMS_MEAS_SYSTEM_STATUS,
    BMS_MEAS_PROTECTION_FLAGS,
    BMS_MEAS_COUNT
} BMS_MeasurementId;

typedef struct {
    float value;
    BMS_Validity validity;
    BMS_Status error;
    /* Meaningful only after a successful read; INVALID placeholders have none. */
    uint32_t last_good_ms;
} BMS_Measurement;

typedef struct {
    BMS_Measurement fields[BMS_MEAS_COUNT];
} BMS_Measurements;

/* No bus transactions. All fields start NaN / INVALID / NOT_IMPLEMENTED. */
void BMS_Measurements_Init(BMS_Measurements *snapshot);

/* Critical measurement readiness only, not a hardware safety evaluation. */
uint8_t BMS_Measurements_Ready(const BMS_Measurements *snapshot);

#ifdef __cplusplus
}
#endif

#endif
