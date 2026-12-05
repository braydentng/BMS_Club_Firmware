#include <math.h>
#include <float.h>
#include <stdio.h>
#include <string.h>

#include "bms_app.h"
#include "bms_config.h"
#include "bms_i2c.h"
#include "mock_i2c.h"
#include "telemetry.h"

static int failures;
static char lines[32][BMS_TELEMETRY_LINE_MAX];
static unsigned line_count;

#define CHECK(condition) do { if (!(condition)) { \
    printf("FAIL: %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; \
} } while (0)

static void capture(const char *line, size_t len, void *ctx)
{
    (void)ctx;
    if ((line_count < 32U) && (len < BMS_TELEMETRY_LINE_MAX)) {
        memcpy(lines[line_count], line, len);
        lines[line_count++][len] = '\0';
    }
}

static void reset_log(void)
{
    Telemetry_Init();
    Telemetry_SetSink(capture, 0);
    line_count = 0U;
}

static void test_placeholders(void)
{
    BMS_Measurements snapshot;
    unsigned i;

    BMS_Measurements_Init(&snapshot);
    for (i = 0; i < BMS_MEAS_COUNT; i++) {
        CHECK(isnan(snapshot.fields[i].value));
        CHECK(snapshot.fields[i].validity == BMS_VALIDITY_INVALID);
        CHECK(snapshot.fields[i].error == BMS_ERR_NOT_IMPLEMENTED);
        CHECK(snapshot.fields[i].last_good_ms == 0U);
    }
    CHECK(!BMS_Measurements_Ready(&snapshot));
    CHECK(!BMS_Measurements_Ready(0));
    BMS_Measurements_Init(0);

    /* Host-only sample data: no firmware path fabricates these values. */
    for (i = 0; i < BMS_MEAS_COUNT; i++) {
        snapshot.fields[i].value = 1.0f;
        snapshot.fields[i].validity = BMS_VALIDITY_VALID;
        snapshot.fields[i].error = BMS_OK;
        snapshot.fields[i].last_good_ms = 100U;
    }
    snapshot.fields[BMS_MEAS_SOC_PCT].validity = BMS_VALIDITY_UNVERIFIED;
    snapshot.fields[BMS_MEAS_SOH_PCT].validity = BMS_VALIDITY_INVALID;
    CHECK(BMS_Measurements_Ready(&snapshot));
    snapshot.fields[BMS_MEAS_PACK_A].validity = BMS_VALIDITY_STALE;
    CHECK(!BMS_Measurements_Ready(&snapshot));
    snapshot.fields[BMS_MEAS_PACK_A].validity = BMS_VALIDITY_VALID;
    snapshot.fields[BMS_MEAS_PACK_A].error = BMS_ERR_TIMEOUT;
    CHECK(!BMS_Measurements_Ready(&snapshot));
    snapshot.fields[BMS_MEAS_PACK_A].error = BMS_OK;
    snapshot.fields[BMS_MEAS_PACK_A].value = NAN;
    CHECK(!BMS_Measurements_Ready(&snapshot));
    BMS_Measurements_Init(&snapshot);
    CHECK(isnan(snapshot.fields[BMS_MEAS_CELL1_V].value));
    CHECK(snapshot.fields[BMS_MEAS_CELL1_V].last_good_ms == 0U);
}

static void test_data_csv(void)
{
    static const char *groups[] = {"CELLS", "PACK", "TEMPS", "AUX", "CHARGER", "STATUS"};
    static const unsigned counts[] = {4U, 2U, 4U, 4U, 3U, 4U};
    BMS_Measurements snapshot;
    unsigned i;

    reset_log();
    BMS_Measurements_Init(&snapshot);
    CHECK(Telemetry_LogData(0, 1000U, BMS_STATE_IDLE) == BMS_ERR_INVALID_ARG);
    CHECK(Telemetry_LogData(&snapshot, 1000U, BMS_STATE_IDLE) == BMS_OK);
    CHECK(Telemetry_Service(16U) == 6U);
    CHECK(line_count == 6U);
    for (i = 0; i < 6U; i++) {
        char expected[BMS_TELEMETRY_LINE_MAX];
        unsigned j;
        (void)snprintf(expected, sizeof(expected), "DATA,1000,1,0,%s", groups[i]);
        for (j = 0; j < counts[i]; j++) {
            strcat(expected, ",NaN,2,10,0");
        }
        CHECK(strcmp(lines[i], expected) == 0);
    }
    /* Invalid/stale fields cannot leak old finite values as current readings. */
    snapshot.fields[BMS_MEAS_CELL1_V].value = 3.25f;
    snapshot.fields[BMS_MEAS_CELL1_V].validity = BMS_VALIDITY_VALID;
    snapshot.fields[BMS_MEAS_CELL1_V].error = BMS_OK;
    snapshot.fields[BMS_MEAS_CELL1_V].last_good_ms = 123U;
    snapshot.fields[BMS_MEAS_CELL2_V] = snapshot.fields[BMS_MEAS_CELL1_V];
    snapshot.fields[BMS_MEAS_CELL2_V].validity = BMS_VALIDITY_STALE;
    reset_log();
    CHECK(Telemetry_LogData(&snapshot, UINT32_MAX, BMS_STATE_FAULT) == BMS_OK);
    (void)Telemetry_Service(16U);
    CHECK(strstr(lines[0], ",3.25,0,0,123,NaN,3,0,123,") != 0);

    /* Largest finite float and tick values must fit without truncated rows. */
    for (i = 0; i < BMS_MEAS_COUNT; i++) {
        snapshot.fields[i].value = -FLT_MAX;
        snapshot.fields[i].validity = BMS_VALIDITY_VALID;
        snapshot.fields[i].error = BMS_OK;
        snapshot.fields[i].last_good_ms = UINT32_MAX;
    }
    reset_log();
    CHECK(Telemetry_LogData(&snapshot, UINT32_MAX, BMS_STATE_IDLE) == BMS_OK);
    CHECK(Telemetry_Service(16U) == 6U);
    CHECK(line_count == 6U);
    CHECK(strstr(lines[0], "-3.40282e+38,0,0,4294967295") != 0);

    reset_log();
    for (i = 0; i < BMS_TELEMETRY_QUEUE_DEPTH; i++) {
        CHECK(Telemetry_LogEvent("TEST", "full") == BMS_OK);
    }
    CHECK(Telemetry_LogData(&snapshot, 1000U, BMS_STATE_FAULT) == BMS_ERR_NOT_READY);
    CHECK(Telemetry_DroppedCount() == 6U);
    CHECK(Telemetry_QueuedCount() == BMS_TELEMETRY_QUEUE_DEPTH);
}

static void test_data_schedule(uint32_t boot_ms, uint8_t devices_present)
{
    BMS_AppContext app;
    MockI2C_State mock;
    BMS_I2C_Transport transport;
    uint32_t reads;
    unsigned i;
    unsigned data_count = 0U;

    reset_log();
    MockI2C_Reset(&mock);
    if (devices_present) {
        MockI2C_SetReg(&mock, BMS_MAX17320_ADDR_MAIN_HAL, MAX17320_REG_DEVNAME, 0x420AU);
        MockI2C_SetReg(&mock, BMS_MAX17320_ADDR_MAIN_HAL, MAX17320_REG_STATUS, 0U);
        MockI2C_SetReg(&mock, BMS_LTC4162_ADDR_HAL, LTC4162_REG_CHEM_CELLS, 0x0404U);
        MockI2C_SetReg(&mock, BMS_LTC4162_ADDR_HAL, LTC4162_REG_CHARGER_STATE, 256U);
        MockI2C_SetReg(&mock, BMS_LTC4162_ADDR_HAL, LTC4162_REG_SYSTEM_STATUS, 1U);
    }
    transport = MockI2C_MakeTransport(&mock);
    BMS_I2C_SetTransport(&transport);
    BMS_App_Init(&app);
    BMS_App_OnBoot(&app, boot_ms);
    CHECK(app.state == (devices_present ? BMS_STATE_IDLE : BMS_STATE_FAULT));
    CHECK(!BMS_Measurements_Ready(&app.measurements));
    (void)Telemetry_Service(16U);
    line_count = 0U;
    BMS_App_Service(&app, boot_ms + BMS_TELEMETRY_INTERVAL_MS - 1U);
    CHECK(Telemetry_QueuedCount() == 0U);
    CHECK(line_count == 0U);
    BMS_App_Service(&app, boot_ms + BMS_TELEMETRY_INTERVAL_MS);
    (void)Telemetry_Service(16U);
    for (i = 0; i < line_count; i++) {
        if (strncmp(lines[i], "DATA,", 5U) == 0) {
            char prefix[48];
            (void)snprintf(prefix, sizeof(prefix), "DATA,%lu,%u,0,",
                           (unsigned long)(boot_ms + BMS_TELEMETRY_INTERVAL_MS),
                           (unsigned)app.state);
            CHECK(strncmp(lines[i], prefix, strlen(prefix)) == 0);
            data_count++;
        }
    }
    CHECK(data_count == 6U);
    CHECK(!BMS_Measurements_Ready(&app.measurements));
    CHECK(mock.write_count == 0U);
    reads = mock.read_count;
    line_count = 0U;
    BMS_App_Service(&app, boot_ms + BMS_TELEMETRY_INTERVAL_MS);
    CHECK(Telemetry_QueuedCount() == 0U);
    CHECK(mock.read_count == reads);
    /* Reboot clears any stored values/timestamps and restarts DATA timing. */
    app.measurements.fields[BMS_MEAS_PACK_A].value = 2.0f;
    app.measurements.fields[BMS_MEAS_PACK_A].last_good_ms = 10U;
    BMS_App_OnBoot(&app, boot_ms);
    CHECK(isnan(app.measurements.fields[BMS_MEAS_PACK_A].value));
    CHECK(app.measurements.fields[BMS_MEAS_PACK_A].last_good_ms == 0U);
    BMS_I2C_SetTransport(0);
}

int Test_Measurements(void)
{
    failures = 0;
    test_placeholders();
    test_data_csv();
    test_data_schedule(100U, 1U);
    test_data_schedule(UINT32_MAX - 500U, 0U);
    printf("Measurement/telemetry tests: %d failures\n", failures);
    return failures;
}
