#include "autocore_control_plane.h"

#include <string.h>

void autocore_control_init(autocore_control_state_t *ctrl) {
    if (ctrl == NULL) {
        return;
    }
    memset(ctrl, 0, sizeof(*ctrl));
    ctrl->paused = false;
    ctrl->speed_multiplier = 1.0f;
    ctrl->driver.ignition_on = true;
    ctrl->driver.throttle_pct = 0.0f;
    ctrl->driver.brake_pct = 0.0f;
    ctrl->driver.road_friction_mu = 0.95f;
    ctrl->driver.shift_mode = AUTOCORE_SHIFT_MODE_D;
    ctrl->driver.manual_gear = AUTOCORE_GEAR_1;
    ctrl->active_fault = AUTOCORE_FAULT_NONE;
    ctrl->active_attack = AUTOCORE_ATTACK_NONE;
    ctrl->attack_ticks_left = 0U;
}

const char *autocore_fault_name(autocore_fault_type_t f) {
    switch (f) {
        case AUTOCORE_FAULT_OVERHEAT:     return "overheat";
        case AUTOCORE_FAULT_ENG_SENSOR:   return "engine_sensor";
        case AUTOCORE_FAULT_ENG_MISFIRE:  return "engine_misfire";
        case AUTOCORE_FAULT_ABS_WHEEL_FL: return "abs_wheel_fl";
        case AUTOCORE_FAULT_TCU_LIMP:     return "tcu_limp";
        case AUTOCORE_FAULT_ENG_OFFLINE:  return "engine_offline";
        case AUTOCORE_FAULT_ABS_OFFLINE:  return "abs_offline";
        case AUTOCORE_FAULT_NONE:
        default:                          return "none";
    }
}

const char *autocore_attack_name(autocore_attack_type_t a) {
    switch (a) {
        case AUTOCORE_ATTACK_FLOOD_PT:   return "flood_pt";
        case AUTOCORE_ATTACK_REPLAY:     return "replay";
        case AUTOCORE_ATTACK_SPOOF_CRC:  return "spoof_crc";
        case AUTOCORE_ATTACK_WRONG_BUS:  return "wrong_bus";
        case AUTOCORE_ATTACK_UNKNOWN_ID: return "unknown_id";
        case AUTOCORE_ATTACK_ANOMALY:    return "anomaly_rpm";
        case AUTOCORE_ATTACK_NONE:
        default:                         return "none";
    }
}

const char *autocore_health_name(autocore_health_t h) {
    switch (h) {
        case AUTOCORE_HEALTH_INITIALIZING: return "INITIALIZING";
        case AUTOCORE_HEALTH_OPERATIONAL:  return "OPERATIONAL";
        case AUTOCORE_HEALTH_DEGRADED:     return "DEGRADED";
        case AUTOCORE_HEALTH_FAULT:        return "FAULT";
        case AUTOCORE_HEALTH_OFFLINE:
        default:                           return "OFFLINE";
    }
}

const char *autocore_sec_sev_name(autocore_sec_severity_t s) {
    switch (s) {
        case AUTOCORE_SEC_SEV_INFO:     return "INFO";
        case AUTOCORE_SEC_SEV_LOW:      return "LOW";
        case AUTOCORE_SEC_SEV_MEDIUM:   return "MEDIUM";
        case AUTOCORE_SEC_SEV_HIGH:     return "HIGH";
        case AUTOCORE_SEC_SEV_CRITICAL: return "CRITICAL";
        case AUTOCORE_SEC_SEV_NONE:
        default:                        return "NONE";
    }
}

const char *autocore_sec_cat_name(autocore_sec_category_t c) {
    switch (c) {
        case AUTOCORE_SEC_CAT_FLOOD:     return "FLOOD";
        case AUTOCORE_SEC_CAT_REPLAY:    return "REPLAY";
        case AUTOCORE_SEC_CAT_SPOOF:     return "SPOOF";
        case AUTOCORE_SEC_CAT_ANOMALY:   return "ANOMALY";
        case AUTOCORE_SEC_CAT_COMM_LOSS: return "COMM_LOSS";
        case AUTOCORE_SEC_CAT_UNAUTH_ID: return "UNAUTH_ID";
        case AUTOCORE_SEC_CAT_NONE:
        default:                         return "NONE";
    }
}
