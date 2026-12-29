/**
 * @file  app_error.h
 * @brief Error codes shared by the application modules.
 */
#ifndef APP_ERROR_H
#define APP_ERROR_H

typedef enum {
    APP_OK = 0,    /**< Success. */
    APP_ERR_PARAM, /**< NULL pointer or out-of-range argument. */
    APP_ERR_ID,    /**< Unexpected CAN identifier. */
    APP_ERR_DLC,   /**< Unexpected CAN data length. */
    APP_ERR_EMPTY, /**< Nothing to read. */
    APP_ERR_FULL,  /**< No room to store the item. */
    APP_ERR_BUSY,  /**< Resource in use, try again later. */
    APP_ERR_STATE, /**< Module or peripheral not started. */
    APP_ERR_HAL    /**< A HAL call failed. */
} app_error_t;

#endif /* APP_ERROR_H */
