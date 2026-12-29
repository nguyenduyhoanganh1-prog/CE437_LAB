/**
 * @file  did_adc.h
 * @brief Data record of DID F001: ADC value and its rating. Pure logic.
 *
 * Byte 0 = raw[11:8], byte 1 = raw[7:0], byte 2 = level. This format is a rule
 * of the lab, not a UDS definition.
 */
#ifndef DID_ADC_H
#define DID_ADC_H

#include <stdint.h>

#include "app_error.h"
#include "diag_config.h"

#define DID_ADC_RAW_MAX (4095U) /* 12 bits. */

typedef enum {
    DID_ADC_LOW = 0x00, /**< Below 500 mV. */
    DID_ADC_OK = 0x01,  /**< 500..2800 mV. */
    DID_ADC_HIGH = 0x02 /**< Above 2800 mV. */
} did_adc_level_t;

typedef struct {
    uint16_t raw;
    uint16_t millivolts;
    did_adc_level_t level;
} did_adc_t;

/** @brief Convert a raw value; anything above 4095 is treated as 4095. */
did_adc_t did_adc_from_raw(uint16_t raw);

/** @brief Write the three bytes sent on the bus. */
void did_adc_encode(const did_adc_t *value, uint8_t record[DIAG_DID_ADC_SIZE]);

/**
 * @brief Read and check the three bytes.
 *
 * @return APP_OK, or APP_ERR_PARAM if the raw value exceeds 12 bits or the
 *         level does not belong to it.
 */
app_error_t did_adc_decode(const uint8_t record[DIAG_DID_ADC_SIZE], did_adc_t *value);

/** @brief "LOW", "OK" or "HIGH". */
const char *did_adc_level_text(did_adc_level_t level);

#endif /* DID_ADC_H */
