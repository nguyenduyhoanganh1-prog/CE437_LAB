/**
 * @file  spi.h
 * @brief Host-test fake of the CubeMX spi.h. NOT part of the firmware build.
 *
 * Declares only the HAL subset used by lcd_port.c.
 */
#ifndef FAKE_SPI_H
#define FAKE_SPI_H

#include <stdint.h>

typedef enum { HAL_OK = 0, HAL_ERROR = 1, HAL_BUSY = 2 } HAL_StatusTypeDef;
typedef enum { GPIO_PIN_RESET = 0, GPIO_PIN_SET } GPIO_PinState;
typedef enum { HAL_SPI_STATE_READY = 0x01U, HAL_SPI_STATE_BUSY_TX = 0x03U } HAL_SPI_StateTypeDef;

#define HAL_SPI_ERROR_NONE (0x00U)
#define HAL_SPI_ERROR_DMA  (0x10U)

typedef struct {
    HAL_SPI_StateTypeDef state;
    uint32_t error;
} SPI_HandleTypeDef;

typedef struct {
    uint32_t unused;
} GPIO_TypeDef;

extern SPI_HandleTypeDef hspi1;
extern GPIO_TypeDef fake_gpiob;

/* Same pins as main.h. */
#define LCD_RST_Pin       (0x0004U)
#define LCD_RST_GPIO_Port (&fake_gpiob)
#define LCD_BL_Pin        (0x0040U)
#define LCD_BL_GPIO_Port  (&fake_gpiob)
#define LCD_CS_Pin        (0x0080U)
#define LCD_CS_GPIO_Port  (&fake_gpiob)
#define LCD_DC_Pin        (0x0100U)
#define LCD_DC_GPIO_Port  (&fake_gpiob)
#define T_CS_Pin          (0x0200U)
#define T_CS_GPIO_Port    (&fake_gpiob)

void HAL_GPIO_WritePin(GPIO_TypeDef *port, uint16_t pin, GPIO_PinState state);
HAL_StatusTypeDef HAL_SPI_Transmit(SPI_HandleTypeDef *hspi, const uint8_t *data, uint16_t size,
                                   uint32_t timeout);
HAL_StatusTypeDef HAL_SPI_Transmit_DMA(SPI_HandleTypeDef *hspi, const uint8_t *data,
                                       uint16_t size);
HAL_StatusTypeDef HAL_SPI_Abort(SPI_HandleTypeDef *hspi);
HAL_SPI_StateTypeDef HAL_SPI_GetState(const SPI_HandleTypeDef *hspi);
uint32_t HAL_SPI_GetError(const SPI_HandleTypeDef *hspi);

#endif /* FAKE_SPI_H */
