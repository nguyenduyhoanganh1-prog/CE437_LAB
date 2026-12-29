/**
 * @file  did_adc.c
 * @brief Data record of DID F001: ADC value and its rating.
 */
#include "did_adc.h"

#include "uds.h"

#define REFERENCE_MV (3300U)
#define LOW_BELOW_MV (500U)
#define HIGH_ABOVE_MV (2800U)
#define LEVEL_OFFSET (2U)

did_adc_t did_adc_from_raw(uint16_t raw)
{
    did_adc_t value = {.raw = (raw > DID_ADC_RAW_MAX) ? (uint16_t)DID_ADC_RAW_MAX : raw};

    value.millivolts = (uint16_t)(((uint32_t)value.raw * REFERENCE_MV) / DID_ADC_RAW_MAX);
    if (value.millivolts < LOW_BELOW_MV) {
        value.level = DID_ADC_LOW;
    } else if (value.millivolts > HIGH_ABOVE_MV) {
        value.level = DID_ADC_HIGH;
    } else {
        value.level = DID_ADC_OK;
    }
    return value;
}

void did_adc_encode(const did_adc_t *value, uint8_t record[DIAG_DID_ADC_SIZE])
{
    uds_put_u16(record, value->raw);
    record[LEVEL_OFFSET] = (uint8_t)value->level;
}

app_error_t did_adc_decode(const uint8_t record[DIAG_DID_ADC_SIZE], did_adc_t *value)
{
    const uint16_t raw = uds_get_u16(record);

    if (raw > DID_ADC_RAW_MAX) {
        return APP_ERR_PARAM;
    }
    *value = did_adc_from_raw(raw);
    return (record[LEVEL_OFFSET] == (uint8_t)value->level) ? APP_OK : APP_ERR_PARAM;
}

const char *did_adc_level_text(did_adc_level_t level)
{
    switch (level) {
    case DID_ADC_LOW:
        return "LOW";
    case DID_ADC_OK:
        return "OK";
    case DID_ADC_HIGH:
        return "HIGH";
    default:
        return "?";
    }
}
