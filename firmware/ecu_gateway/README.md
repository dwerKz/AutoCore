# ECU_GATEWAY

- **Buses:** Powertrain (`vcan0` / bus 0) and Chassis (`vcan1` / bus 1)
- **TX:** `0x414` (`HB_GATEWAY`, local on both buses), forwarded allowlisted frames, `0x7EC` (UDS-light response)
- **RX:** `0x7E4` (UDS-light request on Chassis) plus cross-bus traffic
- **Implementation:** `ecu_gateway.h`, `ecu_gateway.c` (13-route allowlist matching `config/routing_config/gateway_routes.json`, token-bucket rate limiting, local-only blocklist, drop-by-default policy)
