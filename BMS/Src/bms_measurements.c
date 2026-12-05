#include "bms_measurements.h"

#include <math.h>

void BMS_Measurements_Init(BMS_Measurements *snapshot)
{
    unsigned i;

    if (snapshot == 0) {
        return;
    }
    for (i = 0; i < BMS_MEAS_COUNT; i++) {
        snapshot->fields[i].value = NAN;
        snapshot->fields[i].validity = BMS_VALIDITY_INVALID;
        snapshot->fields[i].error = BMS_ERR_NOT_IMPLEMENTED;
        snapshot->fields[i].last_good_ms = 0U;
    }
}

uint8_t BMS_Measurements_Ready(const BMS_Measurements *snapshot)
{
    static const BMS_MeasurementId critical[] = {
        BMS_MEAS_CELL1_V, BMS_MEAS_CELL2_V, BMS_MEAS_CELL3_V, BMS_MEAS_CELL4_V,
        BMS_MEAS_PACK_A,
        BMS_MEAS_TEMP1_C, BMS_MEAS_TEMP2_C, BMS_MEAS_TEMP3_C, BMS_MEAS_TEMP4_C,
        BMS_MEAS_GAUGE_STATUS, BMS_MEAS_CHARGER_STATE, BMS_MEAS_SYSTEM_STATUS,
        BMS_MEAS_PROTECTION_FLAGS
    };
    unsigned i;

    if (snapshot == 0) {
        return 0U;
    }
    for (i = 0; i < sizeof(critical) / sizeof(critical[0]); i++) {
        const BMS_Measurement *field = &snapshot->fields[critical[i]];
        if ((field->validity != BMS_VALIDITY_VALID) ||
            (field->error != BMS_OK) || !isfinite(field->value)) {
            return 0U;
        }
    }
    return 1U;
}
