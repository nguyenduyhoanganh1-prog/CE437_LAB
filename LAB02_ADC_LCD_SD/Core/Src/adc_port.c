/**
 * @file  adc_port.c
 * @brief ADC1, started by TIM2 TRGO, read by circular DMA.
 */
#include "adc_port.h"

#include <stdbool.h>

#include "adc.h"
#include "dwt_clock.h"
#include "perf.h"
#include "sample_queue.h"
#include "tim.h"

#define BLOCK_SAMPLES  (SAMPLE_BLOCK_FRAMES * SAMPLE_CHANNELS)
#define BUFFER_SAMPLES (2U * BLOCK_SAMPLES) /* 32 half-words = 16 frames x 2 channels. */

static uint16_t s_dma_buffer[BUFFER_SAMPLES]; /* Written by the DMA all the time. */
static volatile uint32_t s_errors;
static volatile bool s_restart;

static app_error_t start_adc(void)
{
    return (HAL_ADC_Start_DMA(&hadc1, (uint32_t *)s_dma_buffer, BUFFER_SAMPLES) == HAL_OK)
               ? APP_OK : APP_ERR_HAL;
}

app_error_t adc_port_start(void)
{
    s_errors = 0U;
    s_restart = false;
    sample_queue_init();
    if (start_adc() != APP_OK) {
        return APP_ERR_HAL;
    }
    return (HAL_TIM_Base_Start(&htim2) == HAL_OK) ? APP_OK : APP_ERR_HAL;
}

void adc_port_poll(void)
{
    if (!s_restart) {
        return;
    }
    s_restart = false;
    (void)HAL_ADC_Stop_DMA(&hadc1); /* It failed already; start_adc() is what counts. */
    if (start_adc() != APP_OK) {
        s_errors++;
        s_restart = true;
    }
}

uint32_t adc_port_errors(void)
{
    return s_errors;
}

/* ---------- HAL callbacks (interrupt context) ---------- */

static void take_block(const uint16_t *samples)
{
    const uint32_t start = dwt_clock_cycles();

    (void)sample_queue_push(samples, HAL_GetTick()); /* The queue counts its own losses. */
    perf_add(PERF_CALLBACK, dwt_clock_cycles() - start);
}

void HAL_ADC_ConvHalfCpltCallback(ADC_HandleTypeDef *hadc)
{
    if (hadc == &hadc1) {
        take_block(&s_dma_buffer[0]);
    }
}

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
    if (hadc == &hadc1) {
        take_block(&s_dma_buffer[BLOCK_SAMPLES]);
    }
}

void HAL_ADC_ErrorCallback(ADC_HandleTypeDef *hadc)
{
    if (hadc == &hadc1) {
        s_errors++;
        s_restart = true;
    }
}
