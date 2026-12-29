/**
 * @file  board_port.c
 * @brief Hardware layer of Lab 1: 1 ms tick (TIM3), buttons, LEDs, PWM (TIM2_CH2).
 */
#include "board_port.h"

#include "main.h"
#include "tim.h"

#define PERCENT_MAX (100U)
#define LED1_MASK   (1U << 0U)
#define LED2_MASK   (1U << 1U)
#define LED3_MASK   (1U << 2U)
#define LED4_MASK   (1U << 3U)

static volatile uint32_t g_tick_ms;

/* TIM3 update, every 1 ms. Only counts: all work is done in the main loop. */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM3) {
        g_tick_ms++;
    }
}

app_error_t board_port_init(void)
{
    board_port_set_leds(0U, 0U);
    if (HAL_TIM_PWM_Start(&htim2, TIM_CHANNEL_2) != HAL_OK) {
        return APP_ERR_HAL;
    }
    return (HAL_TIM_Base_Start_IT(&htim3) == HAL_OK) ? APP_OK : APP_ERR_HAL;
}

uint32_t board_port_now_ms(void)
{
    return g_tick_ms; /* A 32-bit read is atomic on Cortex-M4. */
}

bool board_port_is_pressed(board_button_t button)
{
    const GPIO_PinState level = (button == BOARD_BTN1)
                                    ? HAL_GPIO_ReadPin(BTN1_GPIO_Port, BTN1_Pin)
                                    : HAL_GPIO_ReadPin(BTN2_GPIO_Port, BTN2_Pin);

    return (level == GPIO_PIN_RESET); /* Active low. */
}

static void write_led(GPIO_TypeDef *port, uint16_t pin, bool on)
{
    HAL_GPIO_WritePin(port, pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void board_port_set_leds(uint8_t mask, uint8_t duty_percent)
{
    const uint32_t duty = (duty_percent > PERCENT_MAX) ? PERCENT_MAX : duty_percent;
    const uint32_t compare = ((htim2.Init.Period + 1U) * duty) / PERCENT_MAX;

    write_led(LED1_GPIO_Port, LED1_Pin, (mask & LED1_MASK) != 0U);
    write_led(LED2_GPIO_Port, LED2_Pin, (mask & LED2_MASK) != 0U);
    write_led(LED3_GPIO_Port, LED3_Pin, (mask & LED3_MASK) != 0U);

    /* LED4 belongs to the timer, so it is switched by the compare value. */
    __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_2, ((mask & LED4_MASK) != 0U) ? compare : 0U);
}
