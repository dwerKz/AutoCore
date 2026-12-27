#ifndef AUTOCORE_CAN_CODEC_H
#define AUTOCORE_CAN_CODEC_H

#include "autocore_e2e.h"

/* Standard 11-bit CAN IDs (project-specific, prioritized by safety role). */
#define AUTOCORE_ID_BRAKE_ABS_STATUS  0x080U
#define AUTOCORE_ID_WHEEL_SPEEDS      0x084U
#define AUTOCORE_ID_ENGINE_STATUS     0x100U
#define AUTOCORE_ID_ENGINE_THERMAL    0x104U
#define AUTOCORE_ID_TCU_STATUS        0x200U
#define AUTOCORE_ID_DASHBOARD_STATUS  0x400U
#define AUTOCORE_ID_HB_BASE           0x410U
#define AUTOCORE_ID_HB_MAX            0x415U
#define AUTOCORE_ID_SECURITY_SUMMARY  0x500U

#define AUTOCORE_ID_UDS_FUNC_REQ      0x7DFU
#define AUTOCORE_ID_UDS_REQ_BASE      0x7E0U
#define AUTOCORE_ID_UDS_REQ_MAX       0x7E5U
#define AUTOCORE_ID_UDS_RESP_BASE     0x7E8U
#define AUTOCORE_ID_UDS_RESP_MAX      0x7EDU

/* Raw encoded range ceilings (physical values scaled to unsigned integers). */
#define AUTOCORE_ENGINE_RPM_MAX_RAW   32000U  /* 8000.00 rpm at 0.25 rpm/bit */
#define AUTOCORE_PCT_MAX_RAW          200U    /* 100.0 % at 0.5 %/bit */
#define AUTOCORE_TEMP_RAW_MAX         250U    /* -40..210 degC (offset -40) */
#define AUTOCORE_FUEL_RATE_MAX_RAW    10000U  /* 100.00 L/h at 0.01 L/h/bit */
#define AUTOCORE_SHAFT_RPM_MAX_RAW    20000U  /* 10000.0 rpm at 0.5 rpm/bit */
#define AUTOCORE_BRAKE_BAR_MAX_RAW    2000U   /* 200.0 bar at 0.1 bar/bit */
#define AUTOCORE_SPEED_X100_MAX_RAW   30000U  /* 300.00 km/h at 0.01 km/h/bit */
#define AUTOCORE_WHEEL_X10_MAX_RAW    3000U   /* 300.0 km/h at 0.1 km/h/bit */

/* UDS-light single-frame constants (ISO 14229-inspired subset). */
#define AUTOCORE_UDS_MAX_SF_LEN       7U
#define AUTOCORE_UDS_PAD_BYTE         0xAAU
#define AUTOCORE_UDS_SID_ECU_RESET    0x11U
#define AUTOCORE_UDS_SID_CLEAR_DTC    0x14U
#define AUTOCORE_UDS_SID_READ_DTC     0x19U
#define AUTOCORE_UDS_SID_NEG_RESP     0x7FU

typedef struct {
    uint16_t brake_pressure_x10;     /* 0.1 bar/bit, or AUTOCORE_SNA_U16 */
    uint16_t vehicle_ref_speed_x100; /* 0.01 km/h/bit, or AUTOCORE_SNA_U16 */
    uint8_t  wheel_lock_mask;        /* bits 0..3: FL, FR, RL, RR */
    uint8_t  sensor_fault_mask;      /* bits 0..3: FL, FR, RL, RR */
    bool     abs_active;
    bool     abs_warning_lamp;
} autocore_msg_brake_abs_status_t;

typedef struct {
    uint16_t fl_x10; /* 0.1 km/h/bit (12-bit), or AUTOCORE_SNA_U12 */
    uint16_t fr_x10;
    uint16_t rl_x10;
    uint16_t rr_x10;
} autocore_msg_wheel_speeds_t;

typedef struct {
    uint16_t rpm_x4;       /* 0.25 rpm/bit, or AUTOCORE_SNA_U16 */
    uint8_t  throttle_x2;  /* 0.5 %/bit, or AUTOCORE_SNA_U8 */
    uint8_t  load_x2;      /* 0.5 %/bit, or AUTOCORE_SNA_U8 */
    uint8_t  engine_state; /* 0..7 */
    uint8_t  fault_flags;  /* bits 0..3 */
} autocore_msg_engine_status_t;

typedef struct {
    uint8_t  coolant_temp_raw; /* offset -40 degC, 0..250 or AUTOCORE_SNA_U8 */
    uint8_t  oil_temp_raw;     /* offset -40 degC, 0..250 or AUTOCORE_SNA_U8 */
    uint16_t fuel_rate_x100;   /* 0.01 L/h/bit, 0..10000 or AUTOCORE_SNA_U16 */
} autocore_msg_engine_thermal_t;

typedef struct {
    uint8_t  actual_gear;           /* autocore_gear_t (0..8 or 15) */
    uint8_t  target_gear;           /* autocore_gear_t (0..8 or 15) */
    uint8_t  shift_mode;            /* autocore_shift_mode_t (0..5) */
    bool     shift_in_progress;
    bool     tcu_degraded;
    bool     shift_rejected;
    uint16_t output_shaft_speed_x2; /* 0.5 rpm/bit, 0..20000 or AUTOCORE_SNA_U16 */
} autocore_msg_tcu_status_t;

typedef struct {
    uint8_t  warning_lamp_mask;   /* bits 0..5 */
    uint8_t  comm_timeout_mask;   /* bits 0..3 */
    uint16_t active_dtc_count;
    uint16_t displayed_speed_x100;/* 0.01 km/h/bit, or AUTOCORE_SNA_U16 */
} autocore_msg_dashboard_status_t;

typedef struct {
    autocore_health_t health_state;
    uint8_t           active_dtc_count;
    uint16_t          uptime_s;
    uint8_t           rx_err_count;
    uint8_t           tx_drop_count;
    uint8_t           reset_reason; /* 0..3 */
} autocore_msg_heartbeat_t;

typedef struct {
    autocore_sec_severity_t max_severity;
    autocore_sec_category_t category;
    uint8_t                 bus_id;           /* 0=POWERTRAIN, 1=CHASSIS, 2=BOTH */
    uint16_t                offending_can_id; /* 0..0x7FF */
    uint8_t                 active_incidents;
    bool                    confirmed_attack; /* false=anomaly, true=high-confidence */
} autocore_msg_security_summary_t;

typedef struct {
    uint8_t len;                           /* 1..7 bytes */
    uint8_t payload[AUTOCORE_UDS_MAX_SF_LEN];
} autocore_uds_sf_t;

autocore_status_t autocore_encode_brake_abs_status(const autocore_msg_brake_abs_status_t *msg,
                                                   autocore_e2e_tx_t *tx_e2e,
                                                   autocore_can_frame_t *out_frame);
autocore_status_t autocore_decode_brake_abs_status(const autocore_can_frame_t *frame,
                                                   autocore_e2e_rx_t *rx_e2e,
                                                   autocore_e2e_status_t *out_e2e,
                                                   autocore_msg_brake_abs_status_t *out_msg);

autocore_status_t autocore_encode_wheel_speeds(const autocore_msg_wheel_speeds_t *msg,
                                               autocore_e2e_tx_t *tx_e2e,
                                               autocore_can_frame_t *out_frame);
autocore_status_t autocore_decode_wheel_speeds(const autocore_can_frame_t *frame,
                                               autocore_e2e_rx_t *rx_e2e,
                                               autocore_e2e_status_t *out_e2e,
                                               autocore_msg_wheel_speeds_t *out_msg);

autocore_status_t autocore_encode_engine_status(const autocore_msg_engine_status_t *msg,
                                                autocore_e2e_tx_t *tx_e2e,
                                                autocore_can_frame_t *out_frame);
autocore_status_t autocore_decode_engine_status(const autocore_can_frame_t *frame,
                                                autocore_e2e_rx_t *rx_e2e,
                                                autocore_e2e_status_t *out_e2e,
                                                autocore_msg_engine_status_t *out_msg);

autocore_status_t autocore_encode_engine_thermal(const autocore_msg_engine_thermal_t *msg,
                                                 autocore_e2e_tx_t *tx_e2e,
                                                 autocore_can_frame_t *out_frame);
autocore_status_t autocore_decode_engine_thermal(const autocore_can_frame_t *frame,
                                                 autocore_e2e_rx_t *rx_e2e,
                                                 autocore_e2e_status_t *out_e2e,
                                                 autocore_msg_engine_thermal_t *out_msg);

autocore_status_t autocore_encode_tcu_status(const autocore_msg_tcu_status_t *msg,
                                             autocore_e2e_tx_t *tx_e2e,
                                             autocore_can_frame_t *out_frame);
autocore_status_t autocore_decode_tcu_status(const autocore_can_frame_t *frame,
                                             autocore_e2e_rx_t *rx_e2e,
                                             autocore_e2e_status_t *out_e2e,
                                             autocore_msg_tcu_status_t *out_msg);

autocore_status_t autocore_encode_dashboard_status(const autocore_msg_dashboard_status_t *msg,
                                                   autocore_e2e_tx_t *tx_e2e,
                                                   autocore_can_frame_t *out_frame);
autocore_status_t autocore_decode_dashboard_status(const autocore_can_frame_t *frame,
                                                   autocore_e2e_rx_t *rx_e2e,
                                                   autocore_e2e_status_t *out_e2e,
                                                   autocore_msg_dashboard_status_t *out_msg);

autocore_status_t autocore_encode_heartbeat(uint16_t can_id,
                                            const autocore_msg_heartbeat_t *msg,
                                            autocore_e2e_tx_t *tx_e2e,
                                            autocore_can_frame_t *out_frame);
autocore_status_t autocore_decode_heartbeat(const autocore_can_frame_t *frame,
                                            autocore_e2e_rx_t *rx_e2e,
                                            autocore_e2e_status_t *out_e2e,
                                            autocore_msg_heartbeat_t *out_msg);

autocore_status_t autocore_encode_security_summary(const autocore_msg_security_summary_t *msg,
                                                   autocore_e2e_tx_t *tx_e2e,
                                                   autocore_can_frame_t *out_frame);
autocore_status_t autocore_decode_security_summary(const autocore_can_frame_t *frame,
                                                   autocore_e2e_rx_t *rx_e2e,
                                                   autocore_e2e_status_t *out_e2e,
                                                   autocore_msg_security_summary_t *out_msg);

autocore_status_t autocore_encode_uds_sf(uint16_t can_id,
                                         const autocore_uds_sf_t *msg,
                                         autocore_can_frame_t *out_frame);
autocore_status_t autocore_decode_uds_sf(const autocore_can_frame_t *frame,
                                         autocore_uds_sf_t *out_msg);

#endif /* AUTOCORE_CAN_CODEC_H */
