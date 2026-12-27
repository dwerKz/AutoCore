#ifndef AUTOCORE_TYPES_H
#define AUTOCORE_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define AUTOCORE_CAN_MAX_STD_ID  0x7FFU
#define AUTOCORE_CAN_MAX_DLC     8U

#define AUTOCORE_SNA_U8          0xFFU
#define AUTOCORE_SNA_U12         0x0FFFU
#define AUTOCORE_SNA_U16         0xFFFFU

typedef uint64_t autocore_time_us_t;

typedef enum {
    AUTOCORE_OK = 0,
    AUTOCORE_ERR_NULL_PTR,
    AUTOCORE_ERR_INVALID_ARG,
    AUTOCORE_ERR_INVALID_ID,
    AUTOCORE_ERR_INVALID_LEN,
    AUTOCORE_ERR_INVALID_FRAME,
    AUTOCORE_ERR_OUT_OF_RANGE,
    AUTOCORE_ERR_E2E_CRC,
    AUTOCORE_ERR_E2E_SEQ,
    AUTOCORE_ERR_EMPTY,
    AUTOCORE_ERR_QUEUE_FULL,
    AUTOCORE_ERR_TIMEOUT,
    AUTOCORE_ERR_PERMISSION,
    AUTOCORE_ERR_NOT_FOUND,
    AUTOCORE_ERR_NOT_SUPPORTED,
    AUTOCORE_ERR_IO
} autocore_status_t;

typedef enum {
    AUTOCORE_BUS_POWERTRAIN = 0,
    AUTOCORE_BUS_CHASSIS    = 1,
    AUTOCORE_BUS_COUNT      = 2
} autocore_bus_id_t;

typedef enum {
    AUTOCORE_ECU_ENGINE        = 0,
    AUTOCORE_ECU_TCU           = 1,
    AUTOCORE_ECU_ABS           = 2,
    AUTOCORE_ECU_DASHBOARD     = 3,
    AUTOCORE_ECU_GATEWAY       = 4,
    AUTOCORE_ECU_SECURITY      = 5,
    AUTOCORE_ECU_TEST_INJECTOR = 6,
    AUTOCORE_ECU_COUNT         = 7
} autocore_ecu_id_t;

typedef enum {
    AUTOCORE_HEALTH_INITIALIZING = 0,
    AUTOCORE_HEALTH_OPERATIONAL  = 1,
    AUTOCORE_HEALTH_DEGRADED     = 2,
    AUTOCORE_HEALTH_FAULT        = 3,
    AUTOCORE_HEALTH_OFFLINE      = 4
} autocore_health_t;

typedef enum {
    AUTOCORE_SEC_SEV_NONE     = 0,
    AUTOCORE_SEC_SEV_INFO     = 1,
    AUTOCORE_SEC_SEV_LOW      = 2,
    AUTOCORE_SEC_SEV_MEDIUM   = 3,
    AUTOCORE_SEC_SEV_HIGH     = 4,
    AUTOCORE_SEC_SEV_CRITICAL = 5
} autocore_sec_severity_t;

typedef enum {
    AUTOCORE_SEC_CAT_NONE      = 0,
    AUTOCORE_SEC_CAT_FLOOD     = 1,
    AUTOCORE_SEC_CAT_REPLAY    = 2,
    AUTOCORE_SEC_CAT_SPOOF     = 3,
    AUTOCORE_SEC_CAT_ANOMALY   = 4,
    AUTOCORE_SEC_CAT_COMM_LOSS = 5,
    AUTOCORE_SEC_CAT_UNAUTH_ID = 6
} autocore_sec_category_t;

typedef enum {
    AUTOCORE_GEAR_P       = 0,
    AUTOCORE_GEAR_R       = 1,
    AUTOCORE_GEAR_N       = 2,
    AUTOCORE_GEAR_1       = 3,
    AUTOCORE_GEAR_2       = 4,
    AUTOCORE_GEAR_3       = 5,
    AUTOCORE_GEAR_4       = 6,
    AUTOCORE_GEAR_5       = 7,
    AUTOCORE_GEAR_6       = 8,
    AUTOCORE_GEAR_INVALID = 15
} autocore_gear_t;

typedef enum {
    AUTOCORE_SHIFT_MODE_P         = 0,
    AUTOCORE_SHIFT_MODE_R         = 1,
    AUTOCORE_SHIFT_MODE_N         = 2,
    AUTOCORE_SHIFT_MODE_D         = 3,
    AUTOCORE_SHIFT_MODE_M         = 4,
    AUTOCORE_SHIFT_MODE_LIMP_HOME = 5
} autocore_shift_mode_t;

#endif /* AUTOCORE_TYPES_H */
