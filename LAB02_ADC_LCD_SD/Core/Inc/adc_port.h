/**
 * @file  adc_port.h
 * @brief ADC1 (PA0 = CH0, PA1 = CH1), started by TIM2 TRGO, read by circular DMA.
 *
 * The DMA callbacks only copy the finished half of the buffer into
 * sample_queue; everything else runs in the main loop.
 */
#ifndef ADC_PORT_H
#define ADC_PORT_H

#include <stdint.h>

#include "app_error.h"

/** @brief Start DMA, ADC and timer. Call after the MX_..._Init() functions. */
app_error_t adc_port_start(void);

/** @brief Restart the ADC after an overrun or DMA error. Call from the main loop. */
void adc_port_poll(void);

/** @brief Overrun and DMA errors since the start. */
uint32_t adc_port_errors(void);

#endif /* ADC_PORT_H */
