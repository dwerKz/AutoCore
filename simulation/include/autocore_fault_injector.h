#ifndef AUTOCORE_FAULT_INJECTOR_H
#define AUTOCORE_FAULT_INJECTOR_H

#include "autocore_can_codec.h"
#include "autocore_control_plane.h"

typedef struct {
    autocore_can_iface_t *tx_pt;
    autocore_can_iface_t *tx_ch;
    autocore_can_iface_t *tap_pt;
    bool                  has_captured_eng;
    autocore_can_frame_t  captured_eng;
    autocore_e2e_tx_t     anomaly_e2e;
    uint32_t              injected_frames;
} autocore_fault_injector_t;

autocore_status_t autocore_injector_init(autocore_fault_injector_t *inj,
                                         autocore_can_iface_t *tx_pt,
                                         autocore_can_iface_t *tx_ch,
                                         autocore_can_iface_t *tap_pt);
void autocore_injector_capture(autocore_fault_injector_t *inj);
void autocore_injector_step(autocore_fault_injector_t *inj,
                            autocore_control_state_t *ctrl);

#endif /* AUTOCORE_FAULT_INJECTOR_H */
