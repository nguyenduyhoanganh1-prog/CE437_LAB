/**
 * @file  tim.h
 * @brief Host-test fake of the CubeMX tim.h. NOT part of the firmware build.
 */
#ifndef FAKE_TIM_H
#define FAKE_TIM_H

#include "adc.h"

typedef struct { uint32_t unused; } TIM_HandleTypeDef;

extern TIM_HandleTypeDef htim2;

HAL_StatusTypeDef HAL_TIM_Base_Start(TIM_HandleTypeDef *htim);

#endif /* FAKE_TIM_H */
