#include "autocore_can_codec.h"

#include <string.h>

static void write_u16_le(uint8_t *dst, uint16_t val) {
    dst[0] = (uint8_t)(val & 0xFFU);
    dst[1] = (uint8_t)((val >> 8U) & 0xFFU);
}

static uint16_t read_u16_le(const uint8_t *src) {
    return (uint16_t)((uint16_t)src[0] | (uint16_t)(((uint16_t)src[1]) << 8U));
}

static void pack_u12_pair(uint8_t out[3], uint16_t a, uint16_t b) {
    const uint16_t va = (uint16_t)(a & 0x0FFFU);
    const uint16_t vb = (uint16_t)(b & 0x0FFFU);
    out[0] = (uint8_t)(va & 0xFFU);
    out[1] = (uint8_t)(((va >> 8U) & 0x0FU) | ((vb & 0x0FU) << 4U));
    out[2] = (uint8_t)((vb >> 4U) & 0xFFU);
}

static void unpack_u12_pair(const uint8_t in[3], uint16_t *a, uint16_t *b) {
    *a = (uint16_t)((uint16_t)in[0] | (uint16_t)(((uint16_t)(in[1] & 0x0FU)) << 8U));
    *b = (uint16_t)((uint16_t)((in[1] >> 4U) & 0x0FU) | (uint16_t)(((uint16_t)in[2]) << 4U));
}

static autocore_status_t verify_e2e_optional(const autocore_can_frame_t *frame,
                                             autocore_e2e_rx_t *rx_e2e,
                                             autocore_e2e_status_t *out_e2e) {
    if (rx_e2e == NULL) {
        const uint8_t expected = autocore_e2e_frame_crc(frame->can_id, frame->data);
        const bool ok = (frame->data[AUTOCORE_E2E_CRC_BYTE] == expected);
        if (out_e2e != NULL) {
            *out_e2e = ok ? AUTOCORE_E2E_OK : AUTOCORE_E2E_CRC_ERROR;
        }
        return ok ? AUTOCORE_OK : AUTOCORE_ERR_E2E_CRC;
    }

    const autocore_e2e_status_t st = autocore_e2e_rx_check(rx_e2e, frame);
    if (out_e2e != NULL) {
        *out_e2e = st;
    }
    if (st == AUTOCORE_E2E_CRC_ERROR) {
        return AUTOCORE_ERR_E2E_CRC;
    }
    if ((st == AUTOCORE_E2E_REPEATED) || (st == AUTOCORE_E2E_WRONG_SEQ)) {
        return AUTOCORE_ERR_E2E_SEQ;
    }
    if (st == AUTOCORE_E2E_INVALID_FRAME) {
        return AUTOCORE_ERR_INVALID_FRAME;
    }
    return AUTOCORE_OK;
}

static bool valid_u16_or_sna(uint16_t val, uint16_t max_val) {
    return (val <= max_val) || (val == AUTOCORE_SNA_U16);
}

static bool valid_u12_or_sna(uint16_t val, uint16_t max_val) {
    return (val <= max_val) || (val == AUTOCORE_SNA_U12);
}

static bool valid_u8_or_sna(uint8_t val, uint8_t max_val) {
    return (val <= max_val) || (val == AUTOCORE_SNA_U8);
}

static bool is_valid_gear(uint8_t gear) {
    return (gear <= (uint8_t)AUTOCORE_GEAR_6) || (gear == (uint8_t)AUTOCORE_GEAR_INVALID);
}

static bool is_valid_uds_id(uint16_t can_id) {
    return (can_id == AUTOCORE_ID_UDS_FUNC_REQ) ||
           ((can_id >= AUTOCORE_ID_UDS_REQ_BASE) && (can_id <= AUTOCORE_ID_UDS_REQ_MAX)) ||
           ((can_id >= AUTOCORE_ID_UDS_RESP_BASE) && (can_id <= AUTOCORE_ID_UDS_RESP_MAX));
}

autocore_status_t autocore_encode_brake_abs_status(const autocore_msg_brake_abs_status_t *msg,
                                                   autocore_e2e_tx_t *tx_e2e,
                                                   autocore_can_frame_t *out_frame) {
    if ((msg == NULL) || (tx_e2e == NULL) || (out_frame == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (!valid_u16_or_sna(msg->brake_pressure_x10, AUTOCORE_BRAKE_BAR_MAX_RAW) ||
        !valid_u16_or_sna(msg->vehicle_ref_speed_x100, AUTOCORE_SPEED_X100_MAX_RAW) ||
        (msg->wheel_lock_mask > 0x0FU) || (msg->sensor_fault_mask > 0x0FU)) {
        return AUTOCORE_ERR_OUT_OF_RANGE;
    }

    memset(out_frame, 0, sizeof(*out_frame));
    out_frame->can_id = AUTOCORE_ID_BRAKE_ABS_STATUS;
    out_frame->dlc = AUTOCORE_CAN_MAX_DLC;
    write_u16_le(&out_frame->data[0], msg->brake_pressure_x10);
    write_u16_le(&out_frame->data[2], msg->vehicle_ref_speed_x100);
    out_frame->data[4] = (uint8_t)((msg->wheel_lock_mask & 0x0FU) |
                                   ((msg->sensor_fault_mask & 0x0FU) << 4U));
    out_frame->data[5] = (uint8_t)((msg->abs_active ? 0x01U : 0x00U) |
                                   (msg->abs_warning_lamp ? 0x02U : 0x00U));
    return autocore_e2e_tx_protect(tx_e2e, out_frame);
}

autocore_status_t autocore_decode_brake_abs_status(const autocore_can_frame_t *frame,
                                                   autocore_e2e_rx_t *rx_e2e,
                                                   autocore_e2e_status_t *out_e2e,
                                                   autocore_msg_brake_abs_status_t *out_msg) {
    if ((frame == NULL) || (out_msg == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (frame->can_id != AUTOCORE_ID_BRAKE_ABS_STATUS) {
        return AUTOCORE_ERR_INVALID_ID;
    }
    if (frame->dlc != AUTOCORE_CAN_MAX_DLC) {
        return AUTOCORE_ERR_INVALID_LEN;
    }

    const autocore_status_t e2e = verify_e2e_optional(frame, rx_e2e, out_e2e);
    if (e2e != AUTOCORE_OK) {
        return e2e;
    }

    autocore_msg_brake_abs_status_t tmp;
    tmp.brake_pressure_x10 = read_u16_le(&frame->data[0]);
    tmp.vehicle_ref_speed_x100 = read_u16_le(&frame->data[2]);
    tmp.wheel_lock_mask = (uint8_t)(frame->data[4] & 0x0FU);
    tmp.sensor_fault_mask = (uint8_t)((frame->data[4] >> 4U) & 0x0FU);
    tmp.abs_active = ((frame->data[5] & 0x01U) != 0U);
    tmp.abs_warning_lamp = ((frame->data[5] & 0x02U) != 0U);

    if (!valid_u16_or_sna(tmp.brake_pressure_x10, AUTOCORE_BRAKE_BAR_MAX_RAW) ||
        !valid_u16_or_sna(tmp.vehicle_ref_speed_x100, AUTOCORE_SPEED_X100_MAX_RAW) ||
        ((frame->data[5] & 0xFCU) != 0U)) {
        return AUTOCORE_ERR_OUT_OF_RANGE;
    }

    *out_msg = tmp;
    return AUTOCORE_OK;
}

autocore_status_t autocore_encode_wheel_speeds(const autocore_msg_wheel_speeds_t *msg,
                                               autocore_e2e_tx_t *tx_e2e,
                                               autocore_can_frame_t *out_frame) {
    if ((msg == NULL) || (tx_e2e == NULL) || (out_frame == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (!valid_u12_or_sna(msg->fl_x10, AUTOCORE_WHEEL_X10_MAX_RAW) ||
        !valid_u12_or_sna(msg->fr_x10, AUTOCORE_WHEEL_X10_MAX_RAW) ||
        !valid_u12_or_sna(msg->rl_x10, AUTOCORE_WHEEL_X10_MAX_RAW) ||
        !valid_u12_or_sna(msg->rr_x10, AUTOCORE_WHEEL_X10_MAX_RAW)) {
        return AUTOCORE_ERR_OUT_OF_RANGE;
    }

    memset(out_frame, 0, sizeof(*out_frame));
    out_frame->can_id = AUTOCORE_ID_WHEEL_SPEEDS;
    out_frame->dlc = AUTOCORE_CAN_MAX_DLC;
    pack_u12_pair(&out_frame->data[0], msg->fl_x10, msg->fr_x10);
    pack_u12_pair(&out_frame->data[3], msg->rl_x10, msg->rr_x10);
    return autocore_e2e_tx_protect(tx_e2e, out_frame);
}

autocore_status_t autocore_decode_wheel_speeds(const autocore_can_frame_t *frame,
                                               autocore_e2e_rx_t *rx_e2e,
                                               autocore_e2e_status_t *out_e2e,
                                               autocore_msg_wheel_speeds_t *out_msg) {
    if ((frame == NULL) || (out_msg == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (frame->can_id != AUTOCORE_ID_WHEEL_SPEEDS) {
        return AUTOCORE_ERR_INVALID_ID;
    }
    if (frame->dlc != AUTOCORE_CAN_MAX_DLC) {
        return AUTOCORE_ERR_INVALID_LEN;
    }

    const autocore_status_t e2e = verify_e2e_optional(frame, rx_e2e, out_e2e);
    if (e2e != AUTOCORE_OK) {
        return e2e;
    }

    autocore_msg_wheel_speeds_t tmp;
    unpack_u12_pair(&frame->data[0], &tmp.fl_x10, &tmp.fr_x10);
    unpack_u12_pair(&frame->data[3], &tmp.rl_x10, &tmp.rr_x10);

    if (!valid_u12_or_sna(tmp.fl_x10, AUTOCORE_WHEEL_X10_MAX_RAW) ||
        !valid_u12_or_sna(tmp.fr_x10, AUTOCORE_WHEEL_X10_MAX_RAW) ||
        !valid_u12_or_sna(tmp.rl_x10, AUTOCORE_WHEEL_X10_MAX_RAW) ||
        !valid_u12_or_sna(tmp.rr_x10, AUTOCORE_WHEEL_X10_MAX_RAW)) {
        return AUTOCORE_ERR_OUT_OF_RANGE;
    }

    *out_msg = tmp;
    return AUTOCORE_OK;
}

autocore_status_t autocore_encode_engine_status(const autocore_msg_engine_status_t *msg,
                                                autocore_e2e_tx_t *tx_e2e,
                                                autocore_can_frame_t *out_frame) {
    if ((msg == NULL) || (tx_e2e == NULL) || (out_frame == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (!valid_u16_or_sna(msg->rpm_x4, AUTOCORE_ENGINE_RPM_MAX_RAW) ||
        !valid_u8_or_sna(msg->throttle_x2, AUTOCORE_PCT_MAX_RAW) ||
        !valid_u8_or_sna(msg->load_x2, AUTOCORE_PCT_MAX_RAW) ||
        (msg->engine_state > 7U) || ((msg->fault_flags & 0xF0U) != 0U)) {
        return AUTOCORE_ERR_OUT_OF_RANGE;
    }

    memset(out_frame, 0, sizeof(*out_frame));
    out_frame->can_id = AUTOCORE_ID_ENGINE_STATUS;
    out_frame->dlc = AUTOCORE_CAN_MAX_DLC;
    write_u16_le(&out_frame->data[0], msg->rpm_x4);
    out_frame->data[2] = msg->throttle_x2;
    out_frame->data[3] = msg->load_x2;
    out_frame->data[4] = msg->engine_state;
    out_frame->data[5] = msg->fault_flags;
    return autocore_e2e_tx_protect(tx_e2e, out_frame);
}

autocore_status_t autocore_decode_engine_status(const autocore_can_frame_t *frame,
                                                autocore_e2e_rx_t *rx_e2e,
                                                autocore_e2e_status_t *out_e2e,
                                                autocore_msg_engine_status_t *out_msg) {
    if ((frame == NULL) || (out_msg == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (frame->can_id != AUTOCORE_ID_ENGINE_STATUS) {
        return AUTOCORE_ERR_INVALID_ID;
    }
    if (frame->dlc != AUTOCORE_CAN_MAX_DLC) {
        return AUTOCORE_ERR_INVALID_LEN;
    }

    const autocore_status_t e2e = verify_e2e_optional(frame, rx_e2e, out_e2e);
    if (e2e != AUTOCORE_OK) {
        return e2e;
    }

    autocore_msg_engine_status_t tmp;
    tmp.rpm_x4 = read_u16_le(&frame->data[0]);
    tmp.throttle_x2 = frame->data[2];
    tmp.load_x2 = frame->data[3];
    tmp.engine_state = frame->data[4];
    tmp.fault_flags = frame->data[5];

    if (!valid_u16_or_sna(tmp.rpm_x4, AUTOCORE_ENGINE_RPM_MAX_RAW) ||
        !valid_u8_or_sna(tmp.throttle_x2, AUTOCORE_PCT_MAX_RAW) ||
        !valid_u8_or_sna(tmp.load_x2, AUTOCORE_PCT_MAX_RAW) ||
        (tmp.engine_state > 7U) || ((tmp.fault_flags & 0xF0U) != 0U)) {
        return AUTOCORE_ERR_OUT_OF_RANGE;
    }

    *out_msg = tmp;
    return AUTOCORE_OK;
}

autocore_status_t autocore_encode_engine_thermal(const autocore_msg_engine_thermal_t *msg,
                                                 autocore_e2e_tx_t *tx_e2e,
                                                 autocore_can_frame_t *out_frame) {
    if ((msg == NULL) || (tx_e2e == NULL) || (out_frame == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (!valid_u8_or_sna(msg->coolant_temp_raw, AUTOCORE_TEMP_RAW_MAX) ||
        !valid_u8_or_sna(msg->oil_temp_raw, AUTOCORE_TEMP_RAW_MAX) ||
        !valid_u16_or_sna(msg->fuel_rate_x100, AUTOCORE_FUEL_RATE_MAX_RAW)) {
        return AUTOCORE_ERR_OUT_OF_RANGE;
    }

    memset(out_frame, 0, sizeof(*out_frame));
    out_frame->can_id = AUTOCORE_ID_ENGINE_THERMAL;
    out_frame->dlc = AUTOCORE_CAN_MAX_DLC;
    out_frame->data[0] = msg->coolant_temp_raw;
    out_frame->data[1] = msg->oil_temp_raw;
    write_u16_le(&out_frame->data[2], msg->fuel_rate_x100);
    return autocore_e2e_tx_protect(tx_e2e, out_frame);
}

autocore_status_t autocore_decode_engine_thermal(const autocore_can_frame_t *frame,
                                                 autocore_e2e_rx_t *rx_e2e,
                                                 autocore_e2e_status_t *out_e2e,
                                                 autocore_msg_engine_thermal_t *out_msg) {
    if ((frame == NULL) || (out_msg == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (frame->can_id != AUTOCORE_ID_ENGINE_THERMAL) {
        return AUTOCORE_ERR_INVALID_ID;
    }
    if (frame->dlc != AUTOCORE_CAN_MAX_DLC) {
        return AUTOCORE_ERR_INVALID_LEN;
    }

    const autocore_status_t e2e = verify_e2e_optional(frame, rx_e2e, out_e2e);
    if (e2e != AUTOCORE_OK) {
        return e2e;
    }

    autocore_msg_engine_thermal_t tmp;
    tmp.coolant_temp_raw = frame->data[0];
    tmp.oil_temp_raw = frame->data[1];
    tmp.fuel_rate_x100 = read_u16_le(&frame->data[2]);

    if (!valid_u8_or_sna(tmp.coolant_temp_raw, AUTOCORE_TEMP_RAW_MAX) ||
        !valid_u8_or_sna(tmp.oil_temp_raw, AUTOCORE_TEMP_RAW_MAX) ||
        !valid_u16_or_sna(tmp.fuel_rate_x100, AUTOCORE_FUEL_RATE_MAX_RAW)) {
        return AUTOCORE_ERR_OUT_OF_RANGE;
    }

    *out_msg = tmp;
    return AUTOCORE_OK;
}

autocore_status_t autocore_encode_tcu_status(const autocore_msg_tcu_status_t *msg,
                                             autocore_e2e_tx_t *tx_e2e,
                                             autocore_can_frame_t *out_frame) {
    if ((msg == NULL) || (tx_e2e == NULL) || (out_frame == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (!is_valid_gear(msg->actual_gear) ||
        !is_valid_gear(msg->target_gear) ||
        (msg->shift_mode > (uint8_t)AUTOCORE_SHIFT_MODE_LIMP_HOME) ||
        !valid_u16_or_sna(msg->output_shaft_speed_x2, AUTOCORE_SHAFT_RPM_MAX_RAW)) {
        return AUTOCORE_ERR_OUT_OF_RANGE;
    }

    memset(out_frame, 0, sizeof(*out_frame));
    out_frame->can_id = AUTOCORE_ID_TCU_STATUS;
    out_frame->dlc = AUTOCORE_CAN_MAX_DLC;
    out_frame->data[0] = msg->actual_gear;
    out_frame->data[1] = msg->target_gear;
    out_frame->data[2] = msg->shift_mode;
    out_frame->data[3] = (uint8_t)((msg->shift_in_progress ? 0x01U : 0x00U) |
                                   (msg->tcu_degraded ? 0x02U : 0x00U) |
                                   (msg->shift_rejected ? 0x04U : 0x00U));
    write_u16_le(&out_frame->data[4], msg->output_shaft_speed_x2);
    return autocore_e2e_tx_protect(tx_e2e, out_frame);
}

autocore_status_t autocore_decode_tcu_status(const autocore_can_frame_t *frame,
                                             autocore_e2e_rx_t *rx_e2e,
                                             autocore_e2e_status_t *out_e2e,
                                             autocore_msg_tcu_status_t *out_msg) {
    if ((frame == NULL) || (out_msg == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (frame->can_id != AUTOCORE_ID_TCU_STATUS) {
        return AUTOCORE_ERR_INVALID_ID;
    }
    if (frame->dlc != AUTOCORE_CAN_MAX_DLC) {
        return AUTOCORE_ERR_INVALID_LEN;
    }

    const autocore_status_t e2e = verify_e2e_optional(frame, rx_e2e, out_e2e);
    if (e2e != AUTOCORE_OK) {
        return e2e;
    }

    autocore_msg_tcu_status_t tmp;
    tmp.actual_gear = frame->data[0];
    tmp.target_gear = frame->data[1];
    tmp.shift_mode = frame->data[2];
    tmp.shift_in_progress = ((frame->data[3] & 0x01U) != 0U);
    tmp.tcu_degraded = ((frame->data[3] & 0x02U) != 0U);
    tmp.shift_rejected = ((frame->data[3] & 0x04U) != 0U);
    tmp.output_shaft_speed_x2 = read_u16_le(&frame->data[4]);

    if (!is_valid_gear(tmp.actual_gear) ||
        !is_valid_gear(tmp.target_gear) ||
        (tmp.shift_mode > (uint8_t)AUTOCORE_SHIFT_MODE_LIMP_HOME) ||
        ((frame->data[3] & 0xF8U) != 0U) ||
        !valid_u16_or_sna(tmp.output_shaft_speed_x2, AUTOCORE_SHAFT_RPM_MAX_RAW)) {
        return AUTOCORE_ERR_OUT_OF_RANGE;
    }

    *out_msg = tmp;
    return AUTOCORE_OK;
}

autocore_status_t autocore_encode_dashboard_status(const autocore_msg_dashboard_status_t *msg,
                                                   autocore_e2e_tx_t *tx_e2e,
                                                   autocore_can_frame_t *out_frame) {
    if ((msg == NULL) || (tx_e2e == NULL) || (out_frame == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (((msg->warning_lamp_mask & 0xC0U) != 0U) ||
        ((msg->comm_timeout_mask & 0xF0U) != 0U) ||
        !valid_u16_or_sna(msg->displayed_speed_x100, AUTOCORE_SPEED_X100_MAX_RAW)) {
        return AUTOCORE_ERR_OUT_OF_RANGE;
    }

    memset(out_frame, 0, sizeof(*out_frame));
    out_frame->can_id = AUTOCORE_ID_DASHBOARD_STATUS;
    out_frame->dlc = AUTOCORE_CAN_MAX_DLC;
    out_frame->data[0] = msg->warning_lamp_mask;
    out_frame->data[1] = msg->comm_timeout_mask;
    write_u16_le(&out_frame->data[2], msg->active_dtc_count);
    write_u16_le(&out_frame->data[4], msg->displayed_speed_x100);
    return autocore_e2e_tx_protect(tx_e2e, out_frame);
}

autocore_status_t autocore_decode_dashboard_status(const autocore_can_frame_t *frame,
                                                   autocore_e2e_rx_t *rx_e2e,
                                                   autocore_e2e_status_t *out_e2e,
                                                   autocore_msg_dashboard_status_t *out_msg) {
    if ((frame == NULL) || (out_msg == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (frame->can_id != AUTOCORE_ID_DASHBOARD_STATUS) {
        return AUTOCORE_ERR_INVALID_ID;
    }
    if (frame->dlc != AUTOCORE_CAN_MAX_DLC) {
        return AUTOCORE_ERR_INVALID_LEN;
    }

    const autocore_status_t e2e = verify_e2e_optional(frame, rx_e2e, out_e2e);
    if (e2e != AUTOCORE_OK) {
        return e2e;
    }

    autocore_msg_dashboard_status_t tmp;
    tmp.warning_lamp_mask = frame->data[0];
    tmp.comm_timeout_mask = frame->data[1];
    tmp.active_dtc_count = read_u16_le(&frame->data[2]);
    tmp.displayed_speed_x100 = read_u16_le(&frame->data[4]);

    if (((tmp.warning_lamp_mask & 0xC0U) != 0U) ||
        ((tmp.comm_timeout_mask & 0xF0U) != 0U) ||
        !valid_u16_or_sna(tmp.displayed_speed_x100, AUTOCORE_SPEED_X100_MAX_RAW)) {
        return AUTOCORE_ERR_OUT_OF_RANGE;
    }

    *out_msg = tmp;
    return AUTOCORE_OK;
}

autocore_status_t autocore_encode_heartbeat(uint16_t can_id,
                                            const autocore_msg_heartbeat_t *msg,
                                            autocore_e2e_tx_t *tx_e2e,
                                            autocore_can_frame_t *out_frame) {
    if ((msg == NULL) || (tx_e2e == NULL) || (out_frame == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if ((can_id < AUTOCORE_ID_HB_BASE) || (can_id > AUTOCORE_ID_HB_MAX)) {
        return AUTOCORE_ERR_INVALID_ID;
    }
    if ((msg->health_state > AUTOCORE_HEALTH_OFFLINE) || (msg->reset_reason > 3U)) {
        return AUTOCORE_ERR_OUT_OF_RANGE;
    }

    memset(out_frame, 0, sizeof(*out_frame));
    out_frame->can_id = can_id;
    out_frame->dlc = AUTOCORE_CAN_MAX_DLC;
    out_frame->data[0] = (uint8_t)msg->health_state;
    out_frame->data[1] = msg->active_dtc_count;
    write_u16_le(&out_frame->data[2], msg->uptime_s);
    out_frame->data[4] = msg->rx_err_count;
    out_frame->data[5] = msg->tx_drop_count;
    out_frame->data[6] = (uint8_t)((msg->reset_reason & 0x0FU) << 4U);
    return autocore_e2e_tx_protect(tx_e2e, out_frame);
}

autocore_status_t autocore_decode_heartbeat(const autocore_can_frame_t *frame,
                                            autocore_e2e_rx_t *rx_e2e,
                                            autocore_e2e_status_t *out_e2e,
                                            autocore_msg_heartbeat_t *out_msg) {
    if ((frame == NULL) || (out_msg == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if ((frame->can_id < AUTOCORE_ID_HB_BASE) || (frame->can_id > AUTOCORE_ID_HB_MAX)) {
        return AUTOCORE_ERR_INVALID_ID;
    }
    if (frame->dlc != AUTOCORE_CAN_MAX_DLC) {
        return AUTOCORE_ERR_INVALID_LEN;
    }

    const autocore_status_t e2e = verify_e2e_optional(frame, rx_e2e, out_e2e);
    if (e2e != AUTOCORE_OK) {
        return e2e;
    }

    const uint8_t state = frame->data[0];
    const uint8_t reason = (uint8_t)((frame->data[6] >> 4U) & 0x0FU);
    if ((state > AUTOCORE_HEALTH_OFFLINE) || (reason > 3U)) {
        return AUTOCORE_ERR_OUT_OF_RANGE;
    }

    out_msg->health_state = (autocore_health_t)state;
    out_msg->active_dtc_count = frame->data[1];
    out_msg->uptime_s = read_u16_le(&frame->data[2]);
    out_msg->rx_err_count = frame->data[4];
    out_msg->tx_drop_count = frame->data[5];
    out_msg->reset_reason = reason;
    return AUTOCORE_OK;
}

autocore_status_t autocore_encode_security_summary(const autocore_msg_security_summary_t *msg,
                                                   autocore_e2e_tx_t *tx_e2e,
                                                   autocore_can_frame_t *out_frame) {
    if ((msg == NULL) || (tx_e2e == NULL) || (out_frame == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if ((msg->max_severity > AUTOCORE_SEC_SEV_CRITICAL) ||
        (msg->category > AUTOCORE_SEC_CAT_UNAUTH_ID) ||
        (msg->bus_id > (uint8_t)AUTOCORE_BUS_COUNT) ||
        (msg->offending_can_id > AUTOCORE_CAN_MAX_STD_ID)) {
        return AUTOCORE_ERR_OUT_OF_RANGE;
    }

    memset(out_frame, 0, sizeof(*out_frame));
    out_frame->can_id = AUTOCORE_ID_SECURITY_SUMMARY;
    out_frame->dlc = AUTOCORE_CAN_MAX_DLC;
    out_frame->data[0] = (uint8_t)msg->max_severity;
    out_frame->data[1] = (uint8_t)msg->category;
    out_frame->data[2] = msg->bus_id;
    write_u16_le(&out_frame->data[3], msg->offending_can_id);
    out_frame->data[5] = msg->active_incidents;
    out_frame->data[6] = msg->confirmed_attack ? 0x10U : 0x00U;
    return autocore_e2e_tx_protect(tx_e2e, out_frame);
}

autocore_status_t autocore_decode_security_summary(const autocore_can_frame_t *frame,
                                                   autocore_e2e_rx_t *rx_e2e,
                                                   autocore_e2e_status_t *out_e2e,
                                                   autocore_msg_security_summary_t *out_msg) {
    if ((frame == NULL) || (out_msg == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (frame->can_id != AUTOCORE_ID_SECURITY_SUMMARY) {
        return AUTOCORE_ERR_INVALID_ID;
    }
    if (frame->dlc != AUTOCORE_CAN_MAX_DLC) {
        return AUTOCORE_ERR_INVALID_LEN;
    }

    const autocore_status_t e2e = verify_e2e_optional(frame, rx_e2e, out_e2e);
    if (e2e != AUTOCORE_OK) {
        return e2e;
    }

    const uint8_t sev = frame->data[0];
    const uint8_t cat = frame->data[1];
    const uint8_t bus = frame->data[2];
    const uint16_t off_id = read_u16_le(&frame->data[3]);
    const uint8_t flag = (uint8_t)((frame->data[6] >> 4U) & 0x0FU);

    if ((sev > (uint8_t)AUTOCORE_SEC_SEV_CRITICAL) ||
        (cat > (uint8_t)AUTOCORE_SEC_CAT_UNAUTH_ID) ||
        (bus > (uint8_t)AUTOCORE_BUS_COUNT) ||
        (off_id > AUTOCORE_CAN_MAX_STD_ID) ||
        (flag > 1U)) {
        return AUTOCORE_ERR_OUT_OF_RANGE;
    }

    out_msg->max_severity = (autocore_sec_severity_t)sev;
    out_msg->category = (autocore_sec_category_t)cat;
    out_msg->bus_id = bus;
    out_msg->offending_can_id = off_id;
    out_msg->active_incidents = frame->data[5];
    out_msg->confirmed_attack = (flag == 1U);
    return AUTOCORE_OK;
}

autocore_status_t autocore_encode_uds_sf(uint16_t can_id,
                                         const autocore_uds_sf_t *msg,
                                         autocore_can_frame_t *out_frame) {
    if ((msg == NULL) || (out_frame == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (!is_valid_uds_id(can_id)) {
        return AUTOCORE_ERR_INVALID_ID;
    }
    if ((msg->len == 0U) || (msg->len > AUTOCORE_UDS_MAX_SF_LEN)) {
        return AUTOCORE_ERR_INVALID_LEN;
    }

    out_frame->can_id = can_id;
    out_frame->dlc = AUTOCORE_CAN_MAX_DLC;
    out_frame->timestamp_us = 0U;
    out_frame->data[0] = msg->len;
    memset(&out_frame->data[1], AUTOCORE_UDS_PAD_BYTE, AUTOCORE_UDS_MAX_SF_LEN);
    memcpy(&out_frame->data[1], msg->payload, msg->len);
    return AUTOCORE_OK;
}

autocore_status_t autocore_decode_uds_sf(const autocore_can_frame_t *frame,
                                         autocore_uds_sf_t *out_msg) {
    if ((frame == NULL) || (out_msg == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (!is_valid_uds_id(frame->can_id)) {
        return AUTOCORE_ERR_INVALID_ID;
    }
    if (frame->dlc != AUTOCORE_CAN_MAX_DLC) {
        return AUTOCORE_ERR_INVALID_LEN;
    }

    const uint8_t pci_type = (uint8_t)((frame->data[0] >> 4U) & 0x0FU);
    const uint8_t sf_len = (uint8_t)(frame->data[0] & 0x0FU);
    if (pci_type != 0U) {
        return AUTOCORE_ERR_NOT_SUPPORTED; /* Multi-frame ISO-TP deferred */
    }
    if ((sf_len == 0U) || (sf_len > AUTOCORE_UDS_MAX_SF_LEN)) {
        return AUTOCORE_ERR_INVALID_LEN;
    }

    memset(out_msg, 0, sizeof(*out_msg));
    out_msg->len = sf_len;
    memcpy(out_msg->payload, &frame->data[1], sf_len);
    return AUTOCORE_OK;
}
