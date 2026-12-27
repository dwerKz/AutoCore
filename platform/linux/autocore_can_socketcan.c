#define _DEFAULT_SOURCE

#include "autocore_can_socketcan.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/can.h>
#include <linux/can/raw.h>
#include <net/if.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static autocore_time_us_t host_monotonic_us(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0U;
    }
    return ((uint64_t)ts.tv_sec * 1000000ULL) + ((uint64_t)ts.tv_nsec / 1000ULL);
}

static autocore_status_t socketcan_send(void *raw_ctx, const autocore_can_frame_t *frame) {
    autocore_socketcan_ctx_t *ctx = (autocore_socketcan_ctx_t *)raw_ctx;
    if ((ctx == NULL) || (ctx->fd < 0) || (frame == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (ctx->listen_only) {
        return AUTOCORE_ERR_PERMISSION;
    }

    struct can_frame cf;
    memset(&cf, 0, sizeof(cf));
    cf.can_id = (canid_t)(frame->can_id & CAN_SFF_MASK);
    cf.can_dlc = frame->dlc;
    if (frame->dlc > 0U) {
        memcpy(cf.data, frame->data, frame->dlc);
    }

    const ssize_t n = write(ctx->fd, &cf, sizeof(cf));
    if (n == (ssize_t)sizeof(cf)) {
        return AUTOCORE_OK;
    }
    if ((n < 0) && ((errno == EAGAIN) || (errno == EWOULDBLOCK) || (errno == ENOBUFS))) {
        return AUTOCORE_ERR_QUEUE_FULL;
    }
    return AUTOCORE_ERR_IO;
}

static autocore_status_t socketcan_recv(void *raw_ctx, autocore_can_frame_t *out_frame) {
    autocore_socketcan_ctx_t *ctx = (autocore_socketcan_ctx_t *)raw_ctx;
    if ((ctx == NULL) || (ctx->fd < 0) || (out_frame == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }

    struct can_frame cf;
    const ssize_t n = read(ctx->fd, &cf, sizeof(cf));
    if (n < 0) {
        if ((errno == EAGAIN) || (errno == EWOULDBLOCK)) {
            return AUTOCORE_ERR_EMPTY;
        }
        return AUTOCORE_ERR_IO;
    }
    if (n != (ssize_t)sizeof(cf)) {
        return AUTOCORE_ERR_IO;
    }
    if (((cf.can_id & (CAN_EFF_FLAG | CAN_RTR_FLAG | CAN_ERR_FLAG)) != 0U) ||
        (cf.can_dlc > AUTOCORE_CAN_MAX_DLC)) {
        ctx->rx_drop_count++;
        return AUTOCORE_ERR_INVALID_FRAME;
    }

    memset(out_frame, 0, sizeof(*out_frame));
    out_frame->can_id = (uint16_t)(cf.can_id & CAN_SFF_MASK);
    out_frame->dlc = cf.can_dlc;
    if (cf.can_dlc > 0U) {
        memcpy(out_frame->data, cf.data, cf.can_dlc);
    }
    out_frame->timestamp_us = host_monotonic_us();
    return AUTOCORE_OK;
}

static autocore_status_t socketcan_set_filters(void *raw_ctx,
                                               const autocore_can_filter_t *filters,
                                               size_t count) {
    autocore_socketcan_ctx_t *ctx = (autocore_socketcan_ctx_t *)raw_ctx;
    if ((ctx == NULL) || (ctx->fd < 0)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (count > 16U) {
        return AUTOCORE_ERR_INVALID_ARG;
    }
    if (count == 0U) {
        const struct can_filter accept_all = { .can_id = 0U, .can_mask = 0U };
        return (setsockopt(ctx->fd, SOL_CAN_RAW, CAN_RAW_FILTER,
                           &accept_all, sizeof(accept_all)) == 0)
                   ? AUTOCORE_OK
                   : AUTOCORE_ERR_IO;
    }

    struct can_filter raw_filters[16];
    for (size_t i = 0U; i < count; ++i) {
        raw_filters[i].can_id = (canid_t)(filters[i].id & CAN_SFF_MASK);
        raw_filters[i].can_mask = (canid_t)((filters[i].mask & CAN_SFF_MASK) |
                                            CAN_EFF_FLAG | CAN_RTR_FLAG);
    }
    const socklen_t len = (socklen_t)(count * sizeof(raw_filters[0]));
    return (setsockopt(ctx->fd, SOL_CAN_RAW, CAN_RAW_FILTER, raw_filters, len) == 0)
               ? AUTOCORE_OK
               : AUTOCORE_ERR_IO;
}

static void socketcan_close(void *raw_ctx) {
    autocore_socketcan_ctx_t *ctx = (autocore_socketcan_ctx_t *)raw_ctx;
    if ((ctx != NULL) && (ctx->fd >= 0)) {
        (void)close(ctx->fd);
        ctx->fd = -1;
    }
}

static const autocore_can_ops_t SOCKETCAN_OPS = {
    .send = socketcan_send,
    .recv = socketcan_recv,
    .set_filters = socketcan_set_filters,
    .close = socketcan_close
};

autocore_status_t autocore_socketcan_open(autocore_socketcan_ctx_t *ctx,
                                          const char *ifname,
                                          autocore_bus_id_t bus_id,
                                          bool listen_only,
                                          bool recv_own_msgs,
                                          autocore_can_iface_t *out_iface) {
    if ((ctx == NULL) || (ifname == NULL) || (out_iface == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (bus_id >= AUTOCORE_BUS_COUNT) {
        return AUTOCORE_ERR_INVALID_ARG;
    }

    const int fd = socket(PF_CAN, SOCK_RAW, CAN_RAW);
    if (fd < 0) {
        return AUTOCORE_ERR_IO;
    }

    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    const int n = snprintf(ifr.ifr_name, sizeof(ifr.ifr_name), "%s", ifname);
    if ((n < 0) || ((size_t)n >= sizeof(ifr.ifr_name)) ||
        (ioctl(fd, SIOCGIFINDEX, &ifr) < 0)) {
        (void)close(fd);
        return AUTOCORE_ERR_IO;
    }

    const int own = recv_own_msgs ? 1 : 0;
    if (setsockopt(fd, SOL_CAN_RAW, CAN_RAW_RECV_OWN_MSGS, &own, sizeof(own)) < 0) {
        (void)close(fd);
        return AUTOCORE_ERR_IO;
    }

    const int flags = fcntl(fd, F_GETFL, 0);
    if ((flags < 0) || (fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0)) {
        (void)close(fd);
        return AUTOCORE_ERR_IO;
    }

    struct sockaddr_can addr;
    memset(&addr, 0, sizeof(addr));
    addr.can_family = AF_CAN;
    addr.can_ifindex = ifr.ifr_ifindex;
    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        (void)close(fd);
        return AUTOCORE_ERR_IO;
    }

    ctx->fd = fd;
    ctx->listen_only = listen_only;
    ctx->rx_drop_count = 0U;

    out_iface->ops = &SOCKETCAN_OPS;
    out_iface->ctx = ctx;
    out_iface->bus_id = bus_id;
    out_iface->listen_only = listen_only;
    return AUTOCORE_OK;
}
