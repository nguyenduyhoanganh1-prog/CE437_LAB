/* Hardware layer of Lab 1: 1 ms tick (TIM3), buttons, LEDs, PWM (TIM2_CH2).
 *
 * The only module besides uart_port that touches the HAL. */
#ifndef BOARD_PORT_H
#define BOARD_PORT_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"

typedef enum { BOARD_BTN1 = 0, BOARD_BTN2, BOARD_BTN_COUNT } board_button_t;

/* Start the tick interrupt and the PWM output. Call after the MX_..._Init(). */
app_error_t board_port_init(void);

/* Milliseconds counted by the TIM3 interrupt. */
uint32_t board_port_now_ms(void);

/* Raw button level, true = pressed (both keys pull the pin to GND). */
bool board_port_is_pressed(board_button_t button);

/* Drive the LEDs. */
void board_port_set_leds(uint8_t mask, uint8_t duty_percent);

#endif /* BOARD_PORT_H */
