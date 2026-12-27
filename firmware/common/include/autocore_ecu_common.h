#ifndef AUTOCORE_ECU_COMMON_H
#define AUTOCORE_ECU_COMMON_H

#include "autocore_can_codec.h"

#define AUTOCORE_MAX_DTCS               16U
#define AUTOCORE_DTC_STATUS_FAILED      0x01U
#define AUTOCORE_DTC_STATUS_CONFIRMED   0x08U
#define AUTOCORE_DTC_STATUS_ACTIVE_MASK (AUTOCORE_DTC_STATUS_FAILED | AUTOCORE_DTC_STATUS_CONFIRMED)

#define AUTOCORE_RESET_REASON_NORMAL    0U
#define AUTOCORE_RESET_REASON_WATCHDOG  1U
#define AUTOCORE_RESET_REASON_FAULT     2U
#define AUTOCORE_RESET_REASON_DIAG_REQ  3U

/* Common UDS Negative Response Codes (ISO 14229-inspired). */
#define AUTOCORE_UDS_NRC_SERVICE_NOT_SUPPORTED 0x11U
#define AUTOCORE_UDS_NRC_SUBFUNC_NOT_SUPPORTED 0x12U
#define AUTOCORE_UDS_NRC_INCORRECT_LEN         0x13U

typedef struct {
    bool     used;
    uint16_t code;
    uint8_t  status;
} autocore_dtc_entry_t;

typedef struct {
    autocore_dtc_entry_t entries[AUTOCORE_MAX_DTCS];
} autocore_dtc_table_t;

typedef struct {
    autocore_time_us_t period_us;
    autocore_time_us_t last_tx_us;
    bool               initialized;
} autocore_periodic_t;

typedef struct {
    autocore_time_us_t timeout_us;
    autocore_time_us_t last_rx_us;
    bool               ever_seen;
    bool               timed_out;
} autocore_comm_mon_t;

typedef struct {
    bool    has_response;
    uint8_t reset_subfunc; /* 0 = none, 0x01 = hard, 0x03 = soft */
    autocore_can_frame_t resp_frame;
} autocore_uds_result_t;

void autocore_dtc_init(autocore_dtc_table_t *tbl);
void autocore_dtc_set(autocore_dtc_table_t *tbl, uint16_t code, bool confirmed);
void autocore_dtc_clear_code(autocore_dtc_table_t *tbl, uint16_t code);
void autocore_dtc_clear_all(autocore_dtc_table_t *tbl);
uint8_t autocore_dtc_count(const autocore_dtc_table_t *tbl, uint8_t mask);
bool autocore_dtc_is_active(const autocore_dtc_table_t *tbl, uint16_t code);

void autocore_periodic_init(autocore_periodic_t *p, autocore_time_us_t period_us);
void autocore_periodic_reset(autocore_periodic_t *p);
bool autocore_periodic_due(autocore_periodic_t *p, autocore_time_us_t now_us);

void autocore_comm_mon_init(autocore_comm_mon_t *m, autocore_time_us_t timeout_us);
void autocore_comm_mon_reset(autocore_comm_mon_t *m);
void autocore_comm_mon_on_rx(autocore_comm_mon_t *m, autocore_time_us_t now_us);
bool autocore_comm_mon_update(autocore_comm_mon_t *m,
                              autocore_time_us_t now_us,
                              bool armed);

/* Handles UDS-light single-frame requests (0x11, 0x14, 0x19 0x02). */
autocore_status_t autocore_uds_handle_request(const autocore_can_frame_t *req_frame,
                                              uint16_t expected_phys_req_id,
                                              uint16_t resp_id,
                                              bool allow_functional,
                                              autocore_dtc_table_t *dtc_tbl,
                                              autocore_uds_result_t *out_res);

/* Saturating helper for uint8 telemetry error/drop counters. */
static inline uint8_t autocore_sat_u8(uint32_t v) {
    return (v > 255U) ? 255U : (uint8_t)v;
}

static inline uint16_t autocore_clamp_u16(uint32_t v, uint16_t hi) {
    return (v > (uint32_t)hi) ? hi : (uint16_t)v;
}

#endif /* AUTOCORE_ECU_COMMON_H */
