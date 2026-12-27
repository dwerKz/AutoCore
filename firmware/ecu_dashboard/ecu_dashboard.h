#ifndef ECU_DASHBOARD_H
#define ECU_DASHBOARD_H

#include "autocore_ecu_common.h"

#define ECU_DASH_ID_HB              0x413U
#define ECU_DASH_ID_UDS_REQ         0x7E3U
#define ECU_DASH_ID_UDS_RESP        0x7EBU

#define ECU_DASH_LAMP_MIL           0x01U
#define ECU_DASH_LAMP_ABS           0x02U
#define ECU_DASH_LAMP_OVERHEAT      0x04U
#define ECU_DASH_LAMP_COMM_TIMEOUT  0x08U
#define ECU_DASH_LAMP_TCU_DEGRADED  0x10U
#define ECU_DASH_LAMP_SECURITY      0x20U

#define ECU_DASH_TMO_ENGINE         0x01U
#define ECU_DASH_TMO_TCU            0x02U
#define ECU_DASH_TMO_ABS            0x04U
#define ECU_DASH_TMO_SECURITY       0x08U

#define ECU_DASH_DTC_COMM_TIMEOUT   0xC140U

typedef struct {
    autocore_can_iface_t *can;
    autocore_health_t     health;
    autocore_dtc_table_t  dtcs;
    autocore_time_us_t    boot_us;
    uint8_t               reset_reason;

    autocore_e2e_tx_t     tx_e2e_status;
    autocore_e2e_tx_t     tx_e2e_hb;

    autocore_e2e_rx_t     rx_e2e_brake;
    autocore_e2e_rx_t     rx_e2e_wheels;
    autocore_e2e_rx_t     rx_e2e_eng;
    autocore_e2e_rx_t     rx_e2e_therm;
    autocore_e2e_rx_t     rx_e2e_tcu;
    autocore_e2e_rx_t     rx_e2e_hb[6];
    autocore_e2e_rx_t     rx_e2e_sec;

    autocore_periodic_t   timer_status;
    autocore_periodic_t   timer_hb;

    autocore_comm_mon_t   mon_eng;
    autocore_comm_mon_t   mon_tcu;
    autocore_comm_mon_t   mon_abs;
    autocore_comm_mon_t   mon_sec;

    /* Latest received decoded snapshots */
    autocore_msg_brake_abs_status_t last_brake;
    autocore_msg_wheel_speeds_t     last_wheels;
    autocore_msg_engine_status_t    last_eng;
    autocore_msg_engine_thermal_t   last_therm;
    autocore_msg_tcu_status_t       last_tcu;
    autocore_msg_heartbeat_t        peer_hb[6];
    bool                            peer_hb_seen[6];
    autocore_msg_security_summary_t last_sec;
    bool                            has_brake;
    bool                            has_wheels;

    uint8_t  warning_lamp_mask;
    uint8_t  comm_timeout_mask;
    uint16_t aggregated_dtc_count;
    uint16_t displayed_speed_x100;

    uint32_t rx_err_count;
    uint32_t tx_drop_count;
    uint32_t tx_frames;
} ecu_dashboard_t;

autocore_status_t ecu_dashboard_init(ecu_dashboard_t *ecu,
                                     autocore_can_iface_t *can,
                                     autocore_time_us_t now_us);
void ecu_dashboard_reset(ecu_dashboard_t *ecu,
                         autocore_time_us_t now_us,
                         uint8_t reset_reason);
autocore_status_t ecu_dashboard_step(ecu_dashboard_t *ecu, autocore_time_us_t now_us);

#endif /* ECU_DASHBOARD_H */
