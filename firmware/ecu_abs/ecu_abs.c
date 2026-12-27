#include "ecu_abs.h"

#include <string.h>

static const uint16_t WHEEL_DTCS[4] = {
    ECU_ABS_DTC_WHEEL_FL,
    ECU_ABS_DTC_WHEEL_FR,
    ECU_ABS_DTC_WHEEL_RL,
    ECU_ABS_DTC_WHEEL_RR
};

static void abs_reset_internal(ecu_abs_t *ecu,
                               autocore_time_us_t now_us,
                               uint8_t reset_reason,
                               bool clear_dtcs) {
    ecu->health = AUTOCORE_HEALTH_INITIALIZING;
    ecu->boot_us = now_us;
    ecu->reset_reason = reset_reason;
    if (clear_dtcs) {
        autocore_dtc_init(&ecu->dtcs);
    }
    autocore_e2e_tx_init(&ecu->tx_e2e_brake);
    autocore_e2e_tx_init(&ecu->tx_e2e_wheels);
    autocore_e2e_tx_init(&ecu->tx_e2e_hb);

    autocore_periodic_init(&ecu->timer_20ms, 20000ULL);
    autocore_periodic_init(&ecu->timer_hb, 250000ULL);

    ecu->mod_brake_bar_x10 = 0U;
    ecu->wheel_lock_mask = 0U;
    ecu->sensor_fault_mask = 0U;
    ecu->abs_active = false;
    ecu->abs_warning_lamp = false;
    ecu->abs_release_phase = false;
    ecu->rx_err_count = 0U;
    ecu->tx_drop_count = 0U;
}

autocore_status_t ecu_abs_init(ecu_abs_t *ecu,
                               autocore_can_iface_t *can,
                               autocore_time_us_t now_us) {
    if ((ecu == NULL) || (can == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    memset(ecu, 0, sizeof(*ecu));
    ecu->can = can;
    abs_reset_internal(ecu, now_us, AUTOCORE_RESET_REASON_NORMAL, true);
    ecu->health = AUTOCORE_HEALTH_OPERATIONAL;
    return AUTOCORE_OK;
}

void ecu_abs_reset(ecu_abs_t *ecu,
                   autocore_time_us_t now_us,
                   uint8_t reset_reason) {
    if (ecu == NULL) {
        return;
    }
    abs_reset_internal(ecu, now_us, reset_reason, true);
    ecu->health = AUTOCORE_HEALTH_OPERATIONAL;
}

void ecu_abs_set_inputs(ecu_abs_t *ecu, const ecu_abs_inputs_t *in) {
    if ((ecu == NULL) || (in == NULL)) {
        return;
    }
    ecu->inputs = *in;
}

static void abs_try_send(ecu_abs_t *ecu, const autocore_can_frame_t *frame) {
    if (autocore_can_send(ecu->can, frame) == AUTOCORE_OK) {
        ecu->tx_frames++;
    } else {
        ecu->tx_drop_count++;
    }
}

static void abs_drain_rx(ecu_abs_t *ecu, autocore_time_us_t now_us) {
    autocore_can_frame_t rx;
    while (autocore_can_recv(ecu->can, &rx) == AUTOCORE_OK) {
        if ((rx.can_id == ECU_ABS_ID_UDS_REQ) ||
            (rx.can_id == AUTOCORE_ID_UDS_FUNC_REQ)) {
            autocore_uds_result_t uds;
            const autocore_status_t st = autocore_uds_handle_request(
                &rx, ECU_ABS_ID_UDS_REQ, ECU_ABS_ID_UDS_RESP,
                true, &ecu->dtcs, &uds);
            if (st == AUTOCORE_OK) {
                if (uds.has_response) {
                    abs_try_send(ecu, &uds.resp_frame);
                }
                if (uds.reset_subfunc != 0U) {
                    ecu_abs_reset(ecu, now_us, AUTOCORE_RESET_REASON_DIAG_REQ);
                    return;
                }
            } else {
                ecu->rx_err_count++;
            }
        }
    }
}

static void abs_update_control(ecu_abs_t *ecu) {
    const ecu_abs_inputs_t *in = &ecu->inputs;
    const uint8_t fault_mask = (uint8_t)(in->sensor_fault_inject_mask & 0x0FU);
    ecu->sensor_fault_mask = fault_mask;

    for (size_t i = 0U; i < 4U; ++i) {
        if ((fault_mask & (uint8_t)(1U << i)) != 0U) {
            autocore_dtc_set(&ecu->dtcs, WHEEL_DTCS[i], true);
        }
    }

    /* Driver requested brake pressure: 0..100% -> 0..140 bar (0.1 bar/bit -> 0..1400). */
    const uint8_t pct_x2 = (in->brake_pedal_pct_x2 > AUTOCORE_PCT_MAX_RAW)
                               ? AUTOCORE_PCT_MAX_RAW
                               : in->brake_pedal_pct_x2;
    const uint16_t req_bar_x10 = autocore_clamp_u16(((uint32_t)pct_x2 * 7U),
                                                    AUTOCORE_BRAKE_BAR_MAX_RAW);

    const uint32_t ref_x10 = (uint32_t)in->vehicle_ref_speed_x100 / 10U;
    uint8_t lock_mask = 0U;
    uint32_t max_slip_pct = 0U;

    if ((ref_x10 >= 80U) && (req_bar_x10 > 50U)) {
        for (size_t i = 0U; i < 4U; ++i) {
            if ((fault_mask & (uint8_t)(1U << i)) != 0U) {
                continue;
            }
            const uint32_t w_x10 = in->wheel_speed_x10[i];
            if (w_x10 < ref_x10) {
                const uint32_t slip_pct = ((ref_x10 - w_x10) * 100U) / ref_x10;
                if (slip_pct > max_slip_pct) {
                    max_slip_pct = slip_pct;
                }
                if (slip_pct >= 20U) {
                    lock_mask = (uint8_t)(lock_mask | (uint8_t)(1U << i));
                }
            }
        }
    }

    ecu->wheel_lock_mask = lock_mask;

    if (fault_mask != 0U) {
        /* Degraded ABS: still deliver basic unmodulated braking, light warning lamp. */
        ecu->abs_active = false;
        ecu->abs_warning_lamp = true;
        ecu->mod_brake_bar_x10 = req_bar_x10;
        ecu->health = AUTOCORE_HEALTH_DEGRADED;
        return;
    }

    ecu->abs_warning_lamp = false;
    ecu->health = AUTOCORE_HEALTH_OPERATIONAL;

    if ((ref_x10 < 50U) || (req_bar_x10 <= 50U)) {
        ecu->abs_active = false;
        ecu->abs_release_phase = false;
        ecu->mod_brake_bar_x10 = req_bar_x10;
        return;
    }

    if (lock_mask != 0U) {
        ecu->abs_active = true;
        ecu->abs_release_phase = true;
    } else if (ecu->abs_active && (max_slip_pct < 12U)) {
        ecu->abs_release_phase = false;
        if (ecu->mod_brake_bar_x10 >= req_bar_x10) {
            ecu->abs_active = false;
        }
    }

    if (ecu->abs_active) {
        if (ecu->abs_release_phase) {
            /* Modulate down toward ~45% of requested pressure during lock. */
            const uint16_t floor_bar = (uint16_t)(((uint32_t)req_bar_x10 * 45U) / 100U);
            if (ecu->mod_brake_bar_x10 > (uint16_t)(floor_bar + 120U)) {
                ecu->mod_brake_bar_x10 = (uint16_t)(ecu->mod_brake_bar_x10 - 120U);
            } else {
                ecu->mod_brake_bar_x10 = floor_bar;
                ecu->abs_release_phase = false;
            }
        } else {
            /* Ramp pressure back up toward driver request. */
            const uint32_t ramped = (uint32_t)ecu->mod_brake_bar_x10 + 90U;
            ecu->mod_brake_bar_x10 = (ramped >= req_bar_x10) ? req_bar_x10 : (uint16_t)ramped;
        }
    } else {
        ecu->mod_brake_bar_x10 = req_bar_x10;
    }
}

autocore_status_t ecu_abs_step(ecu_abs_t *ecu, autocore_time_us_t now_us) {
    if ((ecu == NULL) || (ecu->can == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }

    abs_drain_rx(ecu, now_us);

    if (autocore_periodic_due(&ecu->timer_20ms, now_us)) {
        abs_update_control(ecu);

        autocore_msg_brake_abs_status_t brake;
        brake.brake_pressure_x10 = ecu->mod_brake_bar_x10;
        brake.vehicle_ref_speed_x100 = autocore_clamp_u16(ecu->inputs.vehicle_ref_speed_x100,
                                                          AUTOCORE_SPEED_X100_MAX_RAW);
        brake.wheel_lock_mask = ecu->wheel_lock_mask;
        brake.sensor_fault_mask = ecu->sensor_fault_mask;
        brake.abs_active = ecu->abs_active;
        brake.abs_warning_lamp = ecu->abs_warning_lamp;

        autocore_can_frame_t frame;
        if (autocore_encode_brake_abs_status(&brake, &ecu->tx_e2e_brake, &frame) == AUTOCORE_OK) {
            abs_try_send(ecu, &frame);
        }

        autocore_msg_wheel_speeds_t ws;
        ws.fl_x10 = ((ecu->sensor_fault_mask & 0x01U) != 0U)
                        ? AUTOCORE_SNA_U12
                        : autocore_clamp_u16(ecu->inputs.wheel_speed_x10[0], AUTOCORE_WHEEL_X10_MAX_RAW);
        ws.fr_x10 = ((ecu->sensor_fault_mask & 0x02U) != 0U)
                        ? AUTOCORE_SNA_U12
                        : autocore_clamp_u16(ecu->inputs.wheel_speed_x10[1], AUTOCORE_WHEEL_X10_MAX_RAW);
        ws.rl_x10 = ((ecu->sensor_fault_mask & 0x04U) != 0U)
                        ? AUTOCORE_SNA_U12
                        : autocore_clamp_u16(ecu->inputs.wheel_speed_x10[2], AUTOCORE_WHEEL_X10_MAX_RAW);
        ws.rr_x10 = ((ecu->sensor_fault_mask & 0x08U) != 0U)
                        ? AUTOCORE_SNA_U12
                        : autocore_clamp_u16(ecu->inputs.wheel_speed_x10[3], AUTOCORE_WHEEL_X10_MAX_RAW);

        if (autocore_encode_wheel_speeds(&ws, &ecu->tx_e2e_wheels, &frame) == AUTOCORE_OK) {
            abs_try_send(ecu, &frame);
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
        if (autocore_encode_heartbeat(ECU_ABS_ID_HB, &hb, &ecu->tx_e2e_hb, &frame) == AUTOCORE_OK) {
            abs_try_send(ecu, &frame);
        }
    }

    return AUTOCORE_OK;
}
