#include "autocore_can_inmem.h"

#include <string.h>

static bool matches_filters(const autocore_inmem_node_t *node, uint16_t can_id) {
    if (node->filter_count == 0U) {
        return true;
    }
    for (size_t i = 0U; i < node->filter_count; ++i) {
        const autocore_can_filter_t *f = &node->filters[i];
        if ((can_id & f->mask) == (f->id & f->mask)) {
            return true;
        }
    }
    return false;
}

static autocore_status_t inmem_send(void *ctx, const autocore_can_frame_t *frame) {
    autocore_inmem_node_t *node = (autocore_inmem_node_t *)ctx;
    if ((node == NULL) || (!node->active) || (node->bus == NULL) || (frame == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (node->listen_only) {
        return AUTOCORE_ERR_PERMISSION;
    }
    if ((frame->can_id > AUTOCORE_CAN_MAX_STD_ID) || (frame->dlc > AUTOCORE_CAN_MAX_DLC)) {
        return AUTOCORE_ERR_INVALID_FRAME;
    }

    autocore_inmem_bus_t *bus = node->bus;
    for (size_t i = 0U; i < AUTOCORE_INMEM_TX_QUEUE_SIZE; ++i) {
        if (!bus->tx_queue[i].used) {
            autocore_inmem_tx_slot_t *slot = &bus->tx_queue[i];
            slot->used = true;
            slot->frame = *frame;
            slot->frame.timestamp_us = bus->now_us;
            slot->bus_id = node->bus_id;
            slot->sender_slot = node->slot;
            slot->enqueue_seq = bus->next_seq++;
            bus->tx_count++;
            node->tx_accepted_count++;
            return AUTOCORE_OK;
        }
    }

    bus->tx_drop_count++;
    return AUTOCORE_ERR_QUEUE_FULL;
}

static autocore_status_t inmem_recv(void *ctx, autocore_can_frame_t *out_frame) {
    autocore_inmem_node_t *node = (autocore_inmem_node_t *)ctx;
    if ((node == NULL) || (!node->active) || (out_frame == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (node->rx_count == 0U) {
        return AUTOCORE_ERR_EMPTY;
    }

    *out_frame = node->rx_ring[node->rx_head];
    node->rx_head = (node->rx_head + 1U) % AUTOCORE_INMEM_RX_QUEUE_SIZE;
    node->rx_count--;
    return AUTOCORE_OK;
}

static autocore_status_t inmem_set_filters(void *ctx,
                                           const autocore_can_filter_t *filters,
                                           size_t count) {
    autocore_inmem_node_t *node = (autocore_inmem_node_t *)ctx;
    if ((node == NULL) || (!node->active)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (count > AUTOCORE_INMEM_MAX_FILTERS) {
        return AUTOCORE_ERR_INVALID_ARG;
    }
    for (size_t i = 0U; i < count; ++i) {
        node->filters[i].id = (uint16_t)(filters[i].id & AUTOCORE_CAN_MAX_STD_ID);
        node->filters[i].mask = (uint16_t)(filters[i].mask & AUTOCORE_CAN_MAX_STD_ID);
    }
    node->filter_count = count;
    return AUTOCORE_OK;
}

static void inmem_close(void *ctx) {
    autocore_inmem_node_t *node = (autocore_inmem_node_t *)ctx;
    if (node != NULL) {
        node->active = false;
        node->rx_head = 0U;
        node->rx_tail = 0U;
        node->rx_count = 0U;
        node->filter_count = 0U;
    }
}

static const autocore_can_ops_t INMEM_OPS = {
    .send = inmem_send,
    .recv = inmem_recv,
    .set_filters = inmem_set_filters,
    .close = inmem_close
};

void autocore_inmem_bus_init(autocore_inmem_bus_t *bus) {
    if (bus != NULL) {
        memset(bus, 0, sizeof(*bus));
    }
}

void autocore_inmem_bus_set_time(autocore_inmem_bus_t *bus, autocore_time_us_t now_us) {
    if (bus != NULL) {
        bus->now_us = now_us;
    }
}

autocore_status_t autocore_inmem_attach(autocore_inmem_bus_t *bus,
                                        autocore_ecu_id_t ecu_id,
                                        autocore_bus_id_t bus_id,
                                        bool listen_only,
                                        bool loopback,
                                        autocore_can_iface_t *out_iface) {
    if ((bus == NULL) || (out_iface == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if ((bus_id >= AUTOCORE_BUS_COUNT) || (ecu_id >= AUTOCORE_ECU_COUNT)) {
        return AUTOCORE_ERR_INVALID_ARG;
    }
    if (bus->node_count >= AUTOCORE_INMEM_MAX_NODES) {
        return AUTOCORE_ERR_QUEUE_FULL;
    }

    const size_t slot = bus->node_count++;
    autocore_inmem_node_t *node = &bus->nodes[slot];
    memset(node, 0, sizeof(*node));
    node->active = true;
    node->bus = bus;
    node->ecu_id = ecu_id;
    node->bus_id = bus_id;
    node->slot = slot;
    node->listen_only = listen_only;
    node->loopback = loopback;

    out_iface->ops = &INMEM_OPS;
    out_iface->ctx = node;
    out_iface->bus_id = bus_id;
    out_iface->listen_only = listen_only;
    return AUTOCORE_OK;
}

autocore_status_t autocore_inmem_dispatch_one(autocore_inmem_bus_t *bus) {
    if (bus == NULL) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    if (bus->tx_count == 0U) {
        return AUTOCORE_ERR_EMPTY;
    }

    size_t best_idx = AUTOCORE_INMEM_TX_QUEUE_SIZE;
    for (size_t i = 0U; i < AUTOCORE_INMEM_TX_QUEUE_SIZE; ++i) {
        if (!bus->tx_queue[i].used) {
            continue;
        }
        if (best_idx == AUTOCORE_INMEM_TX_QUEUE_SIZE) {
            best_idx = i;
            continue;
        }
        const autocore_inmem_tx_slot_t *cand = &bus->tx_queue[i];
        const autocore_inmem_tx_slot_t *best = &bus->tx_queue[best_idx];
        if ((cand->frame.can_id < best->frame.can_id) ||
            ((cand->frame.can_id == best->frame.can_id) && (cand->enqueue_seq < best->enqueue_seq))) {
            best_idx = i;
        }
    }

    const autocore_inmem_tx_slot_t winner = bus->tx_queue[best_idx];
    bus->tx_queue[best_idx].used = false;
    bus->tx_count--;
    bus->dispatched_count++;

    for (size_t i = 0U; i < bus->node_count; ++i) {
        autocore_inmem_node_t *rx = &bus->nodes[i];
        if ((!rx->active) || (rx->bus_id != winner.bus_id)) {
            continue;
        }
        if ((rx->slot == winner.sender_slot) && (!rx->loopback)) {
            continue;
        }
        if (!matches_filters(rx, winner.frame.can_id)) {
            continue;
        }
        if (rx->rx_count >= AUTOCORE_INMEM_RX_QUEUE_SIZE) {
            rx->rx_drop_count++;
            continue;
        }
        rx->rx_ring[rx->rx_tail] = winner.frame;
        rx->rx_tail = (rx->rx_tail + 1U) % AUTOCORE_INMEM_RX_QUEUE_SIZE;
        rx->rx_count++;
    }

    return AUTOCORE_OK;
}

size_t autocore_inmem_dispatch_all(autocore_inmem_bus_t *bus, size_t max_frames) {
    if (bus == NULL) {
        return 0U;
    }
    size_t dispatched = 0U;
    while (dispatched < max_frames) {
        if (autocore_inmem_dispatch_one(bus) != AUTOCORE_OK) {
            break;
        }
        dispatched++;
    }
    return dispatched;
}

autocore_status_t autocore_inmem_node_stats(const autocore_can_iface_t *iface,
                                            uint64_t *out_rx_dropped,
                                            uint64_t *out_tx_accepted) {
    if ((iface == NULL) || (iface->ctx == NULL)) {
        return AUTOCORE_ERR_NULL_PTR;
    }
    const autocore_inmem_node_t *node = (const autocore_inmem_node_t *)iface->ctx;
    if (out_rx_dropped != NULL) {
        *out_rx_dropped = node->rx_drop_count;
    }
    if (out_tx_accepted != NULL) {
        *out_tx_accepted = node->tx_accepted_count;
    }
    return AUTOCORE_OK;
}
