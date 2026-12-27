#ifndef ECU_TCU_H
#define ECU_TCU_H

#include "autocore_ecu_common.h"

#define ECU_TCU_ID_HB           0x411U
#define ECU_TCU_ID_UDS_REQ      0x7E1U
#define ECU_TCU_ID_UDS_RESP     0x7E9U

#define ECU_TCU_DTC_SHIFT_REJ   0x0730U
#define ECU_TCU_DTC_COMM_ENG    0xC100U
#define ECU_TCU_DTC_COMM_ABS    0xC121U
#define ECU_TCU_DTC_LIMP        0x0700U

typedef struct {
    autocore_shift_mode_t requested_mode;
    autocore_gear_t       manual_target_gear;
    uint16_t              output_shaft_speed_x2;
    bool                  fault_inject_limp;
} ecu_tcu_inputs_t;

typedef struct {
    autocore_can_iface_t *can;
    autocore_health_t     health;
    autocore_dtc_table_t  dtcs;
    autocore_time_us_t    boot_us;
    uint8_t               reset_reason;

    autocore_e2e_tx_t     tx_e2e_status;
    autocore_e2e_tx_t     tx_e2e_hb;
    autocore_e2e_rx_t     rx_e2e_eng;
    autocore_e2e_rx_t     rx_e2e_wheels;

    autocore_periodic_t   timer_status;
    autocore_periodic_t   timer_hb;
    autocore_comm_mon_t   eng_mon;
    autocore_comm_mon_t   wheel_mon;

    ecu_tcu_inputs_t      inputs;
    autocore_gear_t       actual_gear;
    autocore_gear_t       target_gear;
    autocore_shift_mode_t active_mode;
    bool                  shift_in_progress;
    autocore_time_us_t    shift_end_us;
    bool                  tcu_degraded;
    bool                  shift_rejected;

    uint16_t              last_eng_rpm_x4;
    uint8_t               last_throttle_x2;
    uint8_t               last_eng_state;
    uint16_t              last_wheel_avg_x10;

    uint32_t              rx_err_count;
    uint32_t              tx_drop_count;
    uint32_t              tx_frames;
} ecu_tcu_t;

autocore_status_t ecu_tcu_init(ecu_tcu_t *ecu,
                               autocore_can_iface_t *can,
                               autocore_time_us_t now_us);
void ecu_tcu_reset(ecu_tcu_t *ecu,
                   autocore_time_us_t now_us,
                   uint8_t reset_reason);
void ecu_tcu_set_inputs(ecu_tcu_t *ecu, const ecu_tcu_inputs_t *in);
autocore_status_t ecu_tcu_step(ecu_tcu_t *ecu, autocore_time_us_t now_us);

#endif /* ECU_TCU_H */
