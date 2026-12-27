#include "ecu_security.h"

#include <stdio.h>
#include <string.h>

typedef enum {
    ID_ROLE_FORBIDDEN = 0,
    ID_ROLE_NATIVE    = 1,
    ID_ROLE_FORWARDED = 2,
    ID_ROLE_LOCAL_BOTH= 3,
    ID_ROLE_DIAG      = 4
} id_bus_role_t;

typedef struct {
    uint16_t           can_id;
    uint8_t            native_bus; /* 0=PT, 1=CH, 2=BOTH */
    uint32_t           nominal_period_ms;
    uint32_t           min_interval_us;
    uint32_t           max_win_200ms;
    uint32_t           timeout_ms;
    bool               has_e2e;
    bool               check_comm;
} sec_policy_t;

static const sec_policy_t SEC_POLICIES[] = {
    { 0x080U, 1U, 20U,   6000ULL,  18U, 120U,  true,  true  },
    { 0x084U, 1U, 20U,   6000ULL,  18U, 120U,  true,  true  },
    { 0x100U, 0U, 50U,   18000ULL, 9U,  250U,  true,  true  },
    { 0x104U, 0U, 500U,  180000ULL,3U,  1800U, true,  true  },
    { 0x200U, 0U, 50U,   18000ULL, 9U,  250U,  true,  true  },
    { 0x400U, 1U, 200U,  60000ULL, 4U,  800U,  true,  true  },
    { 0x410U, 0U, 250U,  80000ULL, 4U,  900U,  true,  true  },
    { 0x411U, 0U, 250U,  80000ULL, 4U,  900U,  true,  true  },
    { 0x412U, 1U, 250U,  80000ULL, 4U,  900U,  true,  true  },
    { 0x413U, 1U, 250U,  80000ULL, 4U,  900U,  true,  true  },
    { 0x414U, 2U, 250U,  80000ULL, 4U,  900U,  true,  true  },
    { 0x415U, 1U, 250U,  80000ULL, 4U,  900U,  true,  false },
    { 0x500U, 1U, 1000U, 50000ULL, 6U,  3500U, true,  false },
};

static const size_t SEC_POLICY_COUNT = sizeof(SEC_POLICIES) / sizeof(SEC_POLICIES[0]);

static const sec_policy_t *find_policy(uint16_t can_id) {
    for (size_t i = 0U; i < SEC_POLICY_COUNT; ++i) {
        if (SEC_POLICIES[i].can_id == can_id) {
            return &SEC_POLICIES[i];
        }
    }
    return NULL;
}

static id_bus_role_t classify_id(uint16_t can_id, uint8_t bus_id) {
    if ((can_id == AUTOCORE_ID_UDS_FUNC_REQ) ||
        ((can_id >= AUTOCORE_ID_UDS_REQ_BASE) && (can_id <= AUTOCORE_ID_UDS_REQ_MAX)) ||
        ((can_id >= AUTOCORE_ID_UDS_RESP_BASE) && (can_id <= AUTOCORE_ID_UDS_RESP_MAX))) {
        /* Local-only UDS IDs for ABS/DASH/GW/SEC should not appear on Powertrain */
        if (bus_id == (uint8_t)AUTOCORE_BUS_POWERTRAIN) {
            if ((can_id == 0x7E2U) || (can_id == 0x7E3U) || (can_id == 0x7E4U) ||
                (can_id == 0x7E5U) || (can_id == 0x7EAU) || (can_id == 0x7EBU) ||
                (can_id == 0x7ECU) || (can_id == 0x7EDU)) {
                return ID_ROLE_FORBIDDEN;
            }
        }
        return ID_ROLE_DIAG;
    }

    const sec_policy_t *pol = find_policy(can_id);
    if (pol == NULL) {
        return ID_ROLE_FORBIDDEN;
    }
    if (pol->native_bus == 2U) {
        return ID_ROLE_LOCAL_BOTH;
    }
    if (pol->native_bus == bus_id) {
        return ID_ROLE_NATIVE;
    }
    /* Local-only Chassis messages may never appear on Powertrain. */
    if ((can_id == 0x400U) || (can_id == 0x413U) || (can_id == 0x415U) || (can_id == 0x500U)) {
        return ID_ROLE_FORBIDDEN;
    }
    return ID_ROLE_FORWARDED;
}

static void record_event(ecu_security_t *sec,
                         autocore_time_us_t now_us,
                         autocore_sec_severity_t sev,
                         autocore_sec_category_t cat,
                         uint8_t bus_id,
                         uint16_t can_id,
                         uint8_t detail_code,
                         bool confirmed,
                         uint32_t observed,
                         uint32_t expected,
                         const char *msg) {
    autocore_sec_event_t *ev = &sec->events[sec->event_head];
    memset(ev, 0, sizeof(*ev));
    ev->timestamp_us = now_us;
    ev->severity = sev;
    ev->category = cat;
    ev->bus_id = bus_id;
    ev->can_id = can_id;
    ev->detail_code = detail_code;
    ev->confirmed = confirmed;
    ev->observed_value = observed;
    ev->expected_value = expected;
    if (msg != NULL) {
        (void)snprintf(ev->message, sizeof(ev->message), "%s", msg);
    }

    sec->event_head = (sec->event_head + 1U) % ECU_SEC_EVENT_RING_SIZE;
    if (sec->event_count == ECU_SEC_EVENT_RING_SIZE) {
        sec->event_tail = (sec->event_tail + 1U) % ECU_SEC_EVENT_RING_SIZE;
    } else {
        sec->event_count++;
    }

    sec->total_events++;
    if (confirmed) {
        sec->confirmed_attacks++;
        autocore_dtc_set(&sec->dtcs, ECU_SEC_DTC_ATTACK, true);
    }
    if (sev >= sec->max_severity) {
        sec->max_severity = sev;
        sec->last_category = cat;
        sec->last_offending_bus = bus_id;
        sec->last_offending_id = can_id;
        sec->last_confirmed = confirmed;
    }
    if (sev >= AUTOCORE_SEC_SEV_MEDIUM) {
        sec->summary_dirty = true;
    }
}

static void corr_record(ecu_security_t *sec,
                        uint8_t src_bus,
                        const autocore_can_frame_t *f,
                        autocore_time_us_t now_us) {
    ecu_sec_corr_entry_t *e = &sec->corr_ring[sec->corr_head];
    e->used = true;
    e->can_id = f->can_id;
    e->src_bus = src_bus;
    e->dlc = f->dlc;
    memcpy(e->data, f->data, 8U);
    e->seen_us = now_us;
    sec->corr_head = (sec->corr_head + 1U) % ECU_SEC_CORR_RING_SIZE;
}

static bool corr_find_recent(const ecu_security_t *sec,
                             uint8_t expected_src_bus,
                             const autocore_can_frame_t *f,
                             autocore_time_us_t now_us) {
    for (size_t i = 0U; i < ECU_SEC_CORR_RING_SIZE; ++i) {
        const ecu_sec_corr_entry_t *e = &sec->corr_ring[i];
        if ((!e->used) || (e->src_bus != expected_src_bus) ||
            (e->can_id != f->can_id) || (e->dlc != f->dlc)) {
            continue;
        }
        if ((now_us >= e->seen_us) && ((now_us - e->seen_us) <= 250000ULL) &&
            (memcmp(e->data, f->data, f->dlc) == 0)) {
            return true;
        }
    }
    return false;
}

static ecu_sec_id_tracker_t *get_tracker(ecu_security_t *sec,
                                         uint8_t bus_id,
                                         uint16_t can_id) {
    for (size_t i = 0U; i < ECU_SEC_MAX_TRACKED_IDS; ++i) {
        ecu_sec_id_tracker_t *t = &sec->trackers[bus_id][i];
        if (t->used && (t->can_id == can_id)) {
            return t;
        }
    }
    for (size_t i = 0U; i < ECU_SEC_MAX_TRACKED_IDS; ++i) {
        ecu_sec_id_tracker_t *t = &sec->trackers[bus_id][i];
        if (!t->used) {
            memset(t, 0, sizeof(*t));
            t->used = true;
            t->bus_id = bus_id;
            t->can_id = can_id;
            autocore_e2e_rx_init(&t->e2e_rx, AUTOCORE_E2E_MAX_DELTA);
            return t;
        }
    }
    return NULL;
}

static uint16_t read_u16_le(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | (uint16_t)(((uint16_t)p[1]) << 8U));
}

static void check_plausibility(ecu_security_t *sec,
                               uint8_t bus_id,
                               const autocore_can_frame_t *f,
                               autocore_time_us_t now_us) {
    if (f->dlc != AUTOCORE_CAN_MAX_DLC) {
        return;
    }

    if (f->can_id == AUTOCORE_ID_ENGINE_STATUS) {
        const uint16_t rpm_x4 = read_u16_le(&f->data[0]);
        const uint8_t thr_x2 = f->data[2];
        if ((rpm_x4 != AUTOCORE_SNA_U16) && (rpm_x4 > AUTOCORE_ENGINE_RPM_MAX_RAW)) {
            record_event(sec, now_us, AUTOCORE_SEC_SEV_HIGH, AUTOCORE_SEC_CAT_ANOMALY,
                         bus_id, f->can_id, ECU_SEC_DET_SIGNAL_RANGE, true,
                         rpm_x4, AUTOCORE_ENGINE_RPM_MAX_RAW, "Engine RPM out of physical range");
            return;
        }
        if ((thr_x2 != AUTOCORE_SNA_U8) && (thr_x2 > AUTOCORE_PCT_MAX_RAW)) {
            record_event(sec, now_us, AUTOCORE_SEC_SEV_MEDIUM, AUTOCORE_SEC_CAT_ANOMALY,
                         bus_id, f->can_id, ECU_SEC_DET_SIGNAL_RANGE, false,
                         thr_x2, AUTOCORE_PCT_MAX_RAW, "Throttle position > 100%");
            return;
        }
        if ((bus_id == (uint8_t)AUTOCORE_BUS_POWERTRAIN) && (rpm_x4 != AUTOCORE_SNA_U16)) {
            if (sec->has_prev_rpm && (now_us >= sec->prev_rpm_us) &&
                ((now_us - sec->prev_rpm_us) <= 120000ULL)) {
                const uint32_t diff = (rpm_x4 > sec->prev_rpm_x4)
                                          ? (uint32_t)(rpm_x4 - sec->prev_rpm_x4)
                                          : (uint32_t)(sec->prev_rpm_x4 - rpm_x4);
                /* > 1500 rpm step in <= 120 ms is implausible */
                if (diff > 6000U) {
                    record_event(sec, now_us, AUTOCORE_SEC_SEV_MEDIUM, AUTOCORE_SEC_CAT_ANOMALY,
                                 bus_id, f->can_id, ECU_SEC_DET_SIGNAL_JUMP, false,
                                 diff / 4U, 1500U, "Implausible RPM jump detected");
                }
            }
            sec->has_prev_rpm = true;
            sec->prev_rpm_x4 = rpm_x4;
            sec->prev_rpm_us = now_us;
        }
    } else if (f->can_id == AUTOCORE_ID_BRAKE_ABS_STATUS) {
        const uint16_t brake_x10 = read_u16_le(&f->data[0]);
        const uint16_t ref_x100 = read_u16_le(&f->data[2]);
        if ((brake_x10 != AUTOCORE_SNA_U16) && (brake_x10 > AUTOCORE_BRAKE_BAR_MAX_RAW)) {
            record_event(sec, now_us, AUTOCORE_SEC_SEV_HIGH, AUTOCORE_SEC_CAT_ANOMALY,
                         bus_id, f->can_id, ECU_SEC_DET_SIGNAL_RANGE, true,
                         brake_x10, AUTOCORE_BRAKE_BAR_MAX_RAW, "Brake pressure out of range");
            return;
        }
        if ((bus_id == (uint8_t)AUTOCORE_BUS_CHASSIS) && (ref_x100 != AUTOCORE_SNA_U16)) {
            if (sec->has_prev_ref_speed && (now_us >= sec->prev_ref_speed_us) &&
                ((now_us - sec->prev_ref_speed_us) <= 120000ULL)) {
                const uint32_t diff = (ref_x100 > sec->prev_ref_speed_x100)
                                          ? (uint32_t)(ref_x100 - sec->prev_ref_speed_x100)
                                          : (uint32_t)(sec->prev_ref_speed_x100 - ref_x100);
                if (diff > 4500U) { /* > 45 km/h jump in <= 120 ms */
                    record_event(sec, now_us, AUTOCORE_SEC_SEV_HIGH, AUTOCORE_SEC_CAT_ANOMALY,
                                 bus_id, f->can_id, ECU_SEC_DET_SIGNAL_JUMP, false,
                                 diff / 100U, 45U, "Implausible vehicle speed jump");
                }
            }
            sec->has_prev_ref_speed = true;
            sec->prev_ref_speed_x100 = ref_x100;
            sec->prev_ref_speed_us = now_us;
        }
    } else if ((f->can_id == AUTOCORE_ID_WHEEL_SPEEDS) &&
               (bus_id == (uint8_t)AUTOCORE_BUS_CHASSIS) &&
               sec->has_prev_ref_speed && (sec->prev_ref_speed_x100 >= 1000U)) {
        const uint16_t ref_x10 = (uint16_t)(sec->prev_ref_speed_x100 / 10U);
        const uint16_t fl = (uint16_t)((uint16_t)f->data[0] | (uint16_t)(((uint16_t)(f->data[1] & 0x0FU)) << 8U));
        if ((fl != AUTOCORE_SNA_U12) && (fl <= AUTOCORE_WHEEL_X10_MAX_RAW)) {
            const uint32_t diff = (fl > ref_x10) ? (uint32_t)(fl - ref_x10) : (uint32_t)(ref_x10 - fl);
            if (diff > 800U) { /* > 80 km/h difference vs reference speed */
                record_event(sec, now_us, AUTOCORE_SEC_SEV_MEDIUM, AUTOCORE_SEC_CAT_ANOMALY,
                             bus_id, f->can_id, ECU_SEC_DET_WHEEL_MISMATCH, false,
                             diff / 10U, 80U, "Wheel speed inconsistent with ref speed");
            }
        }
    } else if ((f->can_id == AUTOCORE_ID_ENGINE_THERMAL) &&
               (bus_id == (uint8_t)AUTOCORE_BUS_POWERTRAIN)) {
        const uint8_t cool = f->data[0];
        if ((cool != AUTOCORE_SNA_U8) && (cool > AUTOCORE_TEMP_RAW_MAX)) {
            record_event(sec, now_us, AUTOCORE_SEC_SEV_MEDIUM, AUTOCORE_SEC_CAT_ANOMALY,
                         bus_id, f->can_id, ECU_SEC_DET_SIGNAL_RANGE, false,
                         cool, AUTOCORE_TEMP_RAW_MAX, "Coolant temp raw out of range");
        } else if (cool != AUTOCORE_SNA_U8) {
            if (sec->has_prev_coolant && (now_us >= sec->prev_coolant_us) &&
                ((now_us - sec->prev_coolant_us) <= 1000000ULL)) {
                const uint32_t diff = (cool > sec->prev_coolant_raw)
                                          ? (uint32_t)(cool - sec->prev_coolant_raw)
                                          : (uint32_t)(sec->prev_coolant_raw - cool);
                if (diff > 35U) {
                    record_event(sec, now_us, AUTOCORE_SEC_SEV_MEDIUM, AUTOCORE_SEC_CAT_ANOMALY,
                                 bus_id, f->can_id, ECU_SEC_DET_SIGNAL_JUMP, false,
                                 diff, 35U, "Implausible coolant temp jump");
                }
            }
            sec->has_prev_coolant = true;
            sec->prev_coolant_raw = cool;
            sec->prev_coolant_us = now_us;
        }
    }
}

static void inspect_frame(ecu_security_t *sec,
                          uint8_t bus_id,
                          const autocore_can_frame_t *f,
                          autocore_time_us_t now_us) {
    sec->total_frames_inspected++;

    /* Bus-wide flood rate check (> 60 frames in 200 ms => > 300 Hz) */
    if ((now_us >= sec->bus_win_start_us[bus_id]) &&
        ((now_us - sec->bus_win_start_us[bus_id]) >= 200000ULL)) {
        sec->bus_win_start_us[bus_id] = now_us;
        sec->bus_win_count[bus_id] = 0U;
    }
    sec->bus_win_count[bus_id]++;
    if (sec->bus_win_count[bus_id] == 61U) {
        record_event(sec, now_us, AUTOCORE_SEC_SEV_CRITICAL, AUTOCORE_SEC_CAT_FLOOD,
                     bus_id, f->can_id, ECU_SEC_DET_FLOOD_BUS, true,
                     sec->bus_win_count[bus_id], 60U, "Bus-wide CAN flood burst detected");
    }

    const id_bus_role_t role = classify_id(f->can_id, bus_id);
    if (role == ID_ROLE_FORBIDDEN) {
        const bool known_other = (find_policy(f->can_id) != NULL) ||
                                 ((f->can_id >= AUTOCORE_ID_UDS_REQ_BASE) && (f->can_id <= AUTOCORE_ID_UDS_RESP_MAX));
        record_event(sec, now_us,
                     known_other ? AUTOCORE_SEC_SEV_CRITICAL : AUTOCORE_SEC_SEV_HIGH,
                     AUTOCORE_SEC_CAT_UNAUTH_ID,
                     bus_id, f->can_id,
                     known_other ? ECU_SEC_DET_WRONG_BUS : ECU_SEC_DET_UNKNOWN_ID,
                     true, f->can_id, bus_id,
                     known_other ? "Forbidden wrong-bus CAN ID injection"
                                 : "Unauthorized / unknown CAN ID observed");
        return;
    }

    if (role == ID_ROLE_DIAG) {
        return; /* On-demand UDS diagnostic frames have no E2E/periodicity */
    }

    const sec_policy_t *pol = find_policy(f->can_id);
    if (pol == NULL) {
        return;
    }

    /* Cross-bus correlation check catches direct spoof bypassing Gateway. */
    if (role == ID_ROLE_FORWARDED) {
        const uint8_t origin_bus = pol->native_bus;
        if (!corr_find_recent(sec, origin_bus, f, now_us)) {
            record_event(sec, now_us, AUTOCORE_SEC_SEV_CRITICAL, AUTOCORE_SEC_CAT_UNAUTH_ID,
                         bus_id, f->can_id, ECU_SEC_DET_GW_BYPASS, true,
                         bus_id, origin_bus, "Wrong-bus injection bypassing ECU_GATEWAY");
        }
    }

    ecu_sec_id_tracker_t *tr = get_tracker(sec, bus_id, f->can_id);
    if (tr == NULL) {
        return;
    }

    /* Per-ID rate & flood detection */
    if (tr->win_start_us == 0U || ((now_us >= tr->win_start_us) && ((now_us - tr->win_start_us) >= 200000ULL))) {
        tr->win_start_us = now_us;
        tr->win_count = 0U;
    }
    tr->win_count++;

    if (tr->has_last_frame && (now_us >= tr->last_rx_us)) {
        const autocore_time_us_t delta_us = now_us - tr->last_rx_us;
        if (delta_us < pol->min_interval_us) {
            tr->rapid_hits++;
            if (tr->rapid_hits >= 2U) {
                record_event(sec, now_us, AUTOCORE_SEC_SEV_HIGH, AUTOCORE_SEC_CAT_FLOOD,
                             bus_id, f->can_id, ECU_SEC_DET_FLOOD_RATE, true,
                             (uint32_t)(delta_us / 1000ULL),
                             (uint32_t)(pol->min_interval_us / 1000ULL),
                             "Per-ID flood / abnormal inter-arrival rate");
            }
        } else {
            tr->rapid_hits = 0U;
        }
    }
    if (tr->win_count == (pol->max_win_200ms + 1U)) {
        record_event(sec, now_us, AUTOCORE_SEC_SEV_HIGH, AUTOCORE_SEC_CAT_FLOOD,
                     bus_id, f->can_id, ECU_SEC_DET_FLOOD_RATE, true,
                     tr->win_count, pol->max_win_200ms,
                     "Per-ID burst exceeded 200ms threshold");
    }

    /* E2E verification (CRC-8 J1850 + alive counter) */
    if (pol->has_e2e) {
        const autocore_e2e_status_t e2e_st = autocore_e2e_rx_check(&tr->e2e_rx, f);
        if (e2e_st == AUTOCORE_E2E_CRC_ERROR) {
            tr->crc_err_count++;
            const bool conf = (tr->crc_err_count >= 2U);
            record_event(sec, now_us,
                         conf ? AUTOCORE_SEC_SEV_CRITICAL : AUTOCORE_SEC_SEV_HIGH,
                         AUTOCORE_SEC_CAT_SPOOF,
                         bus_id, f->can_id, ECU_SEC_DET_CRC_ERROR, conf,
                         f->data[7],
                         autocore_e2e_frame_crc(f->can_id, f->data),
                         conf ? "Repeated E2E CRC failure (likely spoof)"
                              : "Single E2E CRC failure (corruption/spoof suspect)");
        } else if (e2e_st == AUTOCORE_E2E_REPEATED) {
            record_event(sec, now_us, AUTOCORE_SEC_SEV_HIGH, AUTOCORE_SEC_CAT_REPLAY,
                         bus_id, f->can_id, ECU_SEC_DET_REPLAY_DUP, true,
                         f->data[6] & 0x0FU, tr->e2e_rx.last_counter,
                         "Duplicate/replayed E2E alive counter detected");
        } else if (e2e_st == AUTOCORE_E2E_WRONG_SEQ) {
            record_event(sec, now_us, AUTOCORE_SEC_SEV_HIGH, AUTOCORE_SEC_CAT_REPLAY,
                         bus_id, f->can_id, ECU_SEC_DET_SEQ_JUMP, true,
                         f->data[6] & 0x0FU, tr->e2e_rx.last_counter,
                         "Out-of-sequence E2E counter jump (replay/spoof)");
        } else if (e2e_st == AUTOCORE_E2E_LOST_SEQ) {
            record_event(sec, now_us, AUTOCORE_SEC_SEV_LOW, AUTOCORE_SEC_CAT_ANOMALY,
                         bus_id, f->can_id, ECU_SEC_DET_SEQ_LOST, false,
                         f->data[6] & 0x0FU, tr->e2e_rx.last_counter,
                         "Lost E2E sequence frame(s) detected");
        } else if (e2e_st == AUTOCORE_E2E_OK) {
            tr->crc_err_count = 0U;
            check_plausibility(sec, bus_id, f, now_us);
        } else if (e2e_st == AUTOCORE_E2E_INITIAL) {
            check_plausibility(sec, bus_id, f, now_us);
        }
    }

    tr->last_rx_us = now_us;
    tr->has_last_frame = true;
    tr->comm_lost = false;
    memcpy(tr->last_data, f->data, 8U);
}

static void check_timeouts(ecu_security_t *sec, autocore_time_us_t now_us) {
    for (size_t i = 0U; i < SEC_POLICY_COUNT; ++i) {
        const sec_policy_t *pol = &SEC_POLICIES[i];
        if (!pol->check_comm) {
            continue;
        }
        const uint8_t bus = (pol->native_bus == 2U) ? 0U : pol->native_bus;
        ecu_sec_id_tracker_t *tr = NULL;
        for (size_t j = 0U; j < ECU_SEC_MAX_TRACKED_IDS; ++j) {
            if (sec->trackers[bus][j].used && (sec->trackers[bus][j].can_id == pol->can_id)) {
                tr = &sec->trackers[bus][j];
                break;
            }
        }
        if ((tr != NULL) && tr->has_last_frame && (now_us >= tr->last_rx_us)) {
            const uint64_t elapsed_us = now_us - tr->last_rx_us;
            if ((elapsed_us > ((uint64_t)pol->timeout_ms * 1000ULL)) && (!tr->comm_lost)) {
                tr->comm_lost = true;
                autocore_dtc_set(&sec->dtcs, ECU_SEC_DTC_COMM_LOSS, true);
                record_event(sec, now_us, AUTOCORE_SEC_SEV_MEDIUM, AUTOCORE_SEC_CAT_COMM_LOSS,
                             bus, pol->can_id, ECU_SEC_DET_COMM_LOSS, false,
                             (uint32_t)(elapsed_us / 1000ULL), pol->timeout_ms,
                             "Expected periodic CAN frame timed out");
            }
        }
    }
}

void ecu_security_reset(ecu_security_t *sec, autocore_time_us_t now_us) {
    if (sec == NULL) {
        return;
    }
    autocore_can_iface_t *pt = sec->tap_pt;
    autocore_can_iface_t *ch = sec->tap_ch;
    autocore_can_iface_t *tx = sec->report_tx_ch;
    memset(sec, 0, sizeof(*sec));
    sec->tap_pt = pt;
    sec->tap_ch = ch;
    sec->report_tx_ch = tx;
    sec->health = AUTOCORE_HEALTH_OPERATIONAL;
    sec->boot_us = now_us;
    sec->reset_reason = AUTOCORE_RESET_REASON_NORMAL;
    autocore_dtc_init(&sec->dtcs);
    autocore_e2e_tx_init(&sec->tx_e2e_hb);
    autocore_e2e_tx_init(&sec->tx_e2e_summary);
    autocore_periodic_init(&sec->timer_hb, 250000ULL);
    autocore_periodic_init(&sec->timer_summary, 1000000ULL);
}

autocore_status_t ecu_security_init(ecu_security_t *sec,
                                    autocore_can_iface_t *tap_pt,
                                    autocore_can_iface_t *tap_ch,
                                    autocore_can_iface_t *report_tx_ch,
                                    autocore_time_us_t now_us) {
    if ((sec == NULL) || (tap_pt == NULL) || (tap_ch == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    /* Enforce passive listen-only taps at the transport contract. */
    if ((!tap_pt->listen_only) || (!tap_ch->listen_only)) {
        return AUTOCORE_ERR_PERMISSION;
    }
    if ((tap_pt->bus_id != AUTOCORE_BUS_POWERTRAIN) ||
        (tap_ch->bus_id != AUTOCORE_BUS_CHASSIS)) {
        return AUTOCORE_ERR_INVALID_ARG;
    }
    if ((report_tx_ch != NULL) &&
        ((report_tx_ch->bus_id != AUTOCORE_BUS_CHASSIS) || report_tx_ch->listen_only)) {
        return AUTOCORE_ERR_INVALID_ARG;
    }

    memset(sec, 0, sizeof(*sec));
    sec->tap_pt = tap_pt;
    sec->tap_ch = tap_ch;
    sec->report_tx_ch = report_tx_ch;
    ecu_security_reset(sec, now_us);
    return AUTOCORE_OK;
}

autocore_status_t ecu_security_step(ecu_security_t *sec,
                                    autocore_time_us_t now_us,
                                    bool check_comm_loss) {
    if ((sec == NULL) || (sec->tap_pt == NULL) || (sec->tap_ch == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }

    /* Stage frames from both buses first so native frames populate cross-bus
     * correlation before forwarded frames in the same tick are evaluated. */
    autocore_can_frame_t pt_buf[ECU_SEC_STAGING_MAX];
    autocore_can_frame_t ch_buf[ECU_SEC_STAGING_MAX];
    size_t pt_n = 0U;
    size_t ch_n = 0U;

    autocore_can_frame_t rx;
    while ((pt_n < ECU_SEC_STAGING_MAX) && (autocore_can_recv(sec->tap_pt, &rx) == AUTOCORE_OK)) {
        pt_buf[pt_n++] = rx;
        if (classify_id(rx.can_id, (uint8_t)AUTOCORE_BUS_POWERTRAIN) == ID_ROLE_NATIVE) {
            corr_record(sec, (uint8_t)AUTOCORE_BUS_POWERTRAIN, &rx, now_us);
        }
    }
    while ((ch_n < ECU_SEC_STAGING_MAX) && (autocore_can_recv(sec->tap_ch, &rx) == AUTOCORE_OK)) {
        ch_buf[ch_n++] = rx;
        if (classify_id(rx.can_id, (uint8_t)AUTOCORE_BUS_CHASSIS) == ID_ROLE_NATIVE) {
            corr_record(sec, (uint8_t)AUTOCORE_BUS_CHASSIS, &rx, now_us);
        }
    }

    for (size_t i = 0U; i < pt_n; ++i) {
        inspect_frame(sec, (uint8_t)AUTOCORE_BUS_POWERTRAIN, &pt_buf[i], now_us);
    }
    for (size_t i = 0U; i < ch_n; ++i) {
        inspect_frame(sec, (uint8_t)AUTOCORE_BUS_CHASSIS, &ch_buf[i], now_us);
    }

    if (check_comm_loss) {
        check_timeouts(sec, now_us);
    }

    sec->health = (sec->max_severity >= AUTOCORE_SEC_SEV_HIGH)
                      ? AUTOCORE_HEALTH_DEGRADED
                      : AUTOCORE_HEALTH_OPERATIONAL;

    if (sec->report_tx_ch != NULL) {
        if (autocore_periodic_due(&sec->timer_hb, now_us)) {
            autocore_msg_heartbeat_t hb;
            hb.health_state = sec->health;
            hb.active_dtc_count = autocore_dtc_count(&sec->dtcs, AUTOCORE_DTC_STATUS_ACTIVE_MASK);
            hb.uptime_s = autocore_clamp_u16((uint32_t)((now_us - sec->boot_us) / 1000000ULL), 65535U);
            hb.rx_err_count = 0U;
            hb.tx_drop_count = autocore_sat_u8(sec->tx_drop_count);
            hb.reset_reason = sec->reset_reason;

            autocore_can_frame_t frame;
            if (autocore_encode_heartbeat(ECU_SEC_ID_HB, &hb, &sec->tx_e2e_hb, &frame) == AUTOCORE_OK) {
                if (autocore_can_send(sec->report_tx_ch, &frame) != AUTOCORE_OK) {
                    sec->tx_drop_count++;
                }
            }
        }

        const bool periodic_sum = autocore_periodic_due(&sec->timer_summary, now_us);
        const bool event_sum = sec->summary_dirty &&
                               ((sec->last_summary_tx_us == 0U) ||
                                ((now_us >= sec->last_summary_tx_us) &&
                                 ((now_us - sec->last_summary_tx_us) >= 100000ULL)));
        if (periodic_sum || event_sum) {
            autocore_msg_security_summary_t sum;
            sum.max_severity = sec->max_severity;
            sum.category = sec->last_category;
            sum.bus_id = sec->last_offending_bus;
            sum.offending_can_id = sec->last_offending_id;
            sum.active_incidents = autocore_sat_u8(sec->total_events);
            sum.confirmed_attack = sec->last_confirmed;

            autocore_can_frame_t frame;
            if (autocore_encode_security_summary(&sum, &sec->tx_e2e_summary, &frame) == AUTOCORE_OK) {
                if (autocore_can_send(sec->report_tx_ch, &frame) == AUTOCORE_OK) {
                    sec->summary_dirty = false;
                    sec->last_summary_tx_us = now_us;
                } else {
                    sec->tx_drop_count++;
                }
            }
        }
    }

    return AUTOCORE_OK;
}

autocore_status_t ecu_security_pop_event(ecu_security_t *sec,
                                         autocore_sec_event_t *out_ev) {
    if ((sec == NULL) || (out_ev == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (sec->event_count == 0U) {
        return AUTOCORE_ERR_EMPTY;
    }
    *out_ev = sec->events[sec->event_tail];
    sec->event_tail = (sec->event_tail + 1U) % ECU_SEC_EVENT_RING_SIZE;
    sec->event_count--;
    return AUTOCORE_OK;
}
