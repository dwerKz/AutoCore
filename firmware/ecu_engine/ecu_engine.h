#ifndef ECU_ENGINE_H
#define ECU_ENGINE_H

#include "autocore_ecu_common.h"

#define ECU_ENGINE_ID_HB            0x410U
#define ECU_ENGINE_ID_UDS_REQ       0x7E0U
#define ECU_ENGINE_ID_UDS_RESP      0x7E8U

#define ECU_ENGINE_STATE_OFF        0U
#define ECU_ENGINE_STATE_IDLE       1U
#define ECU_ENGINE_STATE_ACCEL      2U
#define ECU_ENGINE_STATE_CRUISE     3U
#define ECU_ENGINE_STATE_DECEL      4U
#define ECU_ENGINE_STATE_LIMITER    5U
#define ECU_ENGINE_STATE_OVERHEAT   6U
#define ECU_ENGINE_STATE_FAULT      7U

#define ECU_ENGINE_FAULT_OVERHEAT   0x01U
#define ECU_ENGINE_FAULT_SENSOR     0x02U
#define ECU_ENGINE_FAULT_MISFIRE    0x04U
#define ECU_ENGINE_FAULT_COMM_TCU   0x08U

#define ECU_ENGINE_DTC_OVERHEAT     0x0217U
#define ECU_ENGINE_DTC_SENSOR       0x0100U
#define ECU_ENGINE_DTC_MISFIRE      0x0300U
#define ECU_ENGINE_DTC_COMM_TCU     0xC101U

#define ECU_ENGINE_LIMITER_RPM_X4   27200U /* 6800.00 rpm */
#define ECU_ENGINE_OVERHEAT_RAW     155U   /* 115 degC (offset -40) */
#define ECU_ENGINE_RECOVER_TEMP_RAW 145U   /* 105 degC hysteresis */

typedef struct {
    bool     ignition_on;
    uint16_t rpm_x4;
    uint8_t  throttle_x2;
    uint8_t  load_x2;
    uint8_t  coolant_temp_raw;
    uint8_t  oil_temp_raw;
    uint16_t fuel_rate_x100;
    uint8_t  fault_inject_mask; /* bits 0..2: overheat, sensor, misfire */
} ecu_engine_inputs_t;

typedef struct {
    autocore_can_iface_t *can;
    autocore_health_t     health;
    autocore_dtc_table_t  dtcs;
    autocore_time_us_t    boot_us;
    autocore_time_us_t    last_step_us;
    uint8_t               reset_reason;

    autocore_e2e_tx_t     tx_e2e_status;
    autocore_e2e_tx_t     tx_e2e_thermal;
    autocore_e2e_tx_t     tx_e2e_hb;
    autocore_e2e_rx_t     rx_e2e_tcu;

    autocore_periodic_t   timer_status;
    autocore_periodic_t   timer_thermal;
    autocore_periodic_t   timer_hb;
    autocore_comm_mon_t   tcu_mon;

    ecu_engine_inputs_t   inputs;
    uint16_t              prev_rpm_x4;
    uint8_t               engine_state;
    uint8_t               fault_flags;
    bool                  overheat_latched;
    bool                  torque_cut_active;
    uint8_t               last_tcu_gear;
    bool                  tcu_shift_in_progress;

    uint32_t              rx_err_count;
    uint32_t              tx_drop_count;
    uint32_t              tx_frames;
    bool                  initialized_once;
} ecu_engine_t;

autocore_status_t ecu_engine_init(ecu_engine_t *ecu,
                                  autocore_can_iface_t *can,
                                  autocore_time_us_t now_us);
void ecu_engine_reset(ecu_engine_t *ecu,
                      autocore_time_us_t now_us,
                      uint8_t reset_reason);
void ecu_engine_set_inputs(ecu_engine_t *ecu, const ecu_engine_inputs_t *in);
autocore_status_t ecu_engine_step(ecu_engine_t *ecu, autocore_time_us_t now_us);

#endif /* ECU_ENGINE_H */
