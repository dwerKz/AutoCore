#ifndef ECU_ABS_H
#define ECU_ABS_H

#include "autocore_ecu_common.h"

#define ECU_ABS_ID_HB              0x412U
#define ECU_ABS_ID_UDS_REQ         0x7E2U
#define ECU_ABS_ID_UDS_RESP        0x7EAU

#define ECU_ABS_DTC_WHEEL_FL       0x5035U /* C0035 style mapped into u16 */
#define ECU_ABS_DTC_WHEEL_FR       0x5040U
#define ECU_ABS_DTC_WHEEL_RL       0x5045U
#define ECU_ABS_DTC_WHEEL_RR       0x5050U

typedef struct {
    uint8_t  brake_pedal_pct_x2;      /* 0..200 (0.5 %/bit) */
    uint16_t vehicle_ref_speed_x100;  /* 0..30000 (0.01 km/h/bit) */
    uint16_t wheel_speed_x10[4];      /* FL, FR, RL, RR (0.1 km/h/bit) */
    uint8_t  sensor_fault_inject_mask;/* bits 0..3 */
} ecu_abs_inputs_t;

typedef struct {
    autocore_can_iface_t *can;
    autocore_health_t     health;
    autocore_dtc_table_t  dtcs;
    autocore_time_us_t    boot_us;
    uint8_t               reset_reason;

    autocore_e2e_tx_t     tx_e2e_brake;
    autocore_e2e_tx_t     tx_e2e_wheels;
    autocore_e2e_tx_t     tx_e2e_hb;

    autocore_periodic_t   timer_20ms;
    autocore_periodic_t   timer_hb;

    ecu_abs_inputs_t      inputs;
    uint16_t              mod_brake_bar_x10;
    uint8_t               wheel_lock_mask;
    uint8_t               sensor_fault_mask;
    bool                  abs_active;
    bool                  abs_warning_lamp;
    bool                  abs_release_phase;

    uint32_t              rx_err_count;
    uint32_t              tx_drop_count;
    uint32_t              tx_frames;
} ecu_abs_t;

autocore_status_t ecu_abs_init(ecu_abs_t *ecu,
                               autocore_can_iface_t *can,
                               autocore_time_us_t now_us);
void ecu_abs_reset(ecu_abs_t *ecu,
                   autocore_time_us_t now_us,
                   uint8_t reset_reason);
void ecu_abs_set_inputs(ecu_abs_t *ecu, const ecu_abs_inputs_t *in);
autocore_status_t ecu_abs_step(ecu_abs_t *ecu, autocore_time_us_t now_us);

#endif /* ECU_ABS_H */
