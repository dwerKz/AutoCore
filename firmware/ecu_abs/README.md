# ECU_ABS

- **Bus:** Chassis (`vcan1` / bus 1)
- **TX:** `0x080` (`BRAKE_ABS_STATUS`), `0x084` (`WHEEL_SPEEDS`), `0x412` (`HB_ABS`)
- **RX:** `0x7DF` / `0x7E2` (UDS-light; responds on `0x7EA`)
- **Implementation:** `ecu_abs.h`, `ecu_abs.c` (simplified wheel-slip model with brake pressure modulation and per-wheel sensor fault reporting; not a validated production ABS algorithm)
