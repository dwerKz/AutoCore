# Testing Layout

- `unit/test_can_protocol.c` - Unity unit tests for CRC-8 J1850, E2E alive counter, CAN codecs, UDS-light SF framing, and the in-memory bus.
- `unit/test_system_integration.c` - Standalone C11 integration, fault-injection, gateway, security IDS, UDS-light routing, and 60 s stress/benchmark suite.
- `integration/`, `system/`, `stress/`, `fault_injection/`, `security/` - Reserved directories for future split test suites.
