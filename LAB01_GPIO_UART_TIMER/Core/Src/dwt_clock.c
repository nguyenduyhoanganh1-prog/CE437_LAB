/**
 * @file  dwt_clock.c
 * @brief CPU cycle counter based on the Cortex-M4 DWT unit.
 */
#include "dwt_clock.h"

#include "main.h"

#define US_PER_SECOND (1000000U)

app_error_t dwt_clock_init(void)
{
    uint32_t start;

    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk; /* Power the DWT unit. */
    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    start = DWT->CYCCNT;
    __NOP();
    __NOP();
    __NOP();
    return (DWT->CYCCNT != start) ? APP_OK : APP_ERR_HAL;
}

uint32_t dwt_clock_cycles(void)
{
    return DWT->CYCCNT;
}

uint32_t dwt_clock_cycles_per_us(void)
{
    return SystemCoreClock / US_PER_SECOND;
}
