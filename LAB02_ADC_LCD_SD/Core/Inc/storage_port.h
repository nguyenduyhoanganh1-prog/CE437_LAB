/**
 * @file  storage_port.h
 * @brief CSV file 0:/ADC_LOG.CSV on the microSD card (FatFs).
 *
 * An error never stops the measurement: the file is given up, the FatFs code is
 * kept for the log and a new mount is tried every STORAGE_RETRY_MS.
 */
#ifndef STORAGE_PORT_H
#define STORAGE_PORT_H

#include <stdint.h>

#include "app_error.h"
#include "ff_gen_drv.h"
#include "record.h"

#define STORAGE_FILE_NAME     "0:/ADC_LOG.CSV"
#define STORAGE_RETRY_MS      (10000U)
#define STORAGE_SYNC_ROWS     (50U)  /* 5 s at 10 rows per second. */
#define STORAGE_SYNC_ROWS_MAX (1000U)

typedef enum {
    STORAGE_ERROR = 0, /**< No card, mount, open or write error. */
    STORAGE_OK,        /**< File open. */
    STORAGE_STOPPED    /**< Closed on request: the card may be removed. */
} storage_state_t;

typedef struct {
    storage_state_t state;
    FRESULT code;        /**< Code of the newest error, FR_OK if there was none. */
    const char *action;  /**< Function that failed: "mount", "open", ... */
    uint32_t rows;       /**< Rows written since the start. */
    uint32_t rows_lost;  /**< Rows not written because of an error. */
    uint32_t errors;     /**< Failures, for noticing a new one. */
    uint32_t sync_rows;  /**< Rows between two f_sync(). */
} storage_status_t;

/** @brief Select the disk driver. The first mount is done by storage_port_process(). */
app_error_t storage_port_init(const Diskio_drvTypeDef *driver, uint32_t now_ms);

/** @brief Mount the card if it is time to try. */
void storage_port_process(uint32_t now_ms);

/** @brief Append one row; f_sync() after every STORAGE_SYNC_ROWS rows. */
void storage_port_write(const record_t *record);

/** @brief Close the file, so the card can be removed. */
void storage_port_stop(void);

/** @brief Leave STOPPED or ERROR and mount at the next storage_port_process(). */
void storage_port_restart(void);

/** @brief Rows between two f_sync(), 1..STORAGE_SYNC_ROWS_MAX. */
app_error_t storage_port_set_sync(uint32_t rows);

/** @brief Copy the present state. */
void storage_port_get_status(storage_status_t *status);

/** @brief Name of a FatFs code, for example "NOT_READY". */
const char *storage_port_code_name(FRESULT code);

#endif /* STORAGE_PORT_H */
