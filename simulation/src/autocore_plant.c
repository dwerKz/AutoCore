#include "autocore_plant.h"

#include <string.h>

static float clampf(float x, float lo, float hi) {
    if (x < lo) { return lo; }
    if (x > hi) { return hi; }
    return x;
}

static float gear_ratio(autocore_gear_t g) {
    switch (g) {
        case AUTOCORE_GEAR_1: return 3.60f;
        case AUTOCORE_GEAR_2: return 2.19f;
        case AUTOCORE_GEAR_3: return 1.41f;
        case AUTOCORE_GEAR_4: return 1.00f;
        case AUTOCORE_GEAR_5: return 0.79f;
        case AUTOCORE_GEAR_6: return 0.64f;
        case AUTOCORE_GEAR_R: return 3.40f;
        default:              return 0.0f;
    }
}

void autocore_plant_reset(autocore_plant_t *plant) {
    if (plant == NULL) {
        return;
    }
    plant->speed_ms = 0.0f;
    for (size_t i = 0U; i < 4U; ++i) {
        plant->wheel_speed_ms[i] = 0.0f;
    }
    plant->engine_rpm = 820.0f;
    plant->engine_load_pct = 12.0f;
    plant->coolant_temp_c = 78.0f;
    plant->oil_temp_c = 72.0f;
    plant->fuel_rate_lh = 0.9f;
    plant->output_shaft_rpm = 0.0f;
    plant->can_brake_bar = 0.0f;
    plant->can_abs_active = false;
    plant->can_actual_gear = AUTOCORE_GEAR_1;
    plant->can_shift_in_progress = false;
}

autocore_status_t autocore_plant_init(autocore_plant_t *plant,
                                      autocore_can_iface_t *tap_pt,
                                      autocore_can_iface_t *tap_ch) {
    if ((plant == NULL) || (tap_pt == NULL) || (tap_ch == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if ((!tap_pt->listen_only) || (!tap_ch->listen_only)) {
        return AUTOCORE_ERR_PERMISSION;
    }
    memset(plant, 0, sizeof(*plant));
    plant->tap_pt = tap_pt;
    plant->tap_ch = tap_ch;
    autocore_plant_reset(plant);
    return AUTOCORE_OK;
}

void autocore_plant_consume_can(autocore_plant_t *plant) {
    if (plant == NULL) {
        return;
    }
    autocore_can_frame_t rx;
    while (autocore_can_recv(plant->tap_pt, &rx) == AUTOCORE_OK) {
        if (rx.can_id == AUTOCORE_ID_TCU_STATUS) {
            autocore_msg_tcu_status_t m;
            if (autocore_decode_tcu_status(&rx, NULL, NULL, &m) == AUTOCORE_OK) {
                if (m.actual_gear <= (uint8_t)AUTOCORE_GEAR_6) {
                    plant->can_actual_gear = (autocore_gear_t)m.actual_gear;
                }
                plant->can_shift_in_progress = m.shift_in_progress;
            }
        }
    }
    while (autocore_can_recv(plant->tap_ch, &rx) == AUTOCORE_OK) {
        if (rx.can_id == AUTOCORE_ID_BRAKE_ABS_STATUS) {
            autocore_msg_brake_abs_status_t m;
            if (autocore_decode_brake_abs_status(&rx, NULL, NULL, &m) == AUTOCORE_OK) {
                if (m.brake_pressure_x10 != AUTOCORE_SNA_U16) {
                    plant->can_brake_bar = (float)m.brake_pressure_x10 * 0.1f;
                }
                plant->can_abs_active = m.abs_active;
            }
        }
    }
}

void autocore_plant_step(autocore_plant_t *plant,
                         const autocore_control_state_t *ctrl,
                         float dt_s) {
    if ((plant == NULL) || (ctrl == NULL) || (dt_s <= 0.0f)) {
        return;
    }

    const float mass_kg = 1450.0f;
    const float g = 9.81f;
    const float wheel_r = 0.31f;
    const float final_drive = 3.70f;
    const float mu = clampf(ctrl->driver.road_friction_mu, 0.15f, 1.0f);
    const float throttle = ctrl->driver.ignition_on
                               ? clampf(ctrl->driver.throttle_pct, 0.0f, 100.0f)
                               : 0.0f;
    const float ratio = gear_ratio(plant->can_actual_gear);

    /* Output shaft speed derived from vehicle speed */
    const float wheel_rpm = (plant->speed_ms / (2.0f * 3.1415926f * wheel_r)) * 60.0f;
    plant->output_shaft_rpm = clampf(wheel_rpm * final_drive, 0.0f, 9900.0f);

    /* Engine RPM coupled to wheel/gear when engaged */
    float torque_nm = 0.0f;
    if (!ctrl->driver.ignition_on) {
        plant->engine_rpm = 0.0f;
        plant->engine_load_pct = 0.0f;
    } else if (ratio > 0.0f) {
        const float wheel_coupled_rpm = plant->output_shaft_rpm * ratio;
        const float target_rpm = (wheel_coupled_rpm < 850.0f)
                                     ? (850.0f + throttle * 16.0f)
                                     : wheel_coupled_rpm;
        plant->engine_rpm += (target_rpm - plant->engine_rpm) * clampf(dt_s * 8.0f, 0.0f, 1.0f);
        plant->engine_rpm = clampf(plant->engine_rpm, 780.0f, 7200.0f);

        /* Simplified torque curve peaking around 240 Nm */
        float peak_torque = 180.0f + 60.0f * (1.0f - ((plant->engine_rpm - 4000.0f) / 3500.0f) *
                                                     ((plant->engine_rpm - 4000.0f) / 3500.0f));
        peak_torque = clampf(peak_torque, 120.0f, 240.0f);
        torque_nm = peak_torque * (throttle / 100.0f);
        if (plant->can_shift_in_progress) {
            torque_nm *= 0.45f;
        }
        if (plant->engine_rpm >= 6800.0f) {
            torque_nm = 0.0f;
        }
        plant->engine_load_pct = clampf(10.0f + (throttle * 0.9f), 0.0f, 100.0f);
    } else {
        /* P or N free rev */
        const float free_rpm = 820.0f + (throttle * 48.0f);
        plant->engine_rpm += (free_rpm - plant->engine_rpm) * clampf(dt_s * 5.0f, 0.0f, 1.0f);
        plant->engine_load_pct = clampf(8.0f + throttle * 0.35f, 0.0f, 100.0f);
    }

    /* Longitudinal forces */
    float drive_force_n = 0.0f;
    if ((ratio > 0.0f) && (plant->can_actual_gear != AUTOCORE_GEAR_P)) {
        drive_force_n = (torque_nm * ratio * final_drive * 0.90f) / wheel_r;
        const float max_drive_traction = mass_kg * g * mu * 0.6f;
        drive_force_n = clampf(drive_force_n, 0.0f, max_drive_traction);
    }

    /* Braking force driven closed-loop by CAN 0x080 brake pressure */
    const float max_brake_traction = mass_kg * g * mu;
    const float requested_brake_n = plant->can_brake_bar * 120.0f; /* 100 bar -> 12 kN */
    const float brake_force_n = clampf(requested_brake_n, 0.0f, max_brake_traction);

    const float drag_n = 0.5f * 1.225f * 0.30f * 2.2f * plant->speed_ms * plant->speed_ms;
    const float rolling_n = (plant->speed_ms > 0.05f) ? (0.015f * mass_kg * g) : 0.0f;

    float net_force_n = drive_force_n - brake_force_n - drag_n - rolling_n;
    if ((plant->speed_ms <= 0.02f) && (drive_force_n <= (brake_force_n + rolling_n))) {
        plant->speed_ms = 0.0f;
    } else {
        plant->speed_ms = clampf(plant->speed_ms + ((net_force_n / mass_kg) * dt_s), 0.0f, 75.0f);
    }

    /* Per-wheel traction & lock model: high brake pressure vs mu causes wheel lockup. */
    const float lock_threshold_n = max_brake_traction * 0.88f;
    const bool front_bias_lock = (plant->speed_ms > 2.2f) && (requested_brake_n > lock_threshold_n);
    for (size_t i = 0U; i < 4U; ++i) {
        const float bias = (i < 2U) ? 1.0f : 0.78f; /* front brakes bite harder */
        if (front_bias_lock && ((requested_brake_n * bias) > (lock_threshold_n * 0.82f))) {
            /* Slip grows if brake torque exceeds tire-road friction limit */
            const float slip_factor = clampf(0.45f + (mu * 0.30f) - (plant->can_brake_bar / 400.0f),
                                             0.25f, 0.88f);
            const float target_w = plant->speed_ms * slip_factor;
            plant->wheel_speed_ms[i] += (target_w - plant->wheel_speed_ms[i]) * clampf(dt_s * 14.0f, 0.0f, 1.0f);
        } else {
            /* Wheels track vehicle speed cleanly */
            plant->wheel_speed_ms[i] += (plant->speed_ms - plant->wheel_speed_ms[i]) *
                                        clampf(dt_s * 16.0f, 0.0f, 1.0f);
        }
        plant->wheel_speed_ms[i] = clampf(plant->wheel_speed_ms[i], 0.0f, 75.0f);
    }

    /* Thermal model */
    float target_coolant = ctrl->driver.ignition_on
                               ? (86.0f + (plant->engine_load_pct * 0.12f))
                               : 25.0f;
    if (ctrl->active_fault == AUTOCORE_FAULT_OVERHEAT) {
        target_coolant = 124.0f;
    }
    const float therm_tau = (ctrl->active_fault == AUTOCORE_FAULT_OVERHEAT) ? 0.55f : 0.08f;
    plant->coolant_temp_c += (target_coolant - plant->coolant_temp_c) * clampf(dt_s * therm_tau, 0.0f, 1.0f);
    plant->oil_temp_c += ((plant->coolant_temp_c + 4.0f) - plant->oil_temp_c) * clampf(dt_s * 0.06f, 0.0f, 1.0f);
    plant->coolant_temp_c = clampf(plant->coolant_temp_c, -40.0f, 200.0f);
    plant->oil_temp_c = clampf(plant->oil_temp_c, -40.0f, 200.0f);

    /* Fuel rate L/h */
    if (!ctrl->driver.ignition_on) {
        plant->fuel_rate_lh = 0.0f;
    } else {
        plant->fuel_rate_lh = clampf(0.6f + (plant->engine_rpm / 6000.0f) *
                                     (2.5f + plant->engine_load_pct * 0.22f), 0.0f, 95.0f);
    }
}
