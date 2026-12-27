# ECU_TCU

- **Bus:** Powertrain (`vcan0` / bus 0)
- **TX:** `0x200` (`TRANSMISSION_STATUS`), `0x411` (`HB_TCU`)
- **RX:** `0x100` (`ENGINE_STATUS`), `0x084` (`WHEEL_SPEEDS`), `0x7DF` / `0x7E1` (UDS-light; responds on `0x7E9`)
- **Implementation:** `ecu_tcu.h`, `ecu_tcu.c` (`P/R/N/D/M/LIMP_HOME` modes, downshift over-rev protection, DTC handling)
