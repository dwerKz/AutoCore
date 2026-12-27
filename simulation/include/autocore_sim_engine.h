#ifndef AUTOCORE_SIM_ENGINE_H
#define AUTOCORE_SIM_ENGINE_H

#include "autocore_can_inmem.h"
#include "autocore_control_plane.h"
#include "autocore_fault_injector.h"
#include "autocore_plant.h"
#include "ecu_abs.h"
#include "ecu_dashboard.h"
#include "ecu_engine.h"
#include "ecu_gateway.h"
#include "ecu_security.h"
#include "ecu_tcu.h"

#define AUTOCORE_SIM_STEP_US 10000ULL /* 10 ms deterministic simulation step */

typedef struct {
    autocore_inmem_bus_t     bus_pt;
    autocore_inmem_bus_t     bus_ch;

    autocore_can_iface_t     if_eng;
    autocore_can_iface_t     if_tcu;
    autocore_can_iface_t     if_abs;
    autocore_can_iface_t     if_dash;
    autocore_can_iface_t     if_gw_pt;
    autocore_can_iface_t     if_gw_ch;
    autocore_can_iface_t     if_sec_tap_pt;
    autocore_can_iface_t     if_sec_tap_ch;
    autocore_can_iface_t     if_sec_tx_ch;
    autocore_can_iface_t     if_plant_tap_pt;
    autocore_can_iface_t     if_plant_tap_ch;
    autocore_can_iface_t     if_inj_pt;
    autocore_can_iface_t     if_inj_ch;
    autocore_can_iface_t     if_inj_tap_pt;
    autocore_can_iface_t     if_tester_ch;

    ecu_engine_t              eng;
    ecu_tcu_t                 tcu;
    ecu_abs_t                 abs;
    ecu_dashboard_t           dash;
    ecu_gateway_t             gw;
    ecu_security_t            sec;

    autocore_plant_t          plant;
    autocore_fault_injector_t injector;
    autocore_control_state_t  ctrl;

    autocore_time_us_t        sim_time_us;
    uint8_t                   last_uds_resp_len;
    uint8_t                   last_uds_resp[7];
    uint16_t                  last_uds_resp_id;
} autocore_sim_t;

autocore_status_t autocore_sim_init(autocore_sim_t *sim);
void autocore_sim_reset(autocore_sim_t *sim);
void autocore_sim_step_10ms(autocore_sim_t *sim);
void autocore_sim_run_ms(autocore_sim_t *sim, uint32_t duration_ms);
void autocore_sim_get_telemetry(const autocore_sim_t *sim, autocore_telemetry_t *out);
autocore_status_t autocore_sim_send_uds(autocore_sim_t *sim,
                                        uint16_t req_id,
                                        const uint8_t *payload,
                                        uint8_t len);
bool autocore_sim_load_scenario(autocore_sim_t *sim, const char *scenario_name);

#endif /* AUTOCORE_SIM_ENGINE_H */
