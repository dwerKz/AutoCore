#ifndef ECU_SECURITY_H
#define ECU_SECURITY_H

#include "autocore_ecu_common.h"

#define ECU_SEC_ID_HB              0x415U
#define ECU_SEC_ID_SUMMARY         0x500U

#define ECU_SEC_MAX_TRACKED_IDS    20U
#define ECU_SEC_EVENT_RING_SIZE    64U
#define ECU_SEC_CORR_RING_SIZE     64U
#define ECU_SEC_MSG_LEN            72U
#define ECU_SEC_STAGING_MAX        128U

#define ECU_SEC_DTC_ATTACK         0xC500U
#define ECU_SEC_DTC_COMM_LOSS      0xC501U

/* Detailed event sub-codes */
#define ECU_SEC_DET_UNKNOWN_ID       1U
#define ECU_SEC_DET_WRONG_BUS        2U
#define ECU_SEC_DET_GW_BYPASS        3U
#define ECU_SEC_DET_FLOOD_RATE       4U
#define ECU_SEC_DET_FLOOD_BUS        5U
#define ECU_SEC_DET_REPLAY_DUP       6U
#define ECU_SEC_DET_SEQ_JUMP         7U
#define ECU_SEC_DET_SEQ_LOST         8U
#define ECU_SEC_DET_CRC_ERROR        9U
#define ECU_SEC_DET_SIGNAL_RANGE     10U
#define ECU_SEC_DET_SIGNAL_JUMP      11U
#define ECU_SEC_DET_WHEEL_MISMATCH   12U
#define ECU_SEC_DET_COMM_LOSS        13U

typedef struct {
    autocore_time_us_t      timestamp_us;
    autocore_sec_severity_t severity;
    autocore_sec_category_t category;
    uint8_t                 bus_id;
    uint16_t                can_id;
    uint8_t                 detail_code;
    bool                    confirmed;
    uint32_t                observed_value;
    uint32_t                expected_value;
    char                    message[ECU_SEC_MSG_LEN];
} autocore_sec_event_t;

typedef struct {
    bool               used;
    uint16_t           can_id;
    uint8_t            bus_id;
    autocore_time_us_t last_rx_us;
    autocore_time_us_t win_start_us;
    uint32_t           win_count;
    uint32_t           crc_err_count;
    uint32_t           rapid_hits;
    bool               has_last_frame;
    uint8_t            last_data[8];
    autocore_e2e_rx_t  e2e_rx;
    bool               comm_lost;
} ecu_sec_id_tracker_t;

typedef struct {
    bool               used;
    uint16_t           can_id;
    uint8_t            src_bus;
    uint8_t            dlc;
    uint8_t            data[8];
    autocore_time_us_t seen_us;
} ecu_sec_corr_entry_t;

typedef struct {
    /* Strictly listen-only taps enforced at init. */
    autocore_can_iface_t *tap_pt;
    autocore_can_iface_t *tap_ch;
    /* Optional TX handle on Chassis ONLY for 0x415 HB & 0x500 summary (NULL = silent mode). */
    autocore_can_iface_t *report_tx_ch;

    autocore_health_t     health;
    autocore_dtc_table_t  dtcs;
    autocore_time_us_t    boot_us;
    uint8_t               reset_reason;

    autocore_e2e_tx_t     tx_e2e_hb;
    autocore_e2e_tx_t     tx_e2e_summary;
    autocore_periodic_t   timer_hb;
    autocore_periodic_t   timer_summary;
    autocore_time_us_t    last_summary_tx_us;
    bool                  summary_dirty;

    /* Per-bus tracked ID state */
    ecu_sec_id_tracker_t  trackers[AUTOCORE_BUS_COUNT][ECU_SEC_MAX_TRACKED_IDS];
    /* Cross-bus correlation ring buffer to catch gateway bypass spoofing */
    ecu_sec_corr_entry_t  corr_ring[ECU_SEC_CORR_RING_SIZE];
    size_t                corr_head;

    /* Bus-wide flood window */
    autocore_time_us_t    bus_win_start_us[AUTOCORE_BUS_COUNT];
    uint32_t              bus_win_count[AUTOCORE_BUS_COUNT];

    /* Physical signal plausibility memory */
    bool                  has_prev_rpm;
    uint16_t              prev_rpm_x4;
    autocore_time_us_t    prev_rpm_us;
    bool                  has_prev_ref_speed;
    uint16_t              prev_ref_speed_x100;
    autocore_time_us_t    prev_ref_speed_us;
    bool                  has_prev_coolant;
    uint8_t               prev_coolant_raw;
    autocore_time_us_t    prev_coolant_us;

    /* Summary state */
    autocore_sec_severity_t max_severity;
    autocore_sec_category_t last_category;
    uint8_t                 last_offending_bus;
    uint16_t                last_offending_id;
    bool                    last_confirmed;
    uint32_t                total_events;
    uint32_t                confirmed_attacks;
    uint32_t                total_frames_inspected;
    uint32_t                tx_drop_count;

    /* Structured event ring buffer for Control Plane IPC / tests */
    autocore_sec_event_t  events[ECU_SEC_EVENT_RING_SIZE];
    size_t                event_head;
    size_t                event_tail;
    size_t                event_count;
} ecu_security_t;

autocore_status_t ecu_security_init(ecu_security_t *sec,
                                    autocore_can_iface_t *tap_pt,
                                    autocore_can_iface_t *tap_ch,
                                    autocore_can_iface_t *report_tx_ch,
                                    autocore_time_us_t now_us);
void ecu_security_reset(ecu_security_t *sec, autocore_time_us_t now_us);
autocore_status_t ecu_security_step(ecu_security_t *sec,
                                    autocore_time_us_t now_us,
                                    bool check_comm_loss);
autocore_status_t ecu_security_pop_event(ecu_security_t *sec,
                                         autocore_sec_event_t *out_ev);

#endif /* ECU_SECURITY_H */
