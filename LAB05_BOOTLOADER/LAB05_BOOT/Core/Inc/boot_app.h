/**
 * @file  boot_app.h
 * @brief The boot manager: check, decide, start an image or stay in recovery mode.
 */
#ifndef BOOT_APP_H
#define BOOT_APP_H

/**
 * @brief Run once after the peripherals. Starts an image and does not return, or
 *        returns in recovery mode (no usable image, or key "User" held down).
 */
void boot_app_init(void);

/** @brief Recovery mode: accept an update. Call in the main loop. */
void boot_app_process(void);

#endif /* BOOT_APP_H */
