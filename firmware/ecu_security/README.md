# ECU_SECURITY

- **Buses:** Passive `listen_only` tap on both Powertrain (`bus 0`) and Chassis (`bus 1`); dedicated TX interface on Chassis for status/summary frames
- **TX:** `0x415` (`HB_SECURITY`), `0x500` (`SECURITY_SUMMARY`), `0x7ED` (UDS-light response)
- **Implementation:** `ecu_security.h`, `ecu_security.c` (passive dual-bus IDS detecting flood, replay, spoof/CRC, wrong-bus, unknown ID, signal anomalies, and comm loss; emits structured events to the control plane)
