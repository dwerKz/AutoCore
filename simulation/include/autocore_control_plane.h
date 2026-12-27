#ifndef AUTOCORE_CONTROL_PLANE_H
#define AUTOCORE_CONTROL_PLANE_H

#include "autocore_types.h"

typedef enum {
    AUTOCORE_FAULT_NONE        = 0,
    AUTOCORE_FAULT_OVERHEAT    = 1,
    AUTOCORE_FAULT_ENG_SENSOR  = 2,
    AUTOCORE_FAULT_ENG_MISFIRE = 3,
    AUTOCORE_FAULT_ABS_WHEEL_FL= 4,
    AUTOCORE_FAULT_TCU_LIMP    = 5,
    AUTOCORE_FAULT_ENG_OFFLINE = 6,
    AUTOCORE_FAULT_ABS_OFFLINE = 7
} autocore_fault_type_t;

typedef enum {
    AUTOCORE_ATTACK_NONE       = 0,
    AUTOCORE_ATTACK_FLOOD_PT   = 1,
    AUTOCORE_ATTACK_REPLAY     = 2,
    AUTOCORE_ATTACK_SPOOF_CRC  = 3,
    AUTOCORE_ATTACK_WRONG_BUS  = 4,
    AUTOCORE_ATTACK_UNKNOWN_ID = 5,
    AUTOCORE_ATTACK_ANOMALY    = 6
} autocore_attack_type_t;

typedef struct {
    bool                  ignition_on;
    float                 throttle_pct;     /* 0..100 */
    float                 brake_pct;        /* 0..100 */
    float                 road_friction_mu; /* 0.15..1.0 (0.22=ice, 0.55=wet, 0.95=dry) */
    autocore_shift_mode_t shift_mode;
    autocore_gear_t       manual_gear;
} autocore_driver_cmd_t;

typedef struct {
    bool                   paused;
    float                  speed_multiplier; /* 0.25..4.0 */
    autocore_driver_cmd_t  driver;
    autocore_fault_type_t  active_fault;
    autocore_attack_type_t active_attack;
    uint32_t               attack_ticks_left;
} autocore_control_state_t;

typedef struct {
    autocore_time_us_t sim_time_us;
    bool               paused;
    float              speed_multiplier;
    float              vehicle_speed_kmh;
    float              engine_rpm;
    float              throttle_pct;
    float              engine_load_pct;
    float              coolant_temp_c;
    float              oil_temp_c;
    float              fuel_rate_lh;
    float              brake_pressure_bar;
    float              wheel_speed_kmh[4];
    uint8_t            actual_gear;
    uint8_t            target_gear;
    uint8_t            shift_mode;
    uint8_t            engine_state;
    bool               abs_active;
    bool               abs_warning_lamp;
    bool               shift_in_progress;
    bool               tcu_degraded;
    uint8_t            warning_lamp_mask;
    uint8_t            comm_timeout_mask;
    uint16_t           total_dtcs;
    uint8_t            ecu_health[6];
    uint8_t            ecu_dtc_count[6];
    uint32_t           gw_fwd_pt_ch;
    uint32_t           gw_fwd_ch_pt;
    uint32_t           gw_drop_policy;
    uint32_t           gw_drop_rate;
    uint32_t           gw_drop_malformed;
    uint64_t           bus_pt_dispatched;
    uint64_t           bus_ch_dispatched;
    uint32_t           sec_frames_inspected;
    uint32_t           sec_total_events;
    uint32_t           sec_confirmed_attacks;
    uint8_t            sec_max_severity;
    uint8_t            sec_last_category;
    uint16_t           sec_last_offending_id;
    uint8_t            active_fault;
    uint8_t            active_attack;
    uint8_t            last_uds_resp_len;
    uint8_t            last_uds_resp[7];
    uint16_t           last_uds_resp_id;
} autocore_telemetry_t;

void autocore_control_init(autocore_control_state_t *ctrl);
const char *autocore_fault_name(autocore_fault_type_t f);
const char *autocore_attack_name(autocore_attack_type_t a);
const char *autocore_health_name(autocore_health_t h);
const char *autocore_sec_sev_name(autocore_sec_severity_t s);
const char *autocore_sec_cat_name(autocore_sec_category_t c);

#endif /* AUTOCORE_CONTROL_PLANE_H */
