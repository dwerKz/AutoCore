#include "autocore_ecu_common.h"

#include <string.h>

void autocore_dtc_init(autocore_dtc_table_t *tbl) {
    if (tbl != NULL) {
        memset(tbl, 0, sizeof(*tbl));
    }
}

void autocore_dtc_set(autocore_dtc_table_t *tbl, uint16_t code, bool confirmed) {
    if (tbl == NULL) {
        return;
    }
    const uint8_t flags = confirmed
                              ? AUTOCORE_DTC_STATUS_ACTIVE_MASK
                              : AUTOCORE_DTC_STATUS_FAILED;
    for (size_t i = 0U; i < AUTOCORE_MAX_DTCS; ++i) {
        if (tbl->entries[i].used && (tbl->entries[i].code == code)) {
            tbl->entries[i].status = (uint8_t)(tbl->entries[i].status | flags);
            return;
        }
    }
    for (size_t i = 0U; i < AUTOCORE_MAX_DTCS; ++i) {
        if (!tbl->entries[i].used) {
            tbl->entries[i].used = true;
            tbl->entries[i].code = code;
            tbl->entries[i].status = flags;
            return;
        }
    }
}

void autocore_dtc_clear_code(autocore_dtc_table_t *tbl, uint16_t code) {
    if (tbl == NULL) {
        return;
    }
    for (size_t i = 0U; i < AUTOCORE_MAX_DTCS; ++i) {
        if (tbl->entries[i].used && (tbl->entries[i].code == code)) {
            tbl->entries[i].used = false;
            tbl->entries[i].code = 0U;
            tbl->entries[i].status = 0U;
            return;
        }
    }
}

void autocore_dtc_clear_all(autocore_dtc_table_t *tbl) {
    if (tbl != NULL) {
        memset(tbl, 0, sizeof(*tbl));
    }
}

uint8_t autocore_dtc_count(const autocore_dtc_table_t *tbl, uint8_t mask) {
    if (tbl == NULL) {
        return 0U;
    }
    uint8_t count = 0U;
    for (size_t i = 0U; i < AUTOCORE_MAX_DTCS; ++i) {
        if (tbl->entries[i].used && ((tbl->entries[i].status & mask) != 0U)) {
            count++;
        }
    }
    return count;
}

bool autocore_dtc_is_active(const autocore_dtc_table_t *tbl, uint16_t code) {
    if (tbl == NULL) {
        return false;
    }
    for (size_t i = 0U; i < AUTOCORE_MAX_DTCS; ++i) {
        if (tbl->entries[i].used && (tbl->entries[i].code == code)) {
            return true;
        }
    }
    return false;
}

void autocore_periodic_init(autocore_periodic_t *p, autocore_time_us_t period_us) {
    if (p != NULL) {
        p->period_us = period_us;
        p->last_tx_us = 0U;
        p->initialized = false;
    }
}

void autocore_periodic_reset(autocore_periodic_t *p) {
    if (p != NULL) {
        p->last_tx_us = 0U;
        p->initialized = false;
    }
}

bool autocore_periodic_due(autocore_periodic_t *p, autocore_time_us_t now_us) {
    if (p == NULL) {
        return false;
    }
    if (!p->initialized) {
        p->initialized = true;
        p->last_tx_us = now_us;
        return true;
    }
    if ((now_us >= p->last_tx_us) && ((now_us - p->last_tx_us) >= p->period_us)) {
        p->last_tx_us = now_us;
        return true;
    }
    return false;
}

void autocore_comm_mon_init(autocore_comm_mon_t *m, autocore_time_us_t timeout_us) {
    if (m != NULL) {
        m->timeout_us = timeout_us;
        m->last_rx_us = 0U;
        m->ever_seen = false;
        m->timed_out = false;
    }
}

void autocore_comm_mon_reset(autocore_comm_mon_t *m) {
    if (m != NULL) {
        m->last_rx_us = 0U;
        m->ever_seen = false;
        m->timed_out = false;
    }
}

void autocore_comm_mon_on_rx(autocore_comm_mon_t *m, autocore_time_us_t now_us) {
    if (m != NULL) {
        m->last_rx_us = now_us;
        m->ever_seen = true;
        m->timed_out = false;
    }
}

bool autocore_comm_mon_update(autocore_comm_mon_t *m,
                              autocore_time_us_t now_us,
                              bool armed) {
    if (m == NULL) {
        return false;
    }
    if (!armed) {
        return m->timed_out;
    }
    if (m->ever_seen) {
        if ((now_us >= m->last_rx_us) && ((now_us - m->last_rx_us) > m->timeout_us)) {
            m->timed_out = true;
        }
    } else if (now_us > m->timeout_us) {
        m->timed_out = true;
    }
    return m->timed_out;
}

static void build_neg_resp(uint16_t resp_id,
                           uint8_t sid,
                           uint8_t nrc,
                           autocore_uds_result_t *out_res) {
    autocore_uds_sf_t resp;
    memset(&resp, 0, sizeof(resp));
    resp.len = 3U;
    resp.payload[0] = AUTOCORE_UDS_SID_NEG_RESP;
    resp.payload[1] = sid;
    resp.payload[2] = nrc;
    if (autocore_encode_uds_sf(resp_id, &resp, &out_res->resp_frame) == AUTOCORE_OK) {
        out_res->has_response = true;
    }
}

autocore_status_t autocore_uds_handle_request(const autocore_can_frame_t *req_frame,
                                              uint16_t expected_phys_req_id,
                                              uint16_t resp_id,
                                              bool allow_functional,
                                              autocore_dtc_table_t *dtc_tbl,
                                              autocore_uds_result_t *out_res) {
    if ((req_frame == NULL) || (dtc_tbl == NULL) || (out_res == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    memset(out_res, 0, sizeof(*out_res));

    const bool is_phys = (req_frame->can_id == expected_phys_req_id);
    const bool is_func = allow_functional && (req_frame->can_id == AUTOCORE_ID_UDS_FUNC_REQ);
    if ((!is_phys) && (!is_func)) {
        return AUTOCORE_ERR_INVALID_ID;
    }

    autocore_uds_sf_t req;
    const autocore_status_t dec = autocore_decode_uds_sf(req_frame, &req);
    if (dec != AUTOCORE_OK) {
        return dec;
    }

    const uint8_t sid = req.payload[0];
    autocore_uds_sf_t resp;
    memset(&resp, 0, sizeof(resp));

    if (sid == AUTOCORE_UDS_SID_ECU_RESET) {
        if (req.len != 2U) {
            build_neg_resp(resp_id, sid, AUTOCORE_UDS_NRC_INCORRECT_LEN, out_res);
            return AUTOCORE_OK;
        }
        const uint8_t sub = req.payload[1];
        if ((sub != 0x01U) && (sub != 0x03U)) {
            build_neg_resp(resp_id, sid, AUTOCORE_UDS_NRC_SUBFUNC_NOT_SUPPORTED, out_res);
            return AUTOCORE_OK;
        }
        resp.len = 2U;
        resp.payload[0] = (uint8_t)(sid + 0x40U);
        resp.payload[1] = sub;
        out_res->reset_subfunc = sub;
        if (autocore_encode_uds_sf(resp_id, &resp, &out_res->resp_frame) == AUTOCORE_OK) {
            out_res->has_response = true;
        }
        return AUTOCORE_OK;
    }

    if (sid == AUTOCORE_UDS_SID_CLEAR_DTC) {
        if ((req.len != 4U) || (req.payload[1] != 0xFFU) ||
            (req.payload[2] != 0xFFU) || (req.payload[3] != 0xFFU)) {
            build_neg_resp(resp_id, sid, AUTOCORE_UDS_NRC_INCORRECT_LEN, out_res);
            return AUTOCORE_OK;
        }
        autocore_dtc_clear_all(dtc_tbl);
        resp.len = 1U;
        resp.payload[0] = (uint8_t)(sid + 0x40U);
        if (autocore_encode_uds_sf(resp_id, &resp, &out_res->resp_frame) == AUTOCORE_OK) {
            out_res->has_response = true;
        }
        return AUTOCORE_OK;
    }

    if (sid == AUTOCORE_UDS_SID_READ_DTC) {
        if (req.len != 3U) {
            build_neg_resp(resp_id, sid, AUTOCORE_UDS_NRC_INCORRECT_LEN, out_res);
            return AUTOCORE_OK;
        }
        if (req.payload[1] != 0x02U) {
            build_neg_resp(resp_id, sid, AUTOCORE_UDS_NRC_SUBFUNC_NOT_SUPPORTED, out_res);
            return AUTOCORE_OK;
        }
        const uint8_t mask = req.payload[2];
        const uint8_t avail = autocore_dtc_count(dtc_tbl, mask);
        resp.len = 6U;
        resp.payload[0] = (uint8_t)(sid + 0x40U);
        resp.payload[1] = 0x02U;
        resp.payload[2] = avail;
        resp.payload[3] = 0x00U;
        resp.payload[4] = 0x00U;
        resp.payload[5] = 0x00U;
        for (size_t i = 0U; i < AUTOCORE_MAX_DTCS; ++i) {
            if (dtc_tbl->entries[i].used && ((dtc_tbl->entries[i].status & mask) != 0U)) {
                resp.payload[3] = (uint8_t)((dtc_tbl->entries[i].code >> 8U) & 0xFFU);
                resp.payload[4] = (uint8_t)(dtc_tbl->entries[i].code & 0xFFU);
                resp.payload[5] = dtc_tbl->entries[i].status;
                break;
            }
        }
        if (autocore_encode_uds_sf(resp_id, &resp, &out_res->resp_frame) == AUTOCORE_OK) {
            out_res->has_response = true;
        }
        return AUTOCORE_OK;
    }

    build_neg_resp(resp_id, sid, AUTOCORE_UDS_NRC_SERVICE_NOT_SUPPORTED, out_res);
    return AUTOCORE_OK;
}
