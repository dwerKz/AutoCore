#include "ecu_tcu.h"

#include <string.h>

static void tcu_reset_internal(ecu_tcu_t *ecu,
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
    autocore_e2e_rx_init(&ecu->rx_e2e_eng, AUTOCORE_E2E_MAX_DELTA);
    autocore_e2e_rx_init(&ecu->rx_e2e_wheels, AUTOCORE_E2E_MAX_DELTA);

    autocore_periodic_init(&ecu->timer_status, 50000ULL);
    autocore_periodic_init(&ecu->timer_hb, 250000ULL);
    autocore_comm_mon_init(&ecu->eng_mon, 150000ULL);
    autocore_comm_mon_init(&ecu->wheel_mon, 100000ULL); /* 60ms ABS + GW jitter margin */

    ecu->actual_gear = AUTOCORE_GEAR_P;
    ecu->target_gear = AUTOCORE_GEAR_P;
    ecu->active_mode = ecu->inputs.requested_mode;
    ecu->shift_in_progress = false;
    ecu->shift_end_us = 0U;
    ecu->tcu_degraded = false;
    ecu->shift_rejected = false;
    ecu->last_eng_rpm_x4 = 0U;
    ecu->last_throttle_x2 = 0U;
    ecu->last_eng_state = 0U;
    ecu->last_wheel_avg_x10 = 0U;
    ecu->rx_err_count = 0U;
    ecu->tx_drop_count = 0U;
}

autocore_status_t ecu_tcu_init(ecu_tcu_t *ecu,
                               autocore_can_iface_t *can,
                               autocore_time_us_t now_us) {
    if ((ecu == NULL) || (can == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    memset(ecu, 0, sizeof(*ecu));
    ecu->can = can;
    ecu->inputs.requested_mode = AUTOCORE_SHIFT_MODE_D;
    ecu->inputs.manual_target_gear = AUTOCORE_GEAR_1;
    tcu_reset_internal(ecu, now_us, AUTOCORE_RESET_REASON_NORMAL, true);
    ecu->health = AUTOCORE_HEALTH_OPERATIONAL;
    return AUTOCORE_OK;
}

void ecu_tcu_reset(ecu_tcu_t *ecu,
                   autocore_time_us_t now_us,
                   uint8_t reset_reason) {
    if (ecu == NULL) {
        return;
    }
    tcu_reset_internal(ecu, now_us, reset_reason, true);
    ecu->health = AUTOCORE_HEALTH_OPERATIONAL;
}

void ecu_tcu_set_inputs(ecu_tcu_t *ecu, const ecu_tcu_inputs_t *in) {
    if ((ecu == NULL) || (in == NULL)) {
        return;
    }
    ecu->inputs = *in;
}

static void tcu_try_send(ecu_tcu_t *ecu, const autocore_can_frame_t *frame) {
    if (autocore_can_send(ecu->can, frame) == AUTOCORE_OK) {
        ecu->tx_frames++;
    } else {
        ecu->tx_drop_count++;
    }
}

static uint16_t calc_avg_wheel_x10(const autocore_msg_wheel_speeds_t *w, bool *ok) {
    uint32_t sum = 0U;
    uint32_t count = 0U;
    const uint16_t vals[4] = { w->fl_x10, w->fr_x10, w->rl_x10, w->rr_x10 };
    for (size_t i = 0U; i < 4U; ++i) {
        if (vals[i] != AUTOCORE_SNA_U12) {
            sum += vals[i];
            count++;
        }
    }
    if (count == 0U) {
        *ok = false;
        return 0U;
    }
    *ok = true;
    return (uint16_t)(sum / count);
}

static void tcu_drain_rx(ecu_tcu_t *ecu, autocore_time_us_t now_us) {
    autocore_can_frame_t rx;
    while (autocore_can_recv(ecu->can, &rx) == AUTOCORE_OK) {
        if (rx.can_id == AUTOCORE_ID_ENGINE_STATUS) {
            autocore_msg_engine_status_t eng;
            autocore_e2e_status_t e2e_st = AUTOCORE_E2E_OK;
            if (autocore_decode_engine_status(&rx, &ecu->rx_e2e_eng, &e2e_st, &eng) == AUTOCORE_OK) {
                autocore_comm_mon_on_rx(&ecu->eng_mon, now_us);
                if (eng.rpm_x4 != AUTOCORE_SNA_U16) {
                    ecu->last_eng_rpm_x4 = eng.rpm_x4;
                }
                if (eng.throttle_x2 != AUTOCORE_SNA_U8) {
                    ecu->last_throttle_x2 = eng.throttle_x2;
                }
                ecu->last_eng_state = eng.engine_state;
            } else {
                ecu->rx_err_count++;
            }
        } else if (rx.can_id == AUTOCORE_ID_WHEEL_SPEEDS) {
            autocore_msg_wheel_speeds_t ws;
            autocore_e2e_status_t e2e_st = AUTOCORE_E2E_OK;
            if (autocore_decode_wheel_speeds(&rx, &ecu->rx_e2e_wheels, &e2e_st, &ws) == AUTOCORE_OK) {
                bool ok = false;
                const uint16_t avg = calc_avg_wheel_x10(&ws, &ok);
                if (ok) {
                    autocore_comm_mon_on_rx(&ecu->wheel_mon, now_us);
                    ecu->last_wheel_avg_x10 = avg;
                }
            } else {
                ecu->rx_err_count++;
            }
        } else if ((rx.can_id == ECU_TCU_ID_UDS_REQ) ||
                   (rx.can_id == AUTOCORE_ID_UDS_FUNC_REQ)) {
            autocore_uds_result_t uds;
            const autocore_status_t st = autocore_uds_handle_request(
                &rx, ECU_TCU_ID_UDS_REQ, ECU_TCU_ID_UDS_RESP,
                true, &ecu->dtcs, &uds);
            if (st == AUTOCORE_OK) {
                if (uds.has_response) {
                    tcu_try_send(ecu, &uds.resp_frame);
                }
                if (uds.reset_subfunc != 0U) {
                    ecu_tcu_reset(ecu, now_us, AUTOCORE_RESET_REASON_DIAG_REQ);
                    return;
                }
            } else {
                ecu->rx_err_count++;
            }
        }
    }
}

static uint16_t gear_ratio_x100(autocore_gear_t g) {
    switch (g) {
        case AUTOCORE_GEAR_1: return 360U;
        case AUTOCORE_GEAR_2: return 219U;
        case AUTOCORE_GEAR_3: return 141U;
        case AUTOCORE_GEAR_4: return 100U;
        case AUTOCORE_GEAR_5: return 79U;
        case AUTOCORE_GEAR_6: return 64U;
        case AUTOCORE_GEAR_R: return 340U;
        default:              return 0U;
    }
}

static autocore_gear_t compute_drive_target(autocore_gear_t cur,
                                            uint16_t speed_x10,
                                            uint8_t throttle_x2) {
    /* Hysteresis thresholds scaled by throttle demand (0.1 km/h units). */
    const uint16_t sport_bias = (throttle_x2 > 120U) ? 80U : ((throttle_x2 > 70U) ? 35U : 0U);
    const uint16_t up_x10[5] = {
        (uint16_t)(180U + sport_bias),
        (uint16_t)(340U + sport_bias),
        (uint16_t)(520U + sport_bias),
        (uint16_t)(720U + sport_bias),
        (uint16_t)(980U + sport_bias)
    };
    const uint16_t down_x10[5] = { 120U, 260U, 420U, 600U, 820U };

    if ((cur < AUTOCORE_GEAR_1) || (cur > AUTOCORE_GEAR_6)) {
        return AUTOCORE_GEAR_1;
    }
    const uint8_t idx = (uint8_t)(cur - AUTOCORE_GEAR_1);
    if ((idx < 5U) && (speed_x10 >= up_x10[idx])) {
        return (autocore_gear_t)(cur + 1U);
    }
    if ((idx > 0U) && (speed_x10 <= down_x10[idx - 1U])) {
        return (autocore_gear_t)(cur - 1U);
    }
    return cur;
}

static void tcu_update_logic(ecu_tcu_t *ecu, autocore_time_us_t now_us) {
    const bool eng_timeout = autocore_comm_mon_update(&ecu->eng_mon, now_us, true);
    const bool abs_timeout = autocore_comm_mon_update(&ecu->wheel_mon, now_us, true);

    if (eng_timeout) {
        autocore_dtc_set(&ecu->dtcs, ECU_TCU_DTC_COMM_ENG, true);
    } else {
        autocore_dtc_clear_code(&ecu->dtcs, ECU_TCU_DTC_COMM_ENG);
    }
    if (abs_timeout) {
        autocore_dtc_set(&ecu->dtcs, ECU_TCU_DTC_COMM_ABS, true);
    } else {
        autocore_dtc_clear_code(&ecu->dtcs, ECU_TCU_DTC_COMM_ABS);
    }
    if (ecu->inputs.fault_inject_limp) {
        autocore_dtc_set(&ecu->dtcs, ECU_TCU_DTC_LIMP, true);
    }

    const bool limp = eng_timeout || ecu->inputs.fault_inject_limp;
    ecu->tcu_degraded = limp || abs_timeout;
    ecu->shift_rejected = false;

    /* Fallback speed from output shaft RPM (approx 0.03 km/h per rpm) when ABS absent. */
    const uint16_t speed_x10 = abs_timeout
                                   ? (uint16_t)((uint32_t)ecu->inputs.output_shaft_speed_x2 * 15U / 100U)
                                   : ecu->last_wheel_avg_x10;

    if (ecu->shift_in_progress && (now_us >= ecu->shift_end_us)) {
        ecu->actual_gear = ecu->target_gear;
        ecu->shift_in_progress = false;
    }

    if (limp) {
        ecu->active_mode = AUTOCORE_SHIFT_MODE_LIMP_HOME;
        if (speed_x10 >= 50U) {
            ecu->target_gear = AUTOCORE_GEAR_3;
        } else {
            ecu->target_gear = AUTOCORE_GEAR_2;
        }
        ecu->actual_gear = ecu->target_gear;
        ecu->shift_in_progress = false;
        ecu->health = AUTOCORE_HEALTH_DEGRADED;
        return;
    }

    ecu->active_mode = ecu->inputs.requested_mode;
    autocore_gear_t desired = ecu->actual_gear;

    switch (ecu->active_mode) {
        case AUTOCORE_SHIFT_MODE_P:
            desired = AUTOCORE_GEAR_P;
            break;
        case AUTOCORE_SHIFT_MODE_R:
            desired = (speed_x10 <= 50U) ? AUTOCORE_GEAR_R : ecu->actual_gear;
            if (speed_x10 > 50U) {
                ecu->shift_rejected = true;
            }
            break;
        case AUTOCORE_SHIFT_MODE_N:
            desired = AUTOCORE_GEAR_N;
            break;
        case AUTOCORE_SHIFT_MODE_M: {
            const autocore_gear_t req_g = ecu->inputs.manual_target_gear;
            if ((req_g >= AUTOCORE_GEAR_1) && (req_g <= AUTOCORE_GEAR_6)) {
                /* Estimate engine RPM if shifting to req_g: final_drive ~3.7, wheel_circ ~2.0m */
                const uint32_t est_rpm =
                    ((uint32_t)speed_x10 * 37U * (uint32_t)gear_ratio_x100(req_g)) / 1168U;
                if (est_rpm > 7000U) {
                    ecu->shift_rejected = true;
                    autocore_dtc_set(&ecu->dtcs, ECU_TCU_DTC_SHIFT_REJ, true);
                } else {
                    desired = req_g;
                }
            } else {
                desired = req_g;
            }
            break;
        }
        case AUTOCORE_SHIFT_MODE_D:
        default:
            desired = compute_drive_target(ecu->actual_gear, speed_x10, ecu->last_throttle_x2);
            break;
    }

    if ((!ecu->shift_in_progress) && (desired != ecu->actual_gear)) {
        ecu->target_gear = desired;
        ecu->shift_in_progress = true;
        ecu->shift_end_us = now_us + 200000ULL; /* 200 ms shift duration */
    }

    ecu->health = ecu->tcu_degraded ? AUTOCORE_HEALTH_DEGRADED : AUTOCORE_HEALTH_OPERATIONAL;
}

autocore_status_t ecu_tcu_step(ecu_tcu_t *ecu, autocore_time_us_t now_us) {
    if ((ecu == NULL) || (ecu->can == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    tcu_drain_rx(ecu, now_us);
    tcu_update_logic(ecu, now_us);

    if (autocore_periodic_due(&ecu->timer_status, now_us)) {
        autocore_msg_tcu_status_t msg;
        msg.actual_gear = (uint8_t)ecu->actual_gear;
        msg.target_gear = (uint8_t)ecu->target_gear;
        msg.shift_mode = (uint8_t)ecu->active_mode;
        msg.shift_in_progress = ecu->shift_in_progress;
        msg.tcu_degraded = ecu->tcu_degraded;
        msg.shift_rejected = ecu->shift_rejected;
        msg.output_shaft_speed_x2 = autocore_clamp_u16(ecu->inputs.output_shaft_speed_x2,
                                                       AUTOCORE_SHAFT_RPM_MAX_RAW);

        autocore_can_frame_t frame;
        if (autocore_encode_tcu_status(&msg, &ecu->tx_e2e_status, &frame) == AUTOCORE_OK) {
            tcu_try_send(ecu, &frame);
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
        if (autocore_encode_heartbeat(ECU_TCU_ID_HB, &hb, &ecu->tx_e2e_hb, &frame) == AUTOCORE_OK) {
            tcu_try_send(ecu, &frame);
        }
    }

    return AUTOCORE_OK;
}
