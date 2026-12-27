#include "ecu_engine.h"

#include <string.h>

static void engine_reset_internal(ecu_engine_t *ecu,
                                  autocore_time_us_t now_us,
                                  uint8_t reset_reason,
                                  bool clear_dtcs) {
    ecu->health = AUTOCORE_HEALTH_INITIALIZING;
    ecu->boot_us = now_us;
    ecu->last_step_us = now_us;
    ecu->reset_reason = reset_reason;
    if (clear_dtcs) {
        autocore_dtc_init(&ecu->dtcs);
    }

    autocore_e2e_tx_init(&ecu->tx_e2e_status);
    autocore_e2e_tx_init(&ecu->tx_e2e_thermal);
    autocore_e2e_tx_init(&ecu->tx_e2e_hb);
    autocore_e2e_rx_init(&ecu->rx_e2e_tcu, AUTOCORE_E2E_MAX_DELTA);

    autocore_periodic_init(&ecu->timer_status, 50000ULL);
    autocore_periodic_init(&ecu->timer_thermal, 500000ULL);
    autocore_periodic_init(&ecu->timer_hb, 250000ULL);
    autocore_comm_mon_init(&ecu->tcu_mon, 150000ULL);

    ecu->prev_rpm_x4 = 0U;
    ecu->engine_state = ECU_ENGINE_STATE_OFF;
    ecu->fault_flags = 0U;
    ecu->overheat_latched = false;
    ecu->torque_cut_active = false;
    ecu->last_tcu_gear = (uint8_t)AUTOCORE_GEAR_P;
    ecu->tcu_shift_in_progress = false;
    ecu->rx_err_count = 0U;
    ecu->tx_drop_count = 0U;
    ecu->initialized_once = false;
}

autocore_status_t ecu_engine_init(ecu_engine_t *ecu,
                                  autocore_can_iface_t *can,
                                  autocore_time_us_t now_us) {
    if ((ecu == NULL) || (can == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    memset(ecu, 0, sizeof(*ecu));
    ecu->can = can;
    ecu->inputs.ignition_on = false;
    ecu->inputs.coolant_temp_raw = 60U; /* 20 degC */
    ecu->inputs.oil_temp_raw = 60U;     /* 20 degC */
    engine_reset_internal(ecu, now_us, AUTOCORE_RESET_REASON_NORMAL, true);
    ecu->health = AUTOCORE_HEALTH_OPERATIONAL;
    ecu->initialized_once = true;
    return AUTOCORE_OK;
}

void ecu_engine_reset(ecu_engine_t *ecu,
                      autocore_time_us_t now_us,
                      uint8_t reset_reason) {
    if (ecu == NULL) {
        return;
    }
    engine_reset_internal(ecu, now_us, reset_reason, true);
    ecu->health = AUTOCORE_HEALTH_OPERATIONAL;
    ecu->initialized_once = true;
}

void ecu_engine_set_inputs(ecu_engine_t *ecu, const ecu_engine_inputs_t *in) {
    if ((ecu == NULL) || (in == NULL)) {
        return;
    }
    ecu->inputs = *in;
}

static void engine_try_send(ecu_engine_t *ecu, const autocore_can_frame_t *frame) {
    if (autocore_can_send(ecu->can, frame) == AUTOCORE_OK) {
        ecu->tx_frames++;
    } else {
        ecu->tx_drop_count++;
    }
}

static void engine_drain_rx(ecu_engine_t *ecu, autocore_time_us_t now_us) {
    autocore_can_frame_t rx;
    while (autocore_can_recv(ecu->can, &rx) == AUTOCORE_OK) {
        if (rx.can_id == AUTOCORE_ID_TCU_STATUS) {
            autocore_msg_tcu_status_t tcu;
            autocore_e2e_status_t e2e_st = AUTOCORE_E2E_OK;
            const autocore_status_t st = autocore_decode_tcu_status(&rx, &ecu->rx_e2e_tcu, &e2e_st, &tcu);
            if (st == AUTOCORE_OK) {
                autocore_comm_mon_on_rx(&ecu->tcu_mon, now_us);
                ecu->last_tcu_gear = tcu.actual_gear;
                ecu->tcu_shift_in_progress = tcu.shift_in_progress;
            } else {
                ecu->rx_err_count++;
            }
        } else if ((rx.can_id == ECU_ENGINE_ID_UDS_REQ) ||
                   (rx.can_id == AUTOCORE_ID_UDS_FUNC_REQ)) {
            autocore_uds_result_t uds;
            const autocore_status_t st = autocore_uds_handle_request(
                &rx, ECU_ENGINE_ID_UDS_REQ, ECU_ENGINE_ID_UDS_RESP,
                true, &ecu->dtcs, &uds);
            if (st == AUTOCORE_OK) {
                if (uds.has_response) {
                    engine_try_send(ecu, &uds.resp_frame);
                }
                if (uds.reset_subfunc != 0U) {
                    ecu_engine_reset(ecu, now_us, AUTOCORE_RESET_REASON_DIAG_REQ);
                    return;
                }
            } else {
                ecu->rx_err_count++;
            }
        }
    }
}

static void engine_update_state(ecu_engine_t *ecu, autocore_time_us_t now_us) {
    const ecu_engine_inputs_t *in = &ecu->inputs;
    uint8_t flags = 0U;

    const bool tcu_timeout = autocore_comm_mon_update(&ecu->tcu_mon, now_us, in->ignition_on);
    if (tcu_timeout) {
        flags = (uint8_t)(flags | ECU_ENGINE_FAULT_COMM_TCU);
        ecu->tcu_shift_in_progress = false;
        autocore_dtc_set(&ecu->dtcs, ECU_ENGINE_DTC_COMM_TCU, true);
    } else {
        autocore_dtc_clear_code(&ecu->dtcs, ECU_ENGINE_DTC_COMM_TCU);
    }

    const bool inj_overheat = ((in->fault_inject_mask & ECU_ENGINE_FAULT_OVERHEAT) != 0U);
    const bool inj_sensor = ((in->fault_inject_mask & ECU_ENGINE_FAULT_SENSOR) != 0U);
    const bool inj_misfire = ((in->fault_inject_mask & ECU_ENGINE_FAULT_MISFIRE) != 0U);

    if (in->coolant_temp_raw >= ECU_ENGINE_OVERHEAT_RAW || inj_overheat) {
        ecu->overheat_latched = true;
    } else if (in->coolant_temp_raw <= ECU_ENGINE_RECOVER_TEMP_RAW) {
        ecu->overheat_latched = false;
    }

    if (ecu->overheat_latched) {
        flags = (uint8_t)(flags | ECU_ENGINE_FAULT_OVERHEAT);
        autocore_dtc_set(&ecu->dtcs, ECU_ENGINE_DTC_OVERHEAT, true);
    }
    if (inj_sensor) {
        flags = (uint8_t)(flags | ECU_ENGINE_FAULT_SENSOR);
        autocore_dtc_set(&ecu->dtcs, ECU_ENGINE_DTC_SENSOR, true);
    }
    if (inj_misfire) {
        flags = (uint8_t)(flags | ECU_ENGINE_FAULT_MISFIRE);
        autocore_dtc_set(&ecu->dtcs, ECU_ENGINE_DTC_MISFIRE, true);
    }

    ecu->fault_flags = flags;
    ecu->torque_cut_active = ecu->tcu_shift_in_progress;

    if (!in->ignition_on) {
        ecu->engine_state = ECU_ENGINE_STATE_OFF;
    } else if (inj_misfire) {
        ecu->engine_state = ECU_ENGINE_STATE_FAULT;
    } else if (ecu->overheat_latched) {
        ecu->engine_state = ECU_ENGINE_STATE_OVERHEAT;
    } else if (in->rpm_x4 >= ECU_ENGINE_LIMITER_RPM_X4) {
        ecu->engine_state = ECU_ENGINE_STATE_LIMITER;
    } else if (in->throttle_x2 <= 4U && in->rpm_x4 <= 4400U) {
        ecu->engine_state = ECU_ENGINE_STATE_IDLE;
    } else if (in->rpm_x4 > (uint16_t)(ecu->prev_rpm_x4 + 80U)) {
        ecu->engine_state = ECU_ENGINE_STATE_ACCEL;
    } else if ((uint16_t)(in->rpm_x4 + 80U) < ecu->prev_rpm_x4) {
        ecu->engine_state = ECU_ENGINE_STATE_DECEL;
    } else {
        ecu->engine_state = ECU_ENGINE_STATE_CRUISE;
    }

    ecu->prev_rpm_x4 = in->rpm_x4;

    if (inj_misfire) {
        ecu->health = AUTOCORE_HEALTH_FAULT;
    } else if (flags != 0U) {
        ecu->health = AUTOCORE_HEALTH_DEGRADED;
    } else {
        ecu->health = AUTOCORE_HEALTH_OPERATIONAL;
    }
}

autocore_status_t ecu_engine_step(ecu_engine_t *ecu, autocore_time_us_t now_us) {
    if ((ecu == NULL) || (ecu->can == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    ecu->last_step_us = now_us;

    engine_drain_rx(ecu, now_us);
    engine_update_state(ecu, now_us);

    if (autocore_periodic_due(&ecu->timer_status, now_us)) {
        const bool sensor_bad = ((ecu->fault_flags & ECU_ENGINE_FAULT_SENSOR) != 0U);
        autocore_msg_engine_status_t msg;
        msg.rpm_x4 = sensor_bad
                         ? AUTOCORE_SNA_U16
                         : (ecu->inputs.ignition_on
                                ? autocore_clamp_u16(ecu->inputs.rpm_x4, AUTOCORE_ENGINE_RPM_MAX_RAW)
                                : 0U);
        msg.throttle_x2 = sensor_bad
                              ? AUTOCORE_SNA_U8
                              : (uint8_t)((ecu->inputs.throttle_x2 > AUTOCORE_PCT_MAX_RAW)
                                              ? AUTOCORE_PCT_MAX_RAW
                                              : ecu->inputs.throttle_x2);
        msg.load_x2 = (uint8_t)((ecu->inputs.load_x2 > AUTOCORE_PCT_MAX_RAW)
                                    ? AUTOCORE_PCT_MAX_RAW
                                    : ecu->inputs.load_x2);
        if (ecu->torque_cut_active) {
            msg.load_x2 = (uint8_t)(msg.load_x2 / 2U);
        }
        msg.engine_state = ecu->engine_state;
        msg.fault_flags = (uint8_t)(ecu->fault_flags & 0x0FU);

        autocore_can_frame_t frame;
        if (autocore_encode_engine_status(&msg, &ecu->tx_e2e_status, &frame) == AUTOCORE_OK) {
            engine_try_send(ecu, &frame);
        }
    }

    if (autocore_periodic_due(&ecu->timer_thermal, now_us)) {
        const bool sensor_bad = ((ecu->fault_flags & ECU_ENGINE_FAULT_SENSOR) != 0U);
        autocore_msg_engine_thermal_t msg;
        msg.coolant_temp_raw = sensor_bad
                                   ? AUTOCORE_SNA_U8
                                   : ((ecu->inputs.coolant_temp_raw > AUTOCORE_TEMP_RAW_MAX)
                                          ? AUTOCORE_TEMP_RAW_MAX
                                          : ecu->inputs.coolant_temp_raw);
        msg.oil_temp_raw = (ecu->inputs.oil_temp_raw > AUTOCORE_TEMP_RAW_MAX)
                               ? AUTOCORE_TEMP_RAW_MAX
                               : ecu->inputs.oil_temp_raw;
        msg.fuel_rate_x100 = ecu->inputs.ignition_on
                                 ? autocore_clamp_u16(ecu->inputs.fuel_rate_x100, AUTOCORE_FUEL_RATE_MAX_RAW)
                                 : 0U;

        autocore_can_frame_t frame;
        if (autocore_encode_engine_thermal(&msg, &ecu->tx_e2e_thermal, &frame) == AUTOCORE_OK) {
            engine_try_send(ecu, &frame);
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
        if (autocore_encode_heartbeat(ECU_ENGINE_ID_HB, &hb, &ecu->tx_e2e_hb, &frame) == AUTOCORE_OK) {
            engine_try_send(ecu, &frame);
        }
    }

    return AUTOCORE_OK;
}
