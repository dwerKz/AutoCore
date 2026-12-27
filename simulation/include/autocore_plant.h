#ifndef AUTOCORE_PLANT_H
#define AUTOCORE_PLANT_H

#include "autocore_can_codec.h"
#include "autocore_control_plane.h"

/*
 * Closed-loop vehicle longitudinal + thermal + 4-wheel traction model.
 * Receives actuator feedback strictly via passive CAN listeners (0x080, 0x200).
 */
typedef struct {
    autocore_can_iface_t *tap_pt;
    autocore_can_iface_t *tap_ch;

    float speed_ms;
    float wheel_speed_ms[4];
    float engine_rpm;
    float engine_load_pct;
    float coolant_temp_c;
    float oil_temp_c;
    float fuel_rate_lh;
    float output_shaft_rpm;

    /* Actuator state closed through CAN */
    float           can_brake_bar;
    bool            can_abs_active;
    autocore_gear_t can_actual_gear;
    bool            can_shift_in_progress;
} autocore_plant_t;

autocore_status_t autocore_plant_init(autocore_plant_t *plant,
                                      autocore_can_iface_t *tap_pt,
                                      autocore_can_iface_t *tap_ch);
void autocore_plant_reset(autocore_plant_t *plant);
void autocore_plant_consume_can(autocore_plant_t *plant);
void autocore_plant_step(autocore_plant_t *plant,
                         const autocore_control_state_t *ctrl,
                         float dt_s);

#endif /* AUTOCORE_PLANT_H */
