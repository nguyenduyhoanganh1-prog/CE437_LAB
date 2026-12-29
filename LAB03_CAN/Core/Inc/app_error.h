/* Error codes shared by the application modules. */
#ifndef APP_ERROR_H
#define APP_ERROR_H

typedef enum {
    APP_OK = 0,
    APP_ERR_PARAM,
    APP_ERR_ID,
    APP_ERR_DLC,
    APP_ERR_EMPTY,
    APP_ERR_FULL,
    APP_ERR_BUSY,
    APP_ERR_STATE,
    APP_ERR_HAL
} app_error_t;

#endif /* APP_ERROR_H */
