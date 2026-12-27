#ifndef ECU_GATEWAY_H
#define ECU_GATEWAY_H

#include "autocore_ecu_common.h"

#define ECU_GW_ID_HB              0x414U
#define ECU_GW_ID_UDS_REQ         0x7E4U
#define ECU_GW_ID_UDS_RESP        0x7ECU
#define ECU_GW_MAX_ROUTES         16U

#define ECU_GW_DTC_RATE_LIMIT     0xC401U
#define ECU_GW_DTC_BLOCKED_STORM  0xC402U
#define ECU_GW_DTC_MALFORMED      0xC403U

typedef struct {
    uint16_t          can_id;
    autocore_bus_id_t src_bus;
    autocore_bus_id_t dst_bus;
    uint16_t          nominal_period_ms;
    uint16_t          max_rate_hz;
} ecu_gw_route_def_t;

typedef struct {
    uint32_t           tokens_milli;
    uint32_t           capacity_milli;
    autocore_time_us_t last_refill_us;
    bool               initialized;
    uint32_t           forwarded_count;
    uint32_t           rate_dropped_count;
} ecu_gw_route_state_t;

typedef struct {
    autocore_can_iface_t *pt_can;
    autocore_can_iface_t *ch_can;
    autocore_health_t     health;
    autocore_dtc_table_t  dtcs;
    autocore_time_us_t    boot_us;
    uint8_t               reset_reason;

    autocore_e2e_tx_t     tx_e2e_hb_pt;
    autocore_e2e_tx_t     tx_e2e_hb_ch;
    autocore_periodic_t   timer_hb;

    ecu_gw_route_state_t  routes[ECU_GW_MAX_ROUTES];
    size_t                route_count;

    uint32_t              forwarded_pt_to_ch;
    uint32_t              forwarded_ch_to_pt;
    uint32_t              dropped_policy;
    uint32_t              dropped_rate_limit;
    uint32_t              dropped_malformed;
    uint32_t              tx_drop_count;
    uint32_t              rx_err_count;
} ecu_gateway_t;

/* Access to compiled-in routing table for verification tests & tools. */
size_t ecu_gateway_default_route_count(void);
const ecu_gw_route_def_t *ecu_gateway_default_routes(void);

autocore_status_t ecu_gateway_init(ecu_gateway_t *gw,
                                   autocore_can_iface_t *pt_can,
                                   autocore_can_iface_t *ch_can,
                                   autocore_time_us_t now_us);
void ecu_gateway_reset(ecu_gateway_t *gw,
                       autocore_time_us_t now_us,
                       uint8_t reset_reason);
autocore_status_t ecu_gateway_step(ecu_gateway_t *gw, autocore_time_us_t now_us);

#endif /* ECU_GATEWAY_H */
