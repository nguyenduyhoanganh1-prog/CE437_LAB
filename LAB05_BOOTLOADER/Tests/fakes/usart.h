/**
 * @file  usart.h
 * @brief Host-test fake of the CubeMX usart.h. NOT part of the firmware build.
 */
#ifndef FAKE_USART_H
#define FAKE_USART_H

#include <stdint.h>

typedef enum { HAL_OK = 0, HAL_ERROR = 1, HAL_BUSY = 2 } HAL_StatusTypeDef;

typedef struct {
    volatile uint32_t gState;
    volatile uint32_t ErrorCode;
} UART_HandleTypeDef;

#define HAL_UART_STATE_READY   (0x20U)
#define HAL_UART_STATE_BUSY_TX (0x21U)
#define HAL_UART_ERROR_NE      (0x02U)
#define HAL_UART_ERROR_ORE     (0x08U)
#define HAL_UART_ERROR_DMA     (0x10U)

extern UART_HandleTypeDef huart1;

HAL_StatusTypeDef HAL_UART_Transmit_DMA(UART_HandleTypeDef *huart, const uint8_t *data,
                                        uint16_t size);
HAL_StatusTypeDef HAL_UART_Receive_IT(UART_HandleTypeDef *huart, uint8_t *data, uint16_t size);

void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart);
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart);
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart);

uint32_t __get_PRIMASK(void);
void __set_PRIMASK(uint32_t value);
void __disable_irq(void);

#endif /* FAKE_USART_H */
