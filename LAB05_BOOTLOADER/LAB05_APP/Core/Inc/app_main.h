/**
 * @file  app_main.h
 * @brief Demo application: heartbeat, self-test and reception of the next image.
 */
#ifndef APP_MAIN_H
#define APP_MAIN_H

/** @brief Run once after the peripherals. */
void app_main_init(void);

/** @brief Call as often as possible; never waits, except for the erase after BEGIN. */
void app_main_process(void);

#endif /* APP_MAIN_H */
