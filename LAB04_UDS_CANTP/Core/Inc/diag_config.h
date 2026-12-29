/**
 * @file  diag_config.h
 * @brief Every number fixed by the Lab 4 specification, in one place.
 */
#ifndef DIAG_CONFIG_H
#define DIAG_CONFIG_H

/* CAN identifiers, standard 11-bit. */
#define DIAG_REQUEST_ID  (0x712U) /* Tester (CAN1) -> ECU (CAN2). */
#define DIAG_RESPONSE_ID (0x7A2U) /* ECU (CAN2) -> Tester (CAN1). */

/* CanTp parameters that each receiver announces in its Flow Control frame. */
#define DIAG_TP_BLOCK_SIZE (8U)
#define DIAG_TP_ST_MIN_MS  (25U) /* 0x19 */

/* CanTp supervision. Longer than STmin, shorter than the response timeout, so
 * that the transport error is always reported before the service timeout. */
#define DIAG_TP_TIMEOUT_MS (100U)

/* Tester side: time from the last request frame to the complete response. */
#define DIAG_RESPONSE_TIMEOUT_MS (150U)
#define DIAG_AUTO_READ_PERIOD_MS (1000U)

/* SecurityAccess: no new seed for this long after a wrong key. */
#define DIAG_LOCKOUT_MS (10000U)

/* Data identifiers. */
#define DIAG_DID_ADC         (0xF001U)
#define DIAG_DID_CONFIG      (0xF002U)
#define DIAG_DID_ADC_SIZE    (3U)
#define DIAG_DID_CONFIG_SIZE (6U)

#endif /* DIAG_CONFIG_H */
