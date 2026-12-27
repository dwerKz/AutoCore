#ifndef AUTOCORE_CAN_H
#define AUTOCORE_CAN_H

#include "autocore_types.h"

typedef struct {
    uint16_t           can_id;
    uint8_t            dlc;
    uint8_t            data[AUTOCORE_CAN_MAX_DLC];
    autocore_time_us_t timestamp_us;
} autocore_can_frame_t;

typedef struct {
    uint16_t id;
    uint16_t mask;
} autocore_can_filter_t;

typedef struct {
    autocore_status_t (*send)(void *ctx, const autocore_can_frame_t *frame);
    autocore_status_t (*recv)(void *ctx, autocore_can_frame_t *out_frame);
    autocore_status_t (*set_filters)(void *ctx,
                                     const autocore_can_filter_t *filters,
                                     size_t count);
    void (*close)(void *ctx);
} autocore_can_ops_t;

/* Ownership: ctx lifetime is managed by the backend creating this handle. */
typedef struct {
    const autocore_can_ops_t *ops;
    void                     *ctx;
    autocore_bus_id_t         bus_id;
    bool                      listen_only;
} autocore_can_iface_t;

static inline autocore_status_t autocore_can_send(autocore_can_iface_t *iface,
                                                  const autocore_can_frame_t *frame) {
    if ((iface == NULL) || (iface->ops == NULL) || (iface->ops->send == NULL) || (frame == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (iface->listen_only) {
        return AUTOCORE_ERR_PERMISSION;
    }
    if ((frame->can_id > AUTOCORE_CAN_MAX_STD_ID) || (frame->dlc > AUTOCORE_CAN_MAX_DLC)) {
        return AUTOCORE_ERR_INVALID_FRAME;
    }
    return iface->ops->send(iface->ctx, frame);
}

static inline autocore_status_t autocore_can_recv(autocore_can_iface_t *iface,
                                                  autocore_can_frame_t *out_frame) {
    if ((iface == NULL) || (iface->ops == NULL) || (iface->ops->recv == NULL) || (out_frame == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    return iface->ops->recv(iface->ctx, out_frame);
}

static inline autocore_status_t autocore_can_set_filters(autocore_can_iface_t *iface,
                                                         const autocore_can_filter_t *filters,
                                                         size_t count) {
    if ((iface == NULL) || (iface->ops == NULL) || (iface->ops->set_filters == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if ((count > 0U) && (filters == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    return iface->ops->set_filters(iface->ctx, filters, count);
}

static inline void autocore_can_close(autocore_can_iface_t *iface) {
    if ((iface != NULL) && (iface->ops != NULL) && (iface->ops->close != NULL)) {
        iface->ops->close(iface->ctx);
    }
    if (iface != NULL) {
        iface->ops = NULL;
        iface->ctx = NULL;
    }
}

#endif /* AUTOCORE_CAN_H */
