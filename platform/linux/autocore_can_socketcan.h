#ifndef AUTOCORE_CAN_SOCKETCAN_H
#define AUTOCORE_CAN_SOCKETCAN_H

#include "autocore_can.h"

typedef struct {
    int      fd;
    bool     listen_only;
    uint64_t rx_drop_count;
} autocore_socketcan_ctx_t;

/* Opens a non-blocking RAW SocketCAN handle bound to ifname (e.g. "vcan0"). */
autocore_status_t autocore_socketcan_open(autocore_socketcan_ctx_t *ctx,
                                          const char *ifname,
                                          autocore_bus_id_t bus_id,
                                          bool listen_only,
                                          bool recv_own_msgs,
                                          autocore_can_iface_t *out_iface);

#endif /* AUTOCORE_CAN_SOCKETCAN_H */
