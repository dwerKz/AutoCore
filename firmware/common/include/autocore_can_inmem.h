#ifndef AUTOCORE_CAN_INMEM_H
#define AUTOCORE_CAN_INMEM_H

#include "autocore_can.h"

#define AUTOCORE_INMEM_MAX_NODES      16U
#define AUTOCORE_INMEM_TX_QUEUE_SIZE  64U
#define AUTOCORE_INMEM_RX_QUEUE_SIZE  64U
#define AUTOCORE_INMEM_MAX_FILTERS    16U

typedef struct autocore_inmem_bus autocore_inmem_bus_t;

typedef struct {
    bool                 used;
    autocore_can_frame_t frame;
    autocore_bus_id_t    bus_id;
    size_t               sender_slot;
    uint64_t             enqueue_seq;
} autocore_inmem_tx_slot_t;

typedef struct {
    bool                  active;
    autocore_inmem_bus_t *bus;
    autocore_ecu_id_t     ecu_id;
    autocore_bus_id_t     bus_id;
    size_t                slot;
    bool                  listen_only;
    bool                  loopback;
    autocore_can_filter_t filters[AUTOCORE_INMEM_MAX_FILTERS];
    size_t                filter_count;
    autocore_can_frame_t  rx_ring[AUTOCORE_INMEM_RX_QUEUE_SIZE];
    size_t                rx_head;
    size_t                rx_tail;
    size_t                rx_count;
    uint64_t              rx_drop_count;
    uint64_t              tx_accepted_count;
} autocore_inmem_node_t;

/*
 * Deterministic single-threaded virtual CAN bus (zero dynamic allocation).
 * Models logical 11-bit ID arbitration priority at dispatch boundaries with
 * FIFO tie-breaking; does NOT model physical bit timing or bit stuffing.
 */
struct autocore_inmem_bus {
    autocore_inmem_tx_slot_t tx_queue[AUTOCORE_INMEM_TX_QUEUE_SIZE];
    size_t                   tx_count;
    autocore_inmem_node_t    nodes[AUTOCORE_INMEM_MAX_NODES];
    size_t                   node_count;
    uint64_t                 next_seq;
    autocore_time_us_t       now_us;
    uint64_t                 dispatched_count;
    uint64_t                 tx_drop_count;
};

void autocore_inmem_bus_init(autocore_inmem_bus_t *bus);
void autocore_inmem_bus_set_time(autocore_inmem_bus_t *bus, autocore_time_us_t now_us);

/* Ownership: bus must outlive every attached autocore_can_iface_t. */
autocore_status_t autocore_inmem_attach(autocore_inmem_bus_t *bus,
                                        autocore_ecu_id_t ecu_id,
                                        autocore_bus_id_t bus_id,
                                        bool listen_only,
                                        bool loopback,
                                        autocore_can_iface_t *out_iface);

autocore_status_t autocore_inmem_dispatch_one(autocore_inmem_bus_t *bus);
size_t autocore_inmem_dispatch_all(autocore_inmem_bus_t *bus, size_t max_frames);

autocore_status_t autocore_inmem_node_stats(const autocore_can_iface_t *iface,
                                            uint64_t *out_rx_dropped,
                                            uint64_t *out_tx_accepted);

#endif /* AUTOCORE_CAN_INMEM_H */
