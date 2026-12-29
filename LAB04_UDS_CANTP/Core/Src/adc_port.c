/**
 * @file  adc_port.c
 * @brief One ADC1 conversion on demand.
 */
#include "adc_port.h"

#include <stddef.h>

#include "main.h"

#ifdef HAL_ADC_MODULE_ENABLED /* Set by CubeMX together with adc.c and adc.h. */

#include "adc.h"

#define CONVERSION_TIMEOUT_MS (1U)

bool adc_port_is_configured(void)
{
    return true;
}

app_error_t adc_port_read(uint16_t *raw)
{
    app_error_t result = APP_ERR_HAL;

    if (raw == NULL) {
        return APP_ERR_PARAM;
    }
    if (HAL_ADC_Start(&hadc1) != HAL_OK) {
        return APP_ERR_HAL;
    }
    if (HAL_ADC_PollForConversion(&hadc1, CONVERSION_TIMEOUT_MS) == HAL_OK) {
        *raw = (uint16_t)HAL_ADC_GetValue(&hadc1);
        result = APP_OK;
    }
    if (HAL_ADC_Stop(&hadc1) != HAL_OK) {
        result = APP_ERR_HAL;
    }
    return result;
}

#else

bool adc_port_is_configured(void)
{
    return false;
}

app_error_t adc_port_read(uint16_t *raw)
{
    return (raw == NULL) ? APP_ERR_PARAM : APP_ERR_STATE;
}

#endif /* HAL_ADC_MODULE_ENABLED */
