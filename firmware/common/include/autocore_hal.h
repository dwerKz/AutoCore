#ifndef AUTOCORE_HAL_H
#define AUTOCORE_HAL_H

#include "autocore_can.h"

/*
 * Portable Hardware Abstraction Layer interfaces (no OS or MCU headers).
 * Host simulation and future ARM Cortex-M / FreeRTOS targets supply concrete
 * implementations behind these function tables.
 */

typedef struct {
    autocore_time_us_t (*now_us)(void *ctx);
    void *ctx;
} autocore_hal_clock_t;

typedef struct {
    autocore_status_t (*kick)(void *ctx);
    bool (*has_expired)(void *ctx, autocore_time_us_t now_us);
    void *ctx;
} autocore_hal_watchdog_t;

typedef struct {
    autocore_status_t (*write_pin)(void *ctx, uint16_t pin, bool high);
    autocore_status_t (*read_pin)(void *ctx, uint16_t pin, bool *out_high);
    void *ctx;
} autocore_hal_gpio_t;

typedef struct {
    autocore_status_t (*read_mv)(void *ctx, uint8_t channel, uint32_t *out_mv);
    void *ctx;
} autocore_hal_adc_t;

#endif /* AUTOCORE_HAL_H */
