/* One ADC1 conversion on demand (PA0 = ADC1_IN0, 12 bits).
 *
 * This is the only module that calls the HAL ADC driver. It compiles with and
 * without ADC1 in the CubeMX project; without it every read fails. */
#ifndef ADC_PORT_H
#define ADC_PORT_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"

/* True when ADC1 is part of the CubeMX configuration. */
bool adc_port_is_configured(void);

/* Convert once. Takes a few microseconds, at most about 2 ms on a fault. */
app_error_t adc_port_read(uint16_t *raw);

#endif /* ADC_PORT_H */
