#include "autocore_e2e.h"

#include <string.h>

uint8_t autocore_crc8_j1850(const uint8_t *data, size_t len) {
    uint8_t crc = 0xFFU;
    if (data == NULL) {
        return 0x00U;
    }

    for (size_t i = 0U; i < len; ++i) {
        crc ^= data[i];
        for (uint8_t bit = 0U; bit < 8U; ++bit) {
            if ((crc & 0x80U) != 0U) {
                crc = (uint8_t)((uint8_t)(crc << 1U) ^ 0x1DU);
            } else {
                crc = (uint8_t)(crc << 1U);
            }
        }
    }
    return (uint8_t)(crc ^ 0xFFU);
}

uint8_t autocore_e2e_frame_crc(uint16_t can_id, const uint8_t payload[7]) {
    uint8_t buf[9];
    buf[0] = (uint8_t)(can_id & 0xFFU);
    buf[1] = (uint8_t)((can_id >> 8U) & 0xFFU);
    memcpy(&buf[2], payload, 7U);
    return autocore_crc8_j1850(buf, sizeof(buf));
}

void autocore_e2e_tx_init(autocore_e2e_tx_t *tx) {
    if (tx != NULL) {
        tx->counter = 0U;
    }
}

autocore_status_t autocore_e2e_tx_protect(autocore_e2e_tx_t *tx,
                                          autocore_can_frame_t *frame) {
    if ((tx == NULL) || (frame == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if ((frame->can_id > AUTOCORE_CAN_MAX_STD_ID) || (frame->dlc != AUTOCORE_CAN_MAX_DLC)) {
        return AUTOCORE_ERR_INVALID_FRAME;
    }

    const uint8_t high_nibble = (uint8_t)(frame->data[AUTOCORE_E2E_CTR_BYTE] & 0xF0U);
    frame->data[AUTOCORE_E2E_CTR_BYTE] = (uint8_t)(high_nibble | (tx->counter & AUTOCORE_E2E_CTR_MASK));
    frame->data[AUTOCORE_E2E_CRC_BYTE] = autocore_e2e_frame_crc(frame->can_id, frame->data);
    tx->counter = (uint8_t)((tx->counter + 1U) & AUTOCORE_E2E_CTR_MASK);
    return AUTOCORE_OK;
}

void autocore_e2e_rx_init(autocore_e2e_rx_t *rx, uint8_t max_delta) {
    if (rx != NULL) {
        rx->last_counter = 0U;
        rx->max_delta = (max_delta == 0U) ? AUTOCORE_E2E_MAX_DELTA : max_delta;
        rx->initialized = false;
    }
}

void autocore_e2e_rx_reset(autocore_e2e_rx_t *rx) {
    if (rx != NULL) {
        rx->last_counter = 0U;
        rx->initialized = false;
    }
}

autocore_e2e_status_t autocore_e2e_rx_check(autocore_e2e_rx_t *rx,
                                            const autocore_can_frame_t *frame) {
    if ((rx == NULL) || (frame == NULL)) {
        return AUTOCORE_E2E_INVALID_FRAME;
    }
    if ((frame->can_id > AUTOCORE_CAN_MAX_STD_ID) || (frame->dlc != AUTOCORE_CAN_MAX_DLC)) {
        return AUTOCORE_E2E_INVALID_FRAME;
    }

    const uint8_t expected_crc = autocore_e2e_frame_crc(frame->can_id, frame->data);
    if (frame->data[AUTOCORE_E2E_CRC_BYTE] != expected_crc) {
        return AUTOCORE_E2E_CRC_ERROR;
    }

    const uint8_t rx_ctr = (uint8_t)(frame->data[AUTOCORE_E2E_CTR_BYTE] & AUTOCORE_E2E_CTR_MASK);
    if (!rx->initialized) {
        rx->last_counter = rx_ctr;
        rx->initialized = true;
        return AUTOCORE_E2E_INITIAL;
    }

    const uint8_t delta = (uint8_t)((rx_ctr - rx->last_counter) & AUTOCORE_E2E_CTR_MASK);
    if (delta == 0U) {
        return AUTOCORE_E2E_REPEATED;
    }
    if (delta == 1U) {
        rx->last_counter = rx_ctr;
        return AUTOCORE_E2E_OK;
    }
    if (delta <= rx->max_delta) {
        rx->last_counter = rx_ctr;
        return AUTOCORE_E2E_LOST_SEQ;
    }
    return AUTOCORE_E2E_WRONG_SEQ;
}
