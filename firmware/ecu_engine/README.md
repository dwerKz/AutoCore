# ECU_ENGINE

- **Bus:** Powertrain (`vcan0` / bus 0)
- **TX:** `0x100` (`ENGINE_STATUS`), `0x104` (`ENGINE_THERMAL_FUEL`), `0x410` (`HB_ENGINE`)
- **RX:** `0x200` (`TRANSMISSION_STATUS`), `0x7DF` / `0x7E0` (UDS-light; responds on `0x7E8`)
- **Implementation:** `ecu_engine.h`, `ecu_engine.c` (state machine, overheat hysteresis, limiter, fault/DTC handling)
