#include "ecu_gateway.h"

#include <string.h>

/* Matches config/routing_config/gateway_routes.json identically (13 rules). */
static const ecu_gw_route_def_t DEFAULT_ROUTES[] = {
    { 0x080U, AUTOCORE_BUS_CHASSIS,    AUTOCORE_BUS_POWERTRAIN, 20U,  75U },
    { 0x084U, AUTOCORE_BUS_CHASSIS,    AUTOCORE_BUS_POWERTRAIN, 20U,  75U },
    { 0x100U, AUTOCORE_BUS_POWERTRAIN, AUTOCORE_BUS_CHASSIS,    50U,  30U },
    { 0x104U, AUTOCORE_BUS_POWERTRAIN, AUTOCORE_BUS_CHASSIS,    500U, 3U  },
    { 0x200U, AUTOCORE_BUS_POWERTRAIN, AUTOCORE_BUS_CHASSIS,    50U,  30U },
    { 0x410U, AUTOCORE_BUS_POWERTRAIN, AUTOCORE_BUS_CHASSIS,    250U, 6U  },
    { 0x411U, AUTOCORE_BUS_POWERTRAIN, AUTOCORE_BUS_CHASSIS,    250U, 6U  },
    { 0x412U, AUTOCORE_BUS_CHASSIS,    AUTOCORE_BUS_POWERTRAIN, 250U, 6U  },
    { 0x7DFU, AUTOCORE_BUS_CHASSIS,    AUTOCORE_BUS_POWERTRAIN, 0U,   20U },
    { 0x7E0U, AUTOCORE_BUS_CHASSIS,    AUTOCORE_BUS_POWERTRAIN, 0U,   20U },
    { 0x7E1U, AUTOCORE_BUS_CHASSIS,    AUTOCORE_BUS_POWERTRAIN, 0U,   20U },
    { 0x7E8U, AUTOCORE_BUS_POWERTRAIN, AUTOCORE_BUS_CHASSIS,    0U,   20U },
    { 0x7E9U, AUTOCORE_BUS_POWERTRAIN, AUTOCORE_BUS_CHASSIS,    0U,   20U }
};

static const size_t DEFAULT_ROUTE_COUNT = sizeof(DEFAULT_ROUTES) / sizeof(DEFAULT_ROUTES[0]);

size_t ecu_gateway_default_route_count(void) {
    return DEFAULT_ROUTE_COUNT;
}

const ecu_gw_route_def_t *ecu_gateway_default_routes(void) {
    return DEFAULT_ROUTES;
}

static void gw_reset_internal(ecu_gateway_t *gw,
                              autocore_time_us_t now_us,
                              uint8_t reset_reason) {
    gw->health = AUTOCORE_HEALTH_INITIALIZING;
    gw->boot_us = now_us;
    gw->reset_reason = reset_reason;
    autocore_dtc_init(&gw->dtcs);

    autocore_e2e_tx_init(&gw->tx_e2e_hb_pt);
    autocore_e2e_tx_init(&gw->tx_e2e_hb_ch);
    autocore_periodic_init(&gw->timer_hb, 250000ULL);

    gw->route_count = DEFAULT_ROUTE_COUNT;
    memset(gw->routes, 0, sizeof(gw->routes));
    for (size_t i = 0U; i < DEFAULT_ROUTE_COUNT; ++i) {
        const uint32_t cap = (DEFAULT_ROUTES[i].max_rate_hz > 10U) ? 3000U : 2000U;
        gw->routes[i].capacity_milli = cap;
        gw->routes[i].tokens_milli = cap;
        gw->routes[i].last_refill_us = now_us;
        gw->routes[i].initialized = true;
    }

    gw->forwarded_pt_to_ch = 0U;
    gw->forwarded_ch_to_pt = 0U;
    gw->dropped_policy = 0U;
    gw->dropped_rate_limit = 0U;
    gw->dropped_malformed = 0U;
    gw->tx_drop_count = 0U;
    gw->rx_err_count = 0U;
}

autocore_status_t ecu_gateway_init(ecu_gateway_t *gw,
                                   autocore_can_iface_t *pt_can,
                                   autocore_can_iface_t *ch_can,
                                   autocore_time_us_t now_us) {
    if ((gw == NULL) || (pt_can == NULL) || (ch_can == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if ((pt_can->bus_id != AUTOCORE_BUS_POWERTRAIN) ||
        (ch_can->bus_id != AUTOCORE_BUS_CHASSIS)) {
        return AUTOCORE_ERR_INVALID_ARG;
    }
    memset(gw, 0, sizeof(*gw));
    gw->pt_can = pt_can;
    gw->ch_can = ch_can;
    gw_reset_internal(gw, now_us, AUTOCORE_RESET_REASON_NORMAL);
    gw->health = AUTOCORE_HEALTH_OPERATIONAL;
    return AUTOCORE_OK;
}

void ecu_gateway_reset(ecu_gateway_t *gw,
                       autocore_time_us_t now_us,
                       uint8_t reset_reason) {
    if (gw == NULL) {
        return;
    }
    gw_reset_internal(gw, now_us, reset_reason);
    gw->health = AUTOCORE_HEALTH_OPERATIONAL;
}

static bool token_bucket_allow(size_t idx,
                               ecu_gw_route_state_t *st,
                               autocore_time_us_t now_us) {
    const ecu_gw_route_def_t *def = &DEFAULT_ROUTES[idx];
    if (!st->initialized) {
        st->last_refill_us = now_us;
        st->tokens_milli = st->capacity_milli;
        st->initialized = true;
    }

    if (now_us > st->last_refill_us) {
        const uint64_t elapsed_us = now_us - st->last_refill_us;
        /* Refill rate: max_rate_hz tokens/s == max_rate_hz milli-tokens/ms. */
        const uint64_t add_milli = (elapsed_us * (uint64_t)def->max_rate_hz) / 1000ULL;
        if (add_milli > 0ULL) {
            uint64_t updated = (uint64_t)st->tokens_milli + add_milli;
            if (updated > (uint64_t)st->capacity_milli) {
                updated = (uint64_t)st->capacity_milli;
            }
            st->tokens_milli = (uint32_t)updated;
            /* Advance by whole added refill to preserve fractional time precision. */
            const uint64_t consumed_us = (add_milli * 1000ULL) / (uint64_t)def->max_rate_hz;
            st->last_refill_us += consumed_us;
        }
    }

    if (st->tokens_milli >= 1000U) {
        st->tokens_milli -= 1000U;
        return true;
    }
    return false;
}

static bool is_explicit_blocklisted(uint16_t can_id) {
    return (can_id == 0x400U) || (can_id == 0x413U) || (can_id == 0x414U) ||
           (can_id == 0x415U) || (can_id == 0x500U);
}

static void gw_process_bus(ecu_gateway_t *gw,
                           autocore_can_iface_t *src_can,
                           autocore_can_iface_t *dst_can,
                           autocore_bus_id_t src_bus,
                           autocore_time_us_t now_us,
                           bool *reset_requested) {
    autocore_can_frame_t rx;
    while (autocore_can_recv(src_can, &rx) == AUTOCORE_OK) {
        if ((rx.can_id > AUTOCORE_CAN_MAX_STD_ID) || (rx.dlc > AUTOCORE_CAN_MAX_DLC)) {
            gw->dropped_malformed++;
            gw->rx_err_count++;
            autocore_dtc_set(&gw->dtcs, ECU_GW_DTC_MALFORMED, true);
            continue;
        }

        /* Handle gateway's own UDS requests on Chassis bus. */
        if ((src_bus == AUTOCORE_BUS_CHASSIS) &&
            ((rx.can_id == ECU_GW_ID_UDS_REQ) || (rx.can_id == AUTOCORE_ID_UDS_FUNC_REQ))) {
            autocore_uds_result_t uds;
            const autocore_status_t st = autocore_uds_handle_request(
                &rx, ECU_GW_ID_UDS_REQ, ECU_GW_ID_UDS_RESP,
                true, &gw->dtcs, &uds);
            if (st == AUTOCORE_OK) {
                if (uds.has_response) {
                    if (autocore_can_send(src_can, &uds.resp_frame) != AUTOCORE_OK) {
                        gw->tx_drop_count++;
                    }
                }
                if (uds.reset_subfunc != 0U) {
                    *reset_requested = true;
                    if (rx.can_id == ECU_GW_ID_UDS_REQ) {
                        return;
                    }
                }
            }
            if (rx.can_id == ECU_GW_ID_UDS_REQ) {
                continue; /* Physical request to GW is not forwarded */
            }
        }

        /* Ignore own heartbeat or local-only IDs silently/policy-dropped. */
        if (is_explicit_blocklisted(rx.can_id)) {
            if (rx.can_id != ECU_GW_ID_HB) {
                gw->dropped_policy++;
            }
            continue;
        }

        /* Match allowlist for src_bus -> dst_bus. */
        size_t match_idx = DEFAULT_ROUTE_COUNT;
        for (size_t i = 0U; i < DEFAULT_ROUTE_COUNT; ++i) {
            if ((DEFAULT_ROUTES[i].can_id == rx.can_id) &&
                (DEFAULT_ROUTES[i].src_bus == src_bus)) {
                match_idx = i;
                break;
            }
        }

        if (match_idx == DEFAULT_ROUTE_COUNT) {
            gw->dropped_policy++;
            if (gw->dropped_policy >= 10U) {
                autocore_dtc_set(&gw->dtcs, ECU_GW_DTC_BLOCKED_STORM, true);
            }
            continue;
        }

        if (!token_bucket_allow(match_idx, &gw->routes[match_idx], now_us)) {
            gw->dropped_rate_limit++;
            gw->routes[match_idx].rate_dropped_count++;
            autocore_dtc_set(&gw->dtcs, ECU_GW_DTC_RATE_LIMIT, true);
            continue;
        }

        if (autocore_can_send(dst_can, &rx) == AUTOCORE_OK) {
            gw->routes[match_idx].forwarded_count++;
            if (src_bus == AUTOCORE_BUS_POWERTRAIN) {
                gw->forwarded_pt_to_ch++;
            } else {
                gw->forwarded_ch_to_pt++;
            }
        } else {
            gw->tx_drop_count++;
        }
    }
}

autocore_status_t ecu_gateway_step(ecu_gateway_t *gw, autocore_time_us_t now_us) {
    if ((gw == NULL) || (gw->pt_can == NULL) || (gw->ch_can == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }

    bool reset_req = false;
    gw_process_bus(gw, gw->pt_can, gw->ch_can, AUTOCORE_BUS_POWERTRAIN, now_us, &reset_req);
    if (!reset_req) {
        gw_process_bus(gw, gw->ch_can, gw->pt_can, AUTOCORE_BUS_CHASSIS, now_us, &reset_req);
    }
    if (reset_req) {
        ecu_gateway_reset(gw, now_us, AUTOCORE_RESET_REASON_DIAG_REQ);
        return AUTOCORE_OK;
    }

    if (autocore_dtc_count(&gw->dtcs, AUTOCORE_DTC_STATUS_ACTIVE_MASK) > 0U) {
        gw->health = AUTOCORE_HEALTH_DEGRADED;
    } else {
        gw->health = AUTOCORE_HEALTH_OPERATIONAL;
    }

    if (autocore_periodic_due(&gw->timer_hb, now_us)) {
        autocore_msg_heartbeat_t hb;
        hb.health_state = gw->health;
        hb.active_dtc_count = autocore_dtc_count(&gw->dtcs, AUTOCORE_DTC_STATUS_ACTIVE_MASK);
        hb.uptime_s = autocore_clamp_u16((uint32_t)((now_us - gw->boot_us) / 1000000ULL), 65535U);
        hb.rx_err_count = autocore_sat_u8(gw->rx_err_count);
        hb.tx_drop_count = autocore_sat_u8(gw->tx_drop_count + gw->dropped_rate_limit);
        hb.reset_reason = gw->reset_reason;

        autocore_can_frame_t frame_pt;
        if (autocore_encode_heartbeat(ECU_GW_ID_HB, &hb, &gw->tx_e2e_hb_pt, &frame_pt) == AUTOCORE_OK) {
            if (autocore_can_send(gw->pt_can, &frame_pt) != AUTOCORE_OK) {
                gw->tx_drop_count++;
            }
        }
        autocore_can_frame_t frame_ch;
        if (autocore_encode_heartbeat(ECU_GW_ID_HB, &hb, &gw->tx_e2e_hb_ch, &frame_ch) == AUTOCORE_OK) {
            if (autocore_can_send(gw->ch_can, &frame_ch) != AUTOCORE_OK) {
                gw->tx_drop_count++;
            }
        }
    }

    return AUTOCORE_OK;
}
