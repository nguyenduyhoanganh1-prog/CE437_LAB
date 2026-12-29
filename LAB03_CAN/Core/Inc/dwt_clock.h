/* CPU cycle counter (Cortex-M4 DWT), used as a sub-microsecond clock. */
#ifndef DWT_CLOCK_H
#define DWT_CLOCK_H

#include <stdint.h>

#include "app_error.h"

/* Enable the cycle counter and check that it is counting. */
app_error_t dwt_clock_init(void);

/* Current cycle count. Wraps every 25 s at 168 MHz. ISR safe. */
uint32_t dwt_clock_cycles(void);

/* CPU cycles per microsecond (168 at 168 MHz). */
uint32_t dwt_clock_cycles_per_us(void);

#endif /* DWT_CLOCK_H */
