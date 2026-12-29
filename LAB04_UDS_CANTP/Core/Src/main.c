/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "adc.h"
#include "can.h"
#include "dma.h"
#include "spi.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdbool.h>

#include "adc_port.h"
#include "app_timing.h"
#include "bus_monitor.h"
#include "can_guard.h"
#include "can_port.h"
#include "console.h"
#include "diag_link.h"
#include "diag_log.h"
#include "display.h"
#include "dwt_clock.h"
#include "ecu_app.h"
#include "tester_app.h"
#include "rtt_term.h"
#include "uart_port.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define LED_PERIOD_MS (100U)

/* The pins kept their Lab 3 names in CubeMX; these are their Lab 4 roles. */
#define LED_UNLOCKED_PORT LED_CRC_GPIO_Port
#define LED_UNLOCKED_PIN  LED_CRC_Pin
#define LED_ERROR_PORT    LED_ERR_GPIO_Port
#define LED_ERROR_PIN     LED_ERR_Pin
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */
static bool app_start(void);
static void app_run(uint32_t now_ms);
static void update_leds(bool started, uint32_t now_ms);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
/* Start every module, even if one fails, so the working parts stay usable. */
static bool app_start(void)
{
  const uint32_t now_ms = HAL_GetTick();

  diag_log_set_time(now_ms);
  rtt_term_init(); /* First, so that every log line also reaches the ST-Link terminal. */

  const bool clock_ok = (dwt_clock_init() == APP_OK);
  const bool uart_ok = (uart_port_init() == APP_OK);
  const bool can_ok = (can_port_init() == APP_OK);
  const bool ecu_ok = (ecu_app_init() == APP_OK);
  const bool tester_ok = (tester_app_init(adc_port_is_configured(), now_ms) == APP_OK);
  const bool link_ok = (diag_link_init(tester_app_on_event, ecu_app_on_event) == APP_OK);

  can_guard_init(now_ms);

  const bool monitor_ok = (bus_monitor_init(now_ms) == APP_OK);

  console_init();

  const bool display_ok = (display_init(now_ms) == APP_OK);

  /* A CAN node that did not start is retried by can_guard and shown by
   * bus_monitor_is_faulty(), so it must not latch the error LED forever. */
  (void)can_ok;
  return (clock_ok && uart_ok && ecu_ok && tester_ok && link_ok && monitor_ok &&
          display_ok);
}

/* One pass of the main loop. Nothing in here waits. */
static void app_run(uint32_t now_ms)
{
  const bool typing = console_is_typing(now_ms);

  diag_log_set_time(now_ms);
  can_guard_process(now_ms);
  diag_link_process(now_ms);
  ecu_app_process(now_ms);
  tester_app_process(now_ms, typing);
  console_process(now_ms);
  bus_monitor_process(now_ms, typing);
  display_process(now_ms);
}

/* PB0: ECU unlocked. PB1: start-up failed or the bus is faulty. */
static void update_leds(bool started, uint32_t now_ms)
{
  const bool unlocked = (ecu_app_get_status(now_ms).security == SEC_UNLOCKED);
  const bool faulty = !started || bus_monitor_is_faulty();

  HAL_GPIO_WritePin(LED_UNLOCKED_PORT, LED_UNLOCKED_PIN, unlocked ? GPIO_PIN_SET : GPIO_PIN_RESET);
  HAL_GPIO_WritePin(LED_ERROR_PORT, LED_ERROR_PIN, faulty ? GPIO_PIN_SET : GPIO_PIN_RESET);
}
/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_CAN1_Init();
  MX_CAN2_Init();
  MX_USART1_UART_Init();
  MX_SPI1_Init();
  MX_ADC1_Init();
  /* USER CODE BEGIN 2 */
  const bool started = app_start();
  periodic_t led_timer;
  const bool led_timer_ok = (periodic_init(&led_timer, LED_PERIOD_MS, HAL_GetTick()) == APP_OK);
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    const uint32_t now_ms = HAL_GetTick();

    app_run(now_ms);
    if (led_timer_ok && periodic_is_due(&led_timer, now_ms))
    {
      update_leds(started, now_ms);
    }
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 4;
  RCC_OscInitStruct.PLL.PLLN = 168;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 4;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
