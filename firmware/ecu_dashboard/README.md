# ECU_DASHBOARD

- **Bus:** Chassis (`vcan1` / bus 1)
- **TX:** `0x400` (`DASHBOARD_STATUS`), `0x413` (`HB_DASHBOARD`)
- **RX:** `0x080`, `0x084`, `0x100`, `0x104`, `0x200`, `0x410-0x415`, `0x500`, `0x7DF` / `0x7E3` (UDS-light; responds on `0x7EB`)
- **Implementation:** `ecu_dashboard.h`, `ecu_dashboard.c` (tracks peer timeouts and flags stale/missing wheel speed as `SNA` instead of holding old values)
