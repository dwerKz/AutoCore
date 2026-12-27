#include "autocore_sim_engine.h"

#include <string.h>

static void apply_control_to_ecu_inputs(autocore_sim_t *sim) {
    const autocore_plant_t *p = &sim->plant;
    const autocore_control_state_t *c = &sim->ctrl;

    ecu_engine_inputs_t ein;
    memset(&ein, 0, sizeof(ein));
    ein.ignition_on = c->driver.ignition_on;
    ein.rpm_x4 = autocore_clamp_u16((uint32_t)(p->engine_rpm * 4.0f), AUTOCORE_ENGINE_RPM_MAX_RAW);
    ein.throttle_x2 = (uint8_t)autocore_clamp_u16((uint32_t)(c->driver.throttle_pct * 2.0f),
                                                  AUTOCORE_PCT_MAX_RAW);
    ein.load_x2 = (uint8_t)autocore_clamp_u16((uint32_t)(p->engine_load_pct * 2.0f),
                                              AUTOCORE_PCT_MAX_RAW);
    const int cool_raw = (int)(p->coolant_temp_c + 40.0f);
    const int oil_raw = (int)(p->oil_temp_c + 40.0f);
    ein.coolant_temp_raw = (cool_raw < 0) ? 0U : ((cool_raw > 250) ? 250U : (uint8_t)cool_raw);
    ein.oil_temp_raw = (oil_raw < 0) ? 0U : ((oil_raw > 250) ? 250U : (uint8_t)oil_raw);
    ein.fuel_rate_x100 = autocore_clamp_u16((uint32_t)(p->fuel_rate_lh * 100.0f),
                                            AUTOCORE_FUEL_RATE_MAX_RAW);
    if (c->active_fault == AUTOCORE_FAULT_OVERHEAT) {
        ein.fault_inject_mask |= ECU_ENGINE_FAULT_OVERHEAT;
    }
    if (c->active_fault == AUTOCORE_FAULT_ENG_SENSOR) {
        ein.fault_inject_mask |= ECU_ENGINE_FAULT_SENSOR;
    }
    if (c->active_fault == AUTOCORE_FAULT_ENG_MISFIRE) {
        ein.fault_inject_mask |= ECU_ENGINE_FAULT_MISFIRE;
    }
    ecu_engine_set_inputs(&sim->eng, &ein);

    ecu_tcu_inputs_t tin;
    memset(&tin, 0, sizeof(tin));
    tin.requested_mode = c->driver.shift_mode;
    tin.manual_target_gear = c->driver.manual_gear;
    tin.output_shaft_speed_x2 = autocore_clamp_u16((uint32_t)(p->output_shaft_rpm * 2.0f),
                                                   AUTOCORE_SHAFT_RPM_MAX_RAW);
    tin.fault_inject_limp = (c->active_fault == AUTOCORE_FAULT_TCU_LIMP);
    ecu_tcu_set_inputs(&sim->tcu, &tin);

    ecu_abs_inputs_t ain;
    memset(&ain, 0, sizeof(ain));
    ain.brake_pedal_pct_x2 = (uint8_t)autocore_clamp_u16((uint32_t)(c->driver.brake_pct * 2.0f),
                                                         AUTOCORE_PCT_MAX_RAW);
    const float ref_kmh = p->speed_ms * 3.6f;
    ain.vehicle_ref_speed_x100 = autocore_clamp_u16((uint32_t)(ref_kmh * 100.0f),
                                                    AUTOCORE_SPEED_X100_MAX_RAW);
    for (size_t i = 0U; i < 4U; ++i) {
        const float w_kmh = p->wheel_speed_ms[i] * 3.6f;
        ain.wheel_speed_x10[i] = autocore_clamp_u16((uint32_t)(w_kmh * 10.0f),
                                                    AUTOCORE_WHEEL_X10_MAX_RAW);
    }
    if (c->active_fault == AUTOCORE_FAULT_ABS_WHEEL_FL) {
        ain.sensor_fault_inject_mask = 0x01U;
    }
    ecu_abs_set_inputs(&sim->abs, &ain);
}

autocore_status_t autocore_sim_init(autocore_sim_t *sim) {
    if (sim == NULL) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    memset(sim, 0, sizeof(*sim));
    autocore_inmem_bus_init(&sim->bus_pt);
    autocore_inmem_bus_init(&sim->bus_ch);
    autocore_control_init(&sim->ctrl);

    autocore_status_t st = AUTOCORE_OK;
    st |= autocore_inmem_attach(&sim->bus_pt, AUTOCORE_ECU_ENGINE, AUTOCORE_BUS_POWERTRAIN, false, false, &sim->if_eng);
    st |= autocore_inmem_attach(&sim->bus_pt, AUTOCORE_ECU_TCU, AUTOCORE_BUS_POWERTRAIN, false, false, &sim->if_tcu);
    st |= autocore_inmem_attach(&sim->bus_ch, AUTOCORE_ECU_ABS, AUTOCORE_BUS_CHASSIS, false, false, &sim->if_abs);
    st |= autocore_inmem_attach(&sim->bus_ch, AUTOCORE_ECU_DASHBOARD, AUTOCORE_BUS_CHASSIS, false, false, &sim->if_dash);
    st |= autocore_inmem_attach(&sim->bus_pt, AUTOCORE_ECU_GATEWAY, AUTOCORE_BUS_POWERTRAIN, false, false, &sim->if_gw_pt);
    st |= autocore_inmem_attach(&sim->bus_ch, AUTOCORE_ECU_GATEWAY, AUTOCORE_BUS_CHASSIS, false, false, &sim->if_gw_ch);
    st |= autocore_inmem_attach(&sim->bus_pt, AUTOCORE_ECU_SECURITY, AUTOCORE_BUS_POWERTRAIN, true, false, &sim->if_sec_tap_pt);
    st |= autocore_inmem_attach(&sim->bus_ch, AUTOCORE_ECU_SECURITY, AUTOCORE_BUS_CHASSIS, true, false, &sim->if_sec_tap_ch);
    st |= autocore_inmem_attach(&sim->bus_ch, AUTOCORE_ECU_SECURITY, AUTOCORE_BUS_CHASSIS, false, false, &sim->if_sec_tx_ch);
    st |= autocore_inmem_attach(&sim->bus_pt, AUTOCORE_ECU_TEST_INJECTOR, AUTOCORE_BUS_POWERTRAIN, true, false, &sim->if_plant_tap_pt);
    st |= autocore_inmem_attach(&sim->bus_ch, AUTOCORE_ECU_TEST_INJECTOR, AUTOCORE_BUS_CHASSIS, true, false, &sim->if_plant_tap_ch);
    st |= autocore_inmem_attach(&sim->bus_pt, AUTOCORE_ECU_TEST_INJECTOR, AUTOCORE_BUS_POWERTRAIN, false, false, &sim->if_inj_pt);
    st |= autocore_inmem_attach(&sim->bus_ch, AUTOCORE_ECU_TEST_INJECTOR, AUTOCORE_BUS_CHASSIS, false, false, &sim->if_inj_ch);
    st |= autocore_inmem_attach(&sim->bus_pt, AUTOCORE_ECU_TEST_INJECTOR, AUTOCORE_BUS_POWERTRAIN, true, false, &sim->if_inj_tap_pt);
    st |= autocore_inmem_attach(&sim->bus_ch, AUTOCORE_ECU_TEST_INJECTOR, AUTOCORE_BUS_CHASSIS, false, false, &sim->if_tester_ch);
    if (st != AUTOCORE_OK) {
        return st;
    }

    st |= ecu_engine_init(&sim->eng, &sim->if_eng, 0ULL);
    st |= ecu_tcu_init(&sim->tcu, &sim->if_tcu, 0ULL);
    st |= ecu_abs_init(&sim->abs, &sim->if_abs, 0ULL);
    st |= ecu_dashboard_init(&sim->dash, &sim->if_dash, 0ULL);
    st |= ecu_gateway_init(&sim->gw, &sim->if_gw_pt, &sim->if_gw_ch, 0ULL);
    st |= ecu_security_init(&sim->sec, &sim->if_sec_tap_pt, &sim->if_sec_tap_ch, &sim->if_sec_tx_ch, 0ULL);
    st |= autocore_plant_init(&sim->plant, &sim->if_plant_tap_pt, &sim->if_plant_tap_ch);
    st |= autocore_injector_init(&sim->injector, &sim->if_inj_pt, &sim->if_inj_ch, &sim->if_inj_tap_pt);
    return st;
}

void autocore_sim_reset(autocore_sim_t *sim) {
    if (sim == NULL) {
        return;
    }
    (void)autocore_sim_init(sim);
}

static void drain_tester_rx(autocore_sim_t *sim) {
    autocore_can_frame_t rx;
    while (autocore_can_recv(&sim->if_tester_ch, &rx) == AUTOCORE_OK) {
        if ((rx.can_id >= AUTOCORE_ID_UDS_RESP_BASE) &&
            (rx.can_id <= AUTOCORE_ID_UDS_RESP_MAX)) {
            autocore_uds_sf_t resp;
            if (autocore_decode_uds_sf(&rx, &resp) == AUTOCORE_OK) {
                sim->last_uds_resp_id = rx.can_id;
                sim->last_uds_resp_len = resp.len;
                memset(sim->last_uds_resp, 0, sizeof(sim->last_uds_resp));
                memcpy(sim->last_uds_resp, resp.payload, resp.len);
            }
        }
    }
}

void autocore_sim_step_10ms(autocore_sim_t *sim) {
    if (sim == NULL) {
        return;
    }
    /* Pausing freezes SIM_TICK completely -> zero false communication timeouts! */
    if (sim->ctrl.paused) {
        return;
    }

    sim->sim_time_us += AUTOCORE_SIM_STEP_US;
    const autocore_time_us_t now = sim->sim_time_us;
    autocore_inmem_bus_set_time(&sim->bus_pt, now);
    autocore_inmem_bus_set_time(&sim->bus_ch, now);

    /* 1. Feed sensor values from plant over Control Plane. */
    apply_control_to_ecu_inputs(sim);

    /* 2. Step producer ECUs (respect simulated ECU power-off faults). */
    if (sim->ctrl.active_fault != AUTOCORE_FAULT_ENG_OFFLINE) {
        (void)ecu_engine_step(&sim->eng, now);
    }
    (void)ecu_tcu_step(&sim->tcu, now);
    if (sim->ctrl.active_fault != AUTOCORE_FAULT_ABS_OFFLINE) {
        (void)ecu_abs_step(&sim->abs, now);
    }

    /* 3. Optional fault/attack injector on isolated virtual bus. */
    autocore_injector_step(&sim->injector, &sim->ctrl);

    /* 4. Dispatch native frames on both buses (11-bit logical arbitration). */
    (void)autocore_inmem_dispatch_all(&sim->bus_pt, 256U);
    (void)autocore_inmem_dispatch_all(&sim->bus_ch, 256U);

    /* 5. Gateway routes allowlisted frames between PT and CH + local HB. */
    (void)ecu_gateway_step(&sim->gw, now);
    (void)autocore_inmem_dispatch_all(&sim->bus_pt, 256U);
    (void)autocore_inmem_dispatch_all(&sim->bus_ch, 256U);

    /* 6. Passive IDS inspects both buses via listen-only taps (with cross-bus correlation). */
    (void)ecu_security_step(&sim->sec, now, true);
    (void)autocore_inmem_dispatch_all(&sim->bus_ch, 128U);

    /* 7. Dashboard consumes Chassis frames & updates lamps/stale masks. */
    (void)ecu_dashboard_step(&sim->dash, now);
    (void)autocore_inmem_dispatch_all(&sim->bus_ch, 128U);

    /* 8. Tester, Injector capture, and Plant close the loop passively via CAN. */
    drain_tester_rx(sim);
    autocore_injector_capture(&sim->injector);
    autocore_plant_consume_can(&sim->plant);
    autocore_plant_step(&sim->plant, &sim->ctrl, 0.010f);
}

void autocore_sim_run_ms(autocore_sim_t *sim, uint32_t duration_ms) {
    if (sim == NULL) {
        return;
    }
    const uint32_t ticks = duration_ms / 10U;
    for (uint32_t i = 0U; i < ticks; ++i) {
        autocore_sim_step_10ms(sim);
    }
}

autocore_status_t autocore_sim_send_uds(autocore_sim_t *sim,
                                        uint16_t req_id,
                                        const uint8_t *payload,
                                        uint8_t len) {
    if ((sim == NULL) || (payload == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    autocore_uds_sf_t req;
    memset(&req, 0, sizeof(req));
    if ((len == 0U) || (len > AUTOCORE_UDS_MAX_SF_LEN)) {
        return AUTOCORE_ERR_INVALID_LEN;
    }
    req.len = len;
    memcpy(req.payload, payload, len);

    autocore_can_frame_t frame;
    const autocore_status_t st = autocore_encode_uds_sf(req_id, &req, &frame);
    if (st != AUTOCORE_OK) {
        return st;
    }
    sim->last_uds_resp_len = 0U;
    sim->last_uds_resp_id = 0U;
    return autocore_can_send(&sim->if_tester_ch, &frame);
}

void autocore_sim_get_telemetry(const autocore_sim_t *sim, autocore_telemetry_t *out) {
    if ((sim == NULL) || (out == NULL)) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->sim_time_us = sim->sim_time_us;
    out->paused = sim->ctrl.paused;
    out->speed_multiplier = sim->ctrl.speed_multiplier;
    out->vehicle_speed_kmh = sim->plant.speed_ms * 3.6f;
    out->engine_rpm = sim->plant.engine_rpm;
    out->throttle_pct = sim->ctrl.driver.throttle_pct;
    out->engine_load_pct = sim->plant.engine_load_pct;
    out->coolant_temp_c = sim->plant.coolant_temp_c;
    out->oil_temp_c = sim->plant.oil_temp_c;
    out->fuel_rate_lh = sim->plant.fuel_rate_lh;
    out->brake_pressure_bar = (float)sim->abs.mod_brake_bar_x10 * 0.1f;
    for (size_t i = 0U; i < 4U; ++i) {
        out->wheel_speed_kmh[i] = sim->plant.wheel_speed_ms[i] * 3.6f;
    }
    out->actual_gear = (uint8_t)sim->tcu.actual_gear;
    out->target_gear = (uint8_t)sim->tcu.target_gear;
    out->shift_mode = (uint8_t)sim->tcu.active_mode;
    out->engine_state = sim->eng.engine_state;
    out->abs_active = sim->abs.abs_active;
    out->abs_warning_lamp = sim->abs.abs_warning_lamp;
    out->shift_in_progress = sim->tcu.shift_in_progress;
    out->tcu_degraded = sim->tcu.tcu_degraded;
    out->warning_lamp_mask = sim->dash.warning_lamp_mask;
    out->comm_timeout_mask = sim->dash.comm_timeout_mask;
    out->total_dtcs = sim->dash.aggregated_dtc_count;

    out->ecu_health[0] = (sim->ctrl.active_fault == AUTOCORE_FAULT_ENG_OFFLINE)
                             ? (uint8_t)AUTOCORE_HEALTH_OFFLINE
                             : (uint8_t)sim->eng.health;
    out->ecu_health[1] = (uint8_t)sim->tcu.health;
    out->ecu_health[2] = (sim->ctrl.active_fault == AUTOCORE_FAULT_ABS_OFFLINE)
                             ? (uint8_t)AUTOCORE_HEALTH_OFFLINE
                             : (uint8_t)sim->abs.health;
    out->ecu_health[3] = (uint8_t)sim->dash.health;
    out->ecu_health[4] = (uint8_t)sim->gw.health;
    out->ecu_health[5] = (uint8_t)sim->sec.health;

    out->ecu_dtc_count[0] = autocore_dtc_count(&sim->eng.dtcs, AUTOCORE_DTC_STATUS_ACTIVE_MASK);
    out->ecu_dtc_count[1] = autocore_dtc_count(&sim->tcu.dtcs, AUTOCORE_DTC_STATUS_ACTIVE_MASK);
    out->ecu_dtc_count[2] = autocore_dtc_count(&sim->abs.dtcs, AUTOCORE_DTC_STATUS_ACTIVE_MASK);
    out->ecu_dtc_count[3] = autocore_dtc_count(&sim->dash.dtcs, AUTOCORE_DTC_STATUS_ACTIVE_MASK);
    out->ecu_dtc_count[4] = autocore_dtc_count(&sim->gw.dtcs, AUTOCORE_DTC_STATUS_ACTIVE_MASK);
    out->ecu_dtc_count[5] = autocore_dtc_count(&sim->sec.dtcs, AUTOCORE_DTC_STATUS_ACTIVE_MASK);

    out->gw_fwd_pt_ch = sim->gw.forwarded_pt_to_ch;
    out->gw_fwd_ch_pt = sim->gw.forwarded_ch_to_pt;
    out->gw_drop_policy = sim->gw.dropped_policy;
    out->gw_drop_rate = sim->gw.dropped_rate_limit;
    out->gw_drop_malformed = sim->gw.dropped_malformed;
    out->bus_pt_dispatched = sim->bus_pt.dispatched_count;
    out->bus_ch_dispatched = sim->bus_ch.dispatched_count;

    out->sec_frames_inspected = sim->sec.total_frames_inspected;
    out->sec_total_events = sim->sec.total_events;
    out->sec_confirmed_attacks = sim->sec.confirmed_attacks;
    out->sec_max_severity = (uint8_t)sim->sec.max_severity;
    out->sec_last_category = (uint8_t)sim->sec.last_category;
    out->sec_last_offending_id = sim->sec.last_offending_id;

    out->active_fault = (uint8_t)sim->ctrl.active_fault;
    out->active_attack = (uint8_t)sim->ctrl.active_attack;
    out->last_uds_resp_len = sim->last_uds_resp_len;
    out->last_uds_resp_id = sim->last_uds_resp_id;
    memcpy(out->last_uds_resp, sim->last_uds_resp, 7U);
}

bool autocore_sim_load_scenario(autocore_sim_t *sim, const char *name) {
    if ((sim == NULL) || (name == NULL)) {
        return false;
    }
    autocore_sim_reset(sim);
    if (strcmp(name, "normal_drive") == 0) {
        sim->ctrl.driver.throttle_pct = 55.0f;
        sim->ctrl.driver.brake_pct = 0.0f;
        sim->ctrl.driver.road_friction_mu = 0.95f;
        return true;
    }
    if (strcmp(name, "hard_brake_ice") == 0) {
        sim->ctrl.driver.throttle_pct = 80.0f;
        sim->ctrl.driver.road_friction_mu = 0.22f;
        /* Accelerate first on dry-ish traction to 55 km/h then slam brakes on ice */
        sim->ctrl.driver.road_friction_mu = 0.95f;
        autocore_sim_run_ms(sim, 3500U);
        sim->ctrl.driver.throttle_pct = 0.0f;
        sim->ctrl.driver.brake_pct = 95.0f;
        sim->ctrl.driver.road_friction_mu = 0.22f;
        return true;
    }
    if (strcmp(name, "engine_overheat") == 0) {
        sim->ctrl.driver.throttle_pct = 45.0f;
        sim->ctrl.active_fault = AUTOCORE_FAULT_OVERHEAT;
        return true;
    }
    if (strcmp(name, "ecu_comm_loss") == 0) {
        sim->ctrl.driver.throttle_pct = 40.0f;
        autocore_sim_run_ms(sim, 500U);
        sim->ctrl.active_fault = AUTOCORE_FAULT_ENG_OFFLINE;
        return true;
    }
    if (strcmp(name, "flood_attack") == 0) {
        sim->ctrl.driver.throttle_pct = 35.0f;
        autocore_sim_run_ms(sim, 400U);
        sim->ctrl.active_attack = AUTOCORE_ATTACK_FLOOD_PT;
        sim->ctrl.attack_ticks_left = 30U;
        return true;
    }
    if (strcmp(name, "replay_attack") == 0) {
        sim->ctrl.driver.throttle_pct = 35.0f;
        autocore_sim_run_ms(sim, 400U);
        sim->ctrl.active_attack = AUTOCORE_ATTACK_REPLAY;
        sim->ctrl.attack_ticks_left = 10U;
        return true;
    }
    if (strcmp(name, "spoof_attack") == 0) {
        sim->ctrl.driver.throttle_pct = 35.0f;
        autocore_sim_run_ms(sim, 400U);
        sim->ctrl.active_attack = AUTOCORE_ATTACK_SPOOF_CRC;
        sim->ctrl.attack_ticks_left = 5U;
        return true;
    }
    if (strcmp(name, "wrong_bus_attack") == 0) {
        sim->ctrl.driver.throttle_pct = 35.0f;
        autocore_sim_run_ms(sim, 400U);
        sim->ctrl.active_attack = AUTOCORE_ATTACK_WRONG_BUS;
        sim->ctrl.attack_ticks_left = 5U;
        return true;
    }
    if (strcmp(name, "anomaly_attack") == 0) {
        sim->ctrl.driver.throttle_pct = 35.0f;
        autocore_sim_run_ms(sim, 400U);
        sim->ctrl.active_attack = AUTOCORE_ATTACK_ANOMALY;
        sim->ctrl.attack_ticks_left = 3U;
        return true;
    }
    if (strcmp(name, "unknown_id_attack") == 0) {
        sim->ctrl.driver.throttle_pct = 30.0f;
        autocore_sim_run_ms(sim, 400U);
        sim->ctrl.active_attack = AUTOCORE_ATTACK_UNKNOWN_ID;
        sim->ctrl.attack_ticks_left = 3U;
        return true;
    }
    return false;
}
