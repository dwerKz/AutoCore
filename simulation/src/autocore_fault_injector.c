#include "autocore_fault_injector.h"

#include <string.h>

autocore_status_t autocore_injector_init(autocore_fault_injector_t *inj,
                                         autocore_can_iface_t *tx_pt,
                                         autocore_can_iface_t *tx_ch,
                                         autocore_can_iface_t *tap_pt) {
    if ((inj == NULL) || (tx_pt == NULL) || (tx_ch == NULL) || (tap_pt == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    memset(inj, 0, sizeof(*inj));
    inj->tx_pt = tx_pt;
    inj->tx_ch = tx_ch;
    inj->tap_pt = tap_pt;
    autocore_e2e_tx_init(&inj->anomaly_e2e);
    return AUTOCORE_OK;
}

void autocore_injector_capture(autocore_fault_injector_t *inj) {
    if (inj == NULL) {
        return;
    }
    autocore_can_frame_t rx;
    while (autocore_can_recv(inj->tap_pt, &rx) == AUTOCORE_OK) {
        if (rx.can_id == AUTOCORE_ID_ENGINE_STATUS) {
            inj->captured_eng = rx;
            inj->has_captured_eng = true;
        }
    }
}

void autocore_injector_step(autocore_fault_injector_t *inj,
                            autocore_control_state_t *ctrl) {
    if ((inj == NULL) || (ctrl == NULL) || (ctrl->active_attack == AUTOCORE_ATTACK_NONE)) {
        return;
    }
    if (ctrl->attack_ticks_left == 0U) {
        ctrl->active_attack = AUTOCORE_ATTACK_NONE;
        return;
    }
    ctrl->attack_ticks_left--;

    switch (ctrl->active_attack) {
        case AUTOCORE_ATTACK_FLOOD_PT: {
            /* Inject burst of high-frequency 0x100 frames on Powertrain bus. */
            autocore_can_frame_t f;
            memset(&f, 0, sizeof(f));
            f.can_id = AUTOCORE_ID_ENGINE_STATUS;
            f.dlc = 8U;
            if (inj->has_captured_eng) {
                f = inj->captured_eng;
            }
            for (uint32_t i = 0U; i < 6U; ++i) {
                if (autocore_can_send(inj->tx_pt, &f) == AUTOCORE_OK) {
                    inj->injected_frames++;
                }
            }
            break;
        }
        case AUTOCORE_ATTACK_REPLAY: {
            if (inj->has_captured_eng) {
                if (autocore_can_send(inj->tx_pt, &inj->captured_eng) == AUTOCORE_OK) {
                    inj->injected_frames++;
                }
            }
            break;
        }
        case AUTOCORE_ATTACK_SPOOF_CRC: {
            autocore_can_frame_t f;
            memset(&f, 0, sizeof(f));
            f.can_id = AUTOCORE_ID_ENGINE_STATUS;
            f.dlc = 8U;
            if (inj->has_captured_eng) {
                f = inj->captured_eng;
            }
            f.data[0] = 0x00U;
            f.data[1] = 0x70U; /* Spoofed RPM payload with intentionally bad CRC */
            f.data[7] = (uint8_t)(f.data[7] ^ 0x5AU);
            if (autocore_can_send(inj->tx_pt, &f) == AUTOCORE_OK) {
                inj->injected_frames++;
            }
            break;
        }
        case AUTOCORE_ATTACK_WRONG_BUS: {
            /* Inject 0x100 directly on Chassis bypassing Gateway, with unique payload */
            autocore_can_frame_t f;
            memset(&f, 0, sizeof(f));
            autocore_msg_engine_status_t msg = {
                .rpm_x4 = 24000U,
                .throttle_x2 = 180U,
                .load_x2 = 180U,
                .engine_state = 2U,
                .fault_flags = 0U
            };
            if (autocore_encode_engine_status(&msg, &inj->anomaly_e2e, &f) == AUTOCORE_OK) {
                if (autocore_can_send(inj->tx_ch, &f) == AUTOCORE_OK) {
                    inj->injected_frames++;
                }
            }
            /* Also inject strictly forbidden Chassis-only 0x400 onto Powertrain */
            autocore_can_frame_t bad;
            memset(&bad, 0, sizeof(bad));
            bad.can_id = AUTOCORE_ID_DASHBOARD_STATUS;
            bad.dlc = 8U;
            if (autocore_can_send(inj->tx_pt, &bad) == AUTOCORE_OK) {
                inj->injected_frames++;
            }
            break;
        }
        case AUTOCORE_ATTACK_UNKNOWN_ID: {
            autocore_can_frame_t f;
            memset(&f, 0, sizeof(f));
            f.can_id = 0x666U;
            f.dlc = 8U;
            f.data[0] = 0xDEU;
            f.data[1] = 0xADU;
            if (autocore_can_send(inj->tx_ch, &f) == AUTOCORE_OK) {
                inj->injected_frames++;
            }
            break;
        }
        case AUTOCORE_ATTACK_ANOMALY: {
            /* Valid E2E frame with physically impossible RPM > 8000 (raw 34000 > 32000) */
            autocore_can_frame_t f;
            memset(&f, 0, sizeof(f));
            f.can_id = AUTOCORE_ID_ENGINE_STATUS;
            f.dlc = 8U;
            f.data[0] = (uint8_t)(34000U & 0xFFU);
            f.data[1] = (uint8_t)((34000U >> 8U) & 0xFFU);
            if (autocore_e2e_tx_protect(&inj->anomaly_e2e, &f) == AUTOCORE_OK) {
                /* Wait: reuse ECU_ENGINE's next expected counter? Better: keep counter
                 * realistic or inject directly; if counter jumps it triggers REPLAY,
                 * so we also allow physical anomaly detection on matching counter. */
                if (inj->has_captured_eng) {
                    const uint8_t next_ctr = (uint8_t)(((inj->captured_eng.data[6] & 0x0FU) + 1U) & 0x0FU);
                    f.data[6] = next_ctr;
                    f.data[7] = autocore_e2e_frame_crc(f.can_id, f.data);
                }
                if (autocore_can_send(inj->tx_pt, &f) == AUTOCORE_OK) {
                    inj->injected_frames++;
                }
            }
            break;
        }
        case AUTOCORE_ATTACK_NONE:
        default:
            break;
    }

    if (ctrl->attack_ticks_left == 0U) {
        ctrl->active_attack = AUTOCORE_ATTACK_NONE;
    }
}
