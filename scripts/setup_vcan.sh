#!/usr/bin/env bash
set -euo pipefail

ACTION="${1:-up}"
INTERFACES=("vcan0" "vcan1")

if [[ "${ACTION}" == "up" ]]; then
    if ! modprobe vcan; then
        echo "Error: kernel module 'vcan' is not available on this host." >&2
        echo "Use WSL2 with a custom kernel / native Linux, or rely on the in-memory backend." >&2
        exit 1
    fi
    for iface in "${INTERFACES[@]}"; do
        if ! ip link show "${iface}" >/dev/null 2>&1; then
            ip link add dev "${iface}" type vcan
        fi
        ip link set up "${iface}"
    done
    ip -brief link show "${INTERFACES[@]}"
elif [[ "${ACTION}" == "down" ]]; then
    for iface in "${INTERFACES[@]}"; do
        if ip link show "${iface}" >/dev/null 2>&1; then
            ip link delete "${iface}"
        fi
    done
    echo "Removed virtual CAN interfaces."
else
    echo "Usage: sudo $0 [up|down]" >&2
    exit 2
fi
