/* Content of the LCD: ADC, F002, security state and CanTp progress.
 *
 * Only a summary; the UART log stays the main output. The application works the
 * same without a display. */
#ifndef DISPLAY_H
#define DISPLAY_H

#include <stdint.h>

#include "app_error.h"

/* Start the panel. Call after the other modules. */
app_error_t display_init(uint32_t now_ms);

/* Refresh the content and draw a little. Call in every loop. */
void display_process(uint32_t now_ms);

#endif /* DISPLAY_H */
