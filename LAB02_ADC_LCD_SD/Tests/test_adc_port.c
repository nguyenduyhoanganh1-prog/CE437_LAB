/**
 * @file  test_adc_port.c
 * @brief Host tests of adc_port.c: halves of the DMA buffer, errors, restart.
 */
#include "adc.h"
#include "adc_port.h"
#include "check.h"
#include "perf.h"
#include "sample_queue.h"
#include "tim.h"

ADC_HandleTypeDef hadc1;
TIM_HandleTypeDef htim2;

static uint16_t *s_buffer;
static uint32_t s_length;
static uint32_t s_starts;
static uint32_t s_stops;
static HAL_StatusTypeDef s_start_result;

uint32_t dwt_clock_cycles(void) { return 0U; }
uint32_t HAL_GetTick(void) { return 1234U; }

HAL_StatusTypeDef HAL_ADC_Start_DMA(ADC_HandleTypeDef *hadc, uint32_t *data, uint32_t length)
{
    CHECK(hadc == &hadc1);
    s_buffer = (uint16_t *)data;
    s_length = length;
    s_starts++;
    return s_start_result;
}

HAL_StatusTypeDef HAL_ADC_Stop_DMA(ADC_HandleTypeDef *hadc)
{
    (void)hadc;
    s_stops++;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_TIM_Base_Start(TIM_HandleTypeDef *htim)
{
    CHECK(htim == &htim2);
    return HAL_OK;
}

int main(void)
{
    ADC_HandleTypeDef other;
    sample_block_t block;

    CHECK(adc_port_start() == APP_OK);
    CHECK(s_length == 32U);
    for (uint16_t i = 0U; i < 32U; i++) {
        s_buffer[i] = i;
    }
    HAL_ADC_ConvHalfCpltCallback(&hadc1);
    HAL_ADC_ConvCpltCallback(&hadc1);
    HAL_ADC_ConvCpltCallback(&other);
    CHECK(sample_queue_pop(&block) && (block.frame[0][0] == 0U) && (block.frame[7][1] == 15U));
    CHECK(block.t_ms == 1234U);
    CHECK(sample_queue_pop(&block) && (block.frame[0][0] == 16U) && (block.frame[7][1] == 31U));
    CHECK(!sample_queue_pop(&block));
    CHECK(perf_get(PERF_CALLBACK).count == 2U);

    adc_port_poll();
    CHECK(s_starts == 1U); /* Nothing to do. */
    HAL_ADC_ErrorCallback(&hadc1);
    adc_port_poll();
    adc_port_poll();
    CHECK((s_starts == 2U) && (s_stops == 1U));
    CHECK(adc_port_errors() == 1U);

    s_start_result = HAL_ERROR; /* A failing restart is tried again. */
    HAL_ADC_ErrorCallback(&hadc1);
    adc_port_poll();
    s_start_result = HAL_OK;
    adc_port_poll();
    CHECK(s_starts == 4U);
    s_start_result = HAL_ERROR;
    CHECK(adc_port_start() == APP_ERR_HAL);
    return check_report();
}
