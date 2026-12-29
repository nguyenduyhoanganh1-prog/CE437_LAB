/**
 * @file  board.c
 * @brief Reset cause, LEDs, key, watchdog and the jump into an image.
 */
#include "board.h"

#include "main.h"
#include "uart_port.h"
#include "usart.h"

#define LOG_FLUSH_MS (500U) /* A full 4 KB buffer needs 356 ms at 115200 baud. */

/* LSI = 32 kHz (17 to 47 kHz) / 64 / 4000 = 8 s (5.4 to 15 s). A sector erase
 * stops the CPU for at most 2 s, so it cannot trigger the watchdog. */
#define IWDG_KEY_START   (0xCCCCU)
#define IWDG_KEY_ACCESS  (0x5555U)
#define IWDG_KEY_REFRESH (0xAAAAU)
#define IWDG_DIVIDER_64  (4U)
#define IWDG_RELOAD      (3999U)
#define IWDG_SETUP_MS    (50U) /* The registers need a few LSI periods. */

uint32_t board_now_ms(void)
{
    return HAL_GetTick();
}

const char *board_take_reset_cause(void)
{
    const uint32_t flags = RCC->CSR;
    const char *cause = "PIN"; /* The pin flag is also set by every other cause. */

    if ((flags & RCC_CSR_LPWRRSTF) != 0U) {
        cause = "LOWPOWER";
    } else if ((flags & RCC_CSR_WWDGRSTF) != 0U) {
        cause = "WWDG";
    } else if ((flags & RCC_CSR_IWDGRSTF) != 0U) {
        cause = "IWDG";
    } else if ((flags & RCC_CSR_SFTRSTF) != 0U) {
        cause = "SOFT";
    } else if ((flags & RCC_CSR_PORRSTF) != 0U) {
        cause = "POR";
    } else if ((flags & RCC_CSR_BORRSTF) != 0U) {
        cause = "BOR";
    }
    __HAL_RCC_CLEAR_RESET_FLAGS();
    return cause;
}

bool board_recovery_key_pressed(void)
{
    return (HAL_GPIO_ReadPin(KEY_RECOVERY_GPIO_Port, KEY_RECOVERY_Pin) == GPIO_PIN_RESET);
}

static void set_led(GPIO_TypeDef *port, uint16_t pin, bool on)
{
    HAL_GPIO_WritePin(port, pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void board_show(fw_slot_t running, bool pending)
{
    set_led(LED_SLOT_A_GPIO_Port, LED_SLOT_A_Pin, running == FW_SLOT_A);
    set_led(LED_SLOT_B_GPIO_Port, LED_SLOT_B_Pin, running == FW_SLOT_B);
    set_led(LED_PENDING_GPIO_Port, LED_PENDING_Pin, pending);
}

fw_slot_t board_running_slot(void)
{
    const uint32_t vectors = SCB->VTOR;

    for (uint32_t i = 0U; i < (uint32_t)FW_SLOT_COUNT; i++) {
        if (vectors == (flash_map_slot_address((fw_slot_t)i) + FLASH_MAP_HEADER_SIZE)) {
            return (fw_slot_t)i;
        }
    }
    return FW_SLOT_NONE;
}

uint32_t board_clock_hz(void)
{
    return HAL_RCC_GetSysClockFreq();
}

/* Direct register access: the HAL IWDG driver is not part of this CubeMX set-up,
 * and nothing else touches this peripheral. */
void board_watchdog_start(void)
{
    const uint32_t start_ms = HAL_GetTick();

    __HAL_DBGMCU_FREEZE_IWDG(); /* No reset while the debugger has stopped the CPU. */
    IWDG->KR = IWDG_KEY_START;
    IWDG->KR = IWDG_KEY_ACCESS;
    IWDG->PR = IWDG_DIVIDER_64;
    IWDG->RLR = IWDG_RELOAD;
    while ((IWDG->SR != 0U) && ((HAL_GetTick() - start_ms) < IWDG_SETUP_MS)) {
        /* Bounded wait for the slow clock domain. */
    }
    IWDG->KR = IWDG_KEY_REFRESH;
}

void board_watchdog_refresh(void)
{
    IWDG->KR = IWDG_KEY_REFRESH;
}

static void flush_log(void)
{
    const uint32_t start_ms = HAL_GetTick();

    while (!uart_port_is_idle() && ((HAL_GetTick() - start_ms) < LOG_FLUSH_MS)) {
        uart_port_poll();
    }
}

void board_reset(void)
{
    flush_log();
    NVIC_SystemReset();
}

void board_start_image(uint32_t vectors)
{
    const uint32_t stack = ((const volatile uint32_t *)vectors)[0];
    const uint32_t entry = ((const volatile uint32_t *)vectors)[1];

    flush_log();

    /* The image expects the chip as after a reset: no clock tree, no interrupts. */
    (void)HAL_UART_DeInit(&huart1);
    (void)HAL_RCC_DeInit();
    (void)HAL_DeInit();

    __disable_irq();
    SysTick->CTRL = 0U;
    SysTick->LOAD = 0U;
    SysTick->VAL = 0U;
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk;
    for (uint32_t i = 0U; i < (sizeof(NVIC->ICER) / sizeof(NVIC->ICER[0])); i++) {
        NVIC->ICER[i] = 0xFFFFFFFFU;
        NVIC->ICPR[i] = 0xFFFFFFFFU;
    }

    SCB->VTOR = vectors;
    __DSB();
    __ISB();
    __enable_irq(); /* As after a reset; nothing can be pending now. */

    /* One statement: after the stack pointer has moved, no local may be used. */
    __asm volatile("msr msp, %0\n"
                   "bx  %1\n" : : "r"(stack), "r"(entry));
    __builtin_unreachable();
}
