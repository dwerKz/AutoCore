#ifndef AUTOCORE_E2E_H
#define AUTOCORE_E2E_H

#include "autocore_can.h"

#define AUTOCORE_E2E_CTR_BYTE     6U
#define AUTOCORE_E2E_CRC_BYTE     7U
#define AUTOCORE_E2E_CTR_MASK     0x0FU
#define AUTOCORE_E2E_MAX_DELTA    3U

typedef enum {
    AUTOCORE_E2E_OK = 0,
    AUTOCORE_E2E_INITIAL,
    AUTOCORE_E2E_CRC_ERROR,
    AUTOCORE_E2E_REPEATED,
    AUTOCORE_E2E_LOST_SEQ,
    AUTOCORE_E2E_WRONG_SEQ,
    AUTOCORE_E2E_INVALID_FRAME
} autocore_e2e_status_t;

typedef struct {
    uint8_t counter;
} autocore_e2e_tx_t;

typedef struct {
    uint8_t last_counter;
    uint8_t max_delta;
    bool    initialized;
} autocore_e2e_rx_t;

/* SAE J1850 CRC-8: poly=0x1D, init=0xFF, xorout=0xFF, unreflected. */
uint8_t autocore_crc8_j1850(const uint8_t *data, size_t len);

/* Computes CRC over [can_id_lo, can_id_hi, payload[0..6]] (binds CRC to ID). */
uint8_t autocore_e2e_frame_crc(uint16_t can_id, const uint8_t payload[7]);

void autocore_e2e_tx_init(autocore_e2e_tx_t *tx);
autocore_status_t autocore_e2e_tx_protect(autocore_e2e_tx_t *tx,
                                          autocore_can_frame_t *frame);

void autocore_e2e_rx_init(autocore_e2e_rx_t *rx, uint8_t max_delta);
void autocore_e2e_rx_reset(autocore_e2e_rx_t *rx);
autocore_e2e_status_t autocore_e2e_rx_check(autocore_e2e_rx_t *rx,
                                            const autocore_can_frame_t *frame);

#endif /* AUTOCORE_E2E_H */
