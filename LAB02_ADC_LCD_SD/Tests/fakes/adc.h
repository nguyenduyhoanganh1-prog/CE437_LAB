/**
 * @file  adc.h
 * @brief Host-test fake of the CubeMX adc.h. NOT part of the firmware build.
 */
#ifndef FAKE_ADC_H
#define FAKE_ADC_H

#include <stdint.h>

typedef enum { HAL_OK = 0, HAL_ERROR = 1 } HAL_StatusTypeDef;
typedef struct { uint32_t unused; } ADC_HandleTypeDef;

extern ADC_HandleTypeDef hadc1;

uint32_t HAL_GetTick(void);
HAL_StatusTypeDef HAL_ADC_Start_DMA(ADC_HandleTypeDef *hadc, uint32_t *data, uint32_t length);
HAL_StatusTypeDef HAL_ADC_Stop_DMA(ADC_HandleTypeDef *hadc);
void HAL_ADC_ConvHalfCpltCallback(ADC_HandleTypeDef *hadc);
void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc);
void HAL_ADC_ErrorCallback(ADC_HandleTypeDef *hadc);

#endif /* FAKE_ADC_H */
