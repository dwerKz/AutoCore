#include "ecu_dashboard.h"

#include <string.h>

static void dash_reset_internal(ecu_dashboard_t *ecu,
                                autocore_time_us_t now_us,
                                uint8_t reset_reason,
                                bool clear_dtcs) {
    ecu->health = AUTOCORE_HEALTH_INITIALIZING;
    ecu->boot_us = now_us;
    ecu->reset_reason = reset_reason;
    if (clear_dtcs) {
        autocore_dtc_init(&ecu->dtcs);
    }

    autocore_e2e_tx_init(&ecu->tx_e2e_status);
    autocore_e2e_tx_init(&ecu->tx_e2e_hb);

    autocore_e2e_rx_init(&ecu->rx_e2e_brake, AUTOCORE_E2E_MAX_DELTA);
    autocore_e2e_rx_init(&ecu->rx_e2e_wheels, AUTOCORE_E2E_MAX_DELTA);
    autocore_e2e_rx_init(&ecu->rx_e2e_eng, AUTOCORE_E2E_MAX_DELTA);
    autocore_e2e_rx_init(&ecu->rx_e2e_therm, AUTOCORE_E2E_MAX_DELTA);
    autocore_e2e_rx_init(&ecu->rx_e2e_tcu, AUTOCORE_E2E_MAX_DELTA);
    autocore_e2e_rx_init(&ecu->rx_e2e_sec, AUTOCORE_E2E_MAX_DELTA);
    for (size_t i = 0U; i < 6U; ++i) {
        autocore_e2e_rx_init(&ecu->rx_e2e_hb[i], AUTOCORE_E2E_MAX_DELTA);
        ecu->peer_hb_seen[i] = false;
        memset(&ecu->peer_hb[i], 0, sizeof(ecu->peer_hb[i]));
    }

    autocore_periodic_init(&ecu->timer_status, 200000ULL);
    autocore_periodic_init(&ecu->timer_hb, 250000ULL);

    /* Slight allowance on gateway-forwarded frames */
    autocore_comm_mon_init(&ecu->mon_eng, 200000ULL);
    autocore_comm_mon_init(&ecu->mon_tcu, 200000ULL);
    autocore_comm_mon_init(&ecu->mon_abs, 100000ULL);
    autocore_comm_mon_init(&ecu->mon_sec, 1000000ULL);

    memset(&ecu->last_brake, 0, sizeof(ecu->last_brake));
    memset(&ecu->last_wheels, 0, sizeof(ecu->last_wheels));
    memset(&ecu->last_eng, 0, sizeof(ecu->last_eng));
    memset(&ecu->last_therm, 0, sizeof(ecu->last_therm));
    memset(&ecu->last_tcu, 0, sizeof(ecu->last_tcu));
    memset(&ecu->last_sec, 0, sizeof(ecu->last_sec));
    ecu->has_brake = false;
    ecu->has_wheels = false;

    ecu->warning_lamp_mask = 0U;
    ecu->comm_timeout_mask = 0U;
    ecu->aggregated_dtc_count = 0U;
    ecu->displayed_speed_x100 = AUTOCORE_SNA_U16;
    ecu->rx_err_count = 0U;
    ecu->tx_drop_count = 0U;
}

autocore_status_t ecu_dashboard_init(ecu_dashboard_t *ecu,
                                     autocore_can_iface_t *can,
                                     autocore_time_us_t now_us) {
    if ((ecu == NULL) || (can == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    memset(ecu, 0, sizeof(*ecu));
    ecu->can = can;
    dash_reset_internal(ecu, now_us, AUTOCORE_RESET_REASON_NORMAL, true);
    ecu->health = AUTOCORE_HEALTH_OPERATIONAL;
    return AUTOCORE_OK;
}

void ecu_dashboard_reset(ecu_dashboard_t *ecu,
                         autocore_time_us_t now_us,
                         uint8_t reset_reason) {
    if (ecu == NULL) {
        return;
    }
    dash_reset_internal(ecu, now_us, reset_reason, true);
    ecu->health = AUTOCORE_HEALTH_OPERATIONAL;
}

static void dash_try_send(ecu_dashboard_t *ecu, const autocore_can_frame_t *frame) {
    if (autocore_can_send(ecu->can, frame) == AUTOCORE_OK) {
        ecu->tx_frames++;
    } else {
        ecu->tx_drop_count++;
    }
}

static void dash_drain_rx(ecu_dashboard_t *ecu, autocore_time_us_t now_us) {
    autocore_can_frame_t rx;
    while (autocore_can_recv(ecu->can, &rx) == AUTOCORE_OK) {
        autocore_e2e_status_t e2e_st = AUTOCORE_E2E_OK;
        switch (rx.can_id) {
            case AUTOCORE_ID_BRAKE_ABS_STATUS: {
                autocore_msg_brake_abs_status_t m;
                if (autocore_decode_brake_abs_status(&rx, &ecu->rx_e2e_brake, &e2e_st, &m) == AUTOCORE_OK) {
                    ecu->last_brake = m;
                    ecu->has_brake = true;
                    autocore_comm_mon_on_rx(&ecu->mon_abs, now_us);
                } else {
                    ecu->rx_err_count++;
                }
                break;
            }
            case AUTOCORE_ID_WHEEL_SPEEDS: {
                autocore_msg_wheel_speeds_t m;
                if (autocore_decode_wheel_speeds(&rx, &ecu->rx_e2e_wheels, &e2e_st, &m) == AUTOCORE_OK) {
                    ecu->last_wheels = m;
                    ecu->has_wheels = true;
                } else {
                    ecu->rx_err_count++;
                }
                break;
            }
            case AUTOCORE_ID_ENGINE_STATUS: {
                autocore_msg_engine_status_t m;
                if (autocore_decode_engine_status(&rx, &ecu->rx_e2e_eng, &e2e_st, &m) == AUTOCORE_OK) {
                    ecu->last_eng = m;
                    autocore_comm_mon_on_rx(&ecu->mon_eng, now_us);
                } else {
                    ecu->rx_err_count++;
                }
                break;
            }
            case AUTOCORE_ID_ENGINE_THERMAL: {
                autocore_msg_engine_thermal_t m;
                if (autocore_decode_engine_thermal(&rx, &ecu->rx_e2e_therm, &e2e_st, &m) == AUTOCORE_OK) {
                    ecu->last_therm = m;
                } else {
                    ecu->rx_err_count++;
                }
                break;
            }
            case AUTOCORE_ID_TCU_STATUS: {
                autocore_msg_tcu_status_t m;
                if (autocore_decode_tcu_status(&rx, &ecu->rx_e2e_tcu, &e2e_st, &m) == AUTOCORE_OK) {
                    ecu->last_tcu = m;
                    autocore_comm_mon_on_rx(&ecu->mon_tcu, now_us);
                } else {
                    ecu->rx_err_count++;
                }
                break;
            }
            case AUTOCORE_ID_SECURITY_SUMMARY: {
                autocore_msg_security_summary_t m;
                if (autocore_decode_security_summary(&rx, &ecu->rx_e2e_sec, &e2e_st, &m) == AUTOCORE_OK) {
                    ecu->last_sec = m;
                    autocore_comm_mon_on_rx(&ecu->mon_sec, now_us);
                } else {
                    ecu->rx_err_count++;
                }
                break;
            }
            default:
                if ((rx.can_id >= AUTOCORE_ID_HB_BASE) && (rx.can_id <= AUTOCORE_ID_HB_MAX)) {
                    const size_t idx = (size_t)(rx.can_id - AUTOCORE_ID_HB_BASE);
                    autocore_msg_heartbeat_t hb;
                    if (autocore_decode_heartbeat(&rx, &ecu->rx_e2e_hb[idx], &e2e_st, &hb) == AUTOCORE_OK) {
                        ecu->peer_hb[idx] = hb;
                        ecu->peer_hb_seen[idx] = true;
                        if (idx == 5U) {
                            autocore_comm_mon_on_rx(&ecu->mon_sec, now_us);
                        }
                    } else {
                        ecu->rx_err_count++;
                    }
                } else if ((rx.can_id == ECU_DASH_ID_UDS_REQ) ||
                           (rx.can_id == AUTOCORE_ID_UDS_FUNC_REQ)) {
                    autocore_uds_result_t uds;
                    const autocore_status_t st = autocore_uds_handle_request(
                        &rx, ECU_DASH_ID_UDS_REQ, ECU_DASH_ID_UDS_RESP,
                        true, &ecu->dtcs, &uds);
                    if (st == AUTOCORE_OK) {
                        if (uds.has_response) {
                            dash_try_send(ecu, &uds.resp_frame);
                        }
                        if (uds.reset_subfunc != 0U) {
                            ecu_dashboard_reset(ecu, now_us, AUTOCORE_RESET_REASON_DIAG_REQ);
                            return;
                        }
                    } else {
                        ecu->rx_err_count++;
                    }
                }
                break;
        }
    }
}

static void dash_update_state(ecu_dashboard_t *ecu, autocore_time_us_t now_us) {
    uint8_t tmo = 0U;
    if (autocore_comm_mon_update(&ecu->mon_eng, now_us, true)) {
        tmo = (uint8_t)(tmo | ECU_DASH_TMO_ENGINE);
    }
    if (autocore_comm_mon_update(&ecu->mon_tcu, now_us, true)) {
        tmo = (uint8_t)(tmo | ECU_DASH_TMO_TCU);
    }
    if (autocore_comm_mon_update(&ecu->mon_abs, now_us, true)) {
        tmo = (uint8_t)(tmo | ECU_DASH_TMO_ABS);
    }
    if (autocore_comm_mon_update(&ecu->mon_sec, now_us, ecu->mon_sec.ever_seen)) {
        tmo = (uint8_t)(tmo | ECU_DASH_TMO_SECURITY);
    }
    ecu->comm_timeout_mask = tmo;

    if (tmo != 0U) {
        autocore_dtc_set(&ecu->dtcs, ECU_DASH_DTC_COMM_TIMEOUT, true);
    } else {
        autocore_dtc_clear_code(&ecu->dtcs, ECU_DASH_DTC_COMM_TIMEOUT);
    }

    uint8_t lamps = 0U;
    if ((ecu->last_eng.fault_flags != 0U) || (ecu->last_eng.engine_state >= 6U) ||
        (ecu->peer_hb_seen[0] && (ecu->peer_hb[0].active_dtc_count > 0U))) {
        lamps = (uint8_t)(lamps | ECU_DASH_LAMP_MIL);
    }
    if (ecu->last_brake.abs_warning_lamp || (ecu->last_brake.sensor_fault_mask != 0U)) {
        lamps = (uint8_t)(lamps | ECU_DASH_LAMP_ABS);
    }
    if ((ecu->last_therm.coolant_temp_raw != AUTOCORE_SNA_U8) &&
        (ecu->last_therm.coolant_temp_raw >= 155U)) {
        lamps = (uint8_t)(lamps | ECU_DASH_LAMP_OVERHEAT);
    }
    if (tmo != 0U) {
        lamps = (uint8_t)(lamps | ECU_DASH_LAMP_COMM_TIMEOUT);
    }
    if (ecu->last_tcu.tcu_degraded || (ecu->last_tcu.shift_mode == (uint8_t)AUTOCORE_SHIFT_MODE_LIMP_HOME)) {
        lamps = (uint8_t)(lamps | ECU_DASH_LAMP_TCU_DEGRADED);
    }
    if ((ecu->last_sec.max_severity >= AUTOCORE_SEC_SEV_MEDIUM) || ecu->last_sec.confirmed_attack) {
        lamps = (uint8_t)(lamps | ECU_DASH_LAMP_SECURITY);
    }
    ecu->warning_lamp_mask = lamps;

    /* Displayed speed: stale -> SNA; prefer ABS ref speed, fallback to mean valid wheel speed. */
    if (((tmo & ECU_DASH_TMO_ABS) == 0U) && ecu->has_brake &&
        (ecu->last_brake.vehicle_ref_speed_x100 != AUTOCORE_SNA_U16)) {
        ecu->displayed_speed_x100 = ecu->last_brake.vehicle_ref_speed_x100;
    } else if (((tmo & ECU_DASH_TMO_ABS) == 0U) && ecu->has_wheels) {
        const uint16_t ws[4] = {
            ecu->last_wheels.fl_x10, ecu->last_wheels.fr_x10,
            ecu->last_wheels.rl_x10, ecu->last_wheels.rr_x10
        };
        uint32_t sum = 0U;
        uint32_t n = 0U;
        for (size_t i = 0U; i < 4U; ++i) {
            if (ws[i] != AUTOCORE_SNA_U12) {
                sum += ws[i];
                n++;
            }
        }
        if (n > 0U) {
            ecu->displayed_speed_x100 = (uint16_t)((sum / n) * 10U);
        } else {
            ecu->displayed_speed_x100 = AUTOCORE_SNA_U16;
        }
    } else {
        ecu->displayed_speed_x100 = AUTOCORE_SNA_U16;
    }

    uint16_t dtc_total = autocore_dtc_count(&ecu->dtcs, AUTOCORE_DTC_STATUS_ACTIVE_MASK);
    for (size_t i = 0U; i < 6U; ++i) {
        if ((i != 3U) && ecu->peer_hb_seen[i]) {
            dtc_total = (uint16_t)(dtc_total + ecu->peer_hb[i].active_dtc_count);
        }
    }
    ecu->aggregated_dtc_count = dtc_total;
    ecu->health = (tmo != 0U) ? AUTOCORE_HEALTH_DEGRADED : AUTOCORE_HEALTH_OPERATIONAL;
}

autocore_status_t ecu_dashboard_step(ecu_dashboard_t *ecu, autocore_time_us_t now_us) {
    if ((ecu == NULL) || (ecu->can == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }

    dash_drain_rx(ecu, now_us);
    dash_update_state(ecu, now_us);

    if (autocore_periodic_due(&ecu->timer_status, now_us)) {
        autocore_msg_dashboard_status_t msg;
        msg.warning_lamp_mask = (uint8_t)(ecu->warning_lamp_mask & 0x3FU);
        msg.comm_timeout_mask = (uint8_t)(ecu->comm_timeout_mask & 0x0FU);
        msg.active_dtc_count = ecu->aggregated_dtc_count;
        msg.displayed_speed_x100 = ecu->displayed_speed_x100;

        autocore_can_frame_t frame;
        if (autocore_encode_dashboard_status(&msg, &ecu->tx_e2e_status, &frame) == AUTOCORE_OK) {
            dash_try_send(ecu, &frame);
        }
    }

    if (autocore_periodic_due(&ecu->timer_hb, now_us)) {
        autocore_msg_heartbeat_t hb;
        hb.health_state = ecu->health;
        hb.active_dtc_count = autocore_dtc_count(&ecu->dtcs, AUTOCORE_DTC_STATUS_ACTIVE_MASK);
        hb.uptime_s = autocore_clamp_u16((uint32_t)((now_us - ecu->boot_us) / 1000000ULL), 65535U);
        hb.rx_err_count = autocore_sat_u8(ecu->rx_err_count);
        hb.tx_drop_count = autocore_sat_u8(ecu->tx_drop_count);
        hb.reset_reason = ecu->reset_reason;

        autocore_can_frame_t frame;
        if (autocore_encode_heartbeat(ECU_DASH_ID_HB, &hb, &ecu->tx_e2e_hb, &frame) == AUTOCORE_OK) {
            dash_try_send(ecu, &frame);
        }
    }

    return AUTOCORE_OK;
}
