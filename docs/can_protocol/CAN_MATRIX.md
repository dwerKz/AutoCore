# AutoCore CAN 2.0A Signal Matrix

- **Format:** Standard 11-bit IDs, DLC <= 8, Intel / Little-Endian (`@1+`).
- **E2E Protection:** `Byte 6 [3:0] = alive_counter (0..15)`, `Byte 7 = crc8 (SAE J1850, poly=0x1D, init=0xFF, xorout=0xFF)` over `[can_id_lo, can_id_hi, data[0..6]]`.
- **SNA Sentinels:** `0xFF` (`uint8`), `0xFFF` (`uint12`), `0xFFFF` (`uint16`).
- **Arbitration Priority:** `0x080-0x0FF` (ABS/Brake) > `0x100-0x1FF` (Engine) > `0x200-0x2FF` (Transmission) > `0x400-0x4FF` (Dashboard/Heartbeats) > `0x500` (Security Summary) > `0x7DF/0x7E0-0x7ED` (UDS-light).

## Messages

| CAN ID | Name | Sender | Native Bus | Gateway Forward | Period | Timeout |
|---|---|---|---|---|---:|---:|
| `0x080` | `BRAKE_ABS_STATUS` | `ECU_ABS` | Chassis | Yes -> Powertrain (max 75 Hz) | 20 ms | 60 ms |
| `0x084` | `WHEEL_SPEEDS` | `ECU_ABS` | Chassis | Yes -> Powertrain (max 75 Hz) | 20 ms | 60 ms |
| `0x100` | `ENGINE_STATUS` | `ECU_ENGINE` | Powertrain | Yes -> Chassis (max 30 Hz) | 50 ms | 150 ms |
| `0x104` | `ENGINE_THERMAL_FUEL` | `ECU_ENGINE` | Powertrain | Yes -> Chassis (max 3 Hz) | 500 ms | 1500 ms |
| `0x200` | `TRANSMISSION_STATUS` | `ECU_TCU` | Powertrain | Yes -> Chassis (max 30 Hz) | 50 ms | 150 ms |
| `0x400` | `DASHBOARD_STATUS` | `ECU_DASHBOARD` | Chassis | Blocked | 200 ms | 600 ms |
| `0x410` | `HB_ENGINE` | `ECU_ENGINE` | Powertrain | Yes -> Chassis (max 6 Hz) | 250 ms | 750 ms |
| `0x411` | `HB_TCU` | `ECU_TCU` | Powertrain | Yes -> Chassis (max 6 Hz) | 250 ms | 750 ms |
| `0x412` | `HB_ABS` | `ECU_ABS` | Chassis | Yes -> Powertrain (max 6 Hz) | 250 ms | 750 ms |
| `0x413` | `HB_DASHBOARD` | `ECU_DASHBOARD` | Chassis | Blocked | 250 ms | 750 ms |
| `0x414` | `HB_GATEWAY` | `ECU_GATEWAY` | Both (local) | Blocked | 250 ms | 750 ms |
| `0x415` | `HB_SECURITY` | `ECU_SECURITY` | Chassis | Blocked | 250 ms | 750 ms |
| `0x500` | `SECURITY_SUMMARY` | `ECU_SECURITY` | Chassis | Blocked | Event / 1000 ms | 3000 ms |
| `0x7DF` | `UDS_FUNC_REQ` | Tester | Chassis | Yes -> Powertrain (max 20 Hz) | On-demand | - |
| `0x7E0`/`0x7E8` | `UDS_ENGINE_REQ/RESP` | Tester / Engine | Chassis <-> Powertrain | Yes | On-demand | 1000 ms |
| `0x7E1`/`0x7E9` | `UDS_TCU_REQ/RESP` | Tester / TCU | Chassis <-> Powertrain | Yes | On-demand | 1000 ms |
| `0x7E2`-`0x7E5` / `0x7EA`-`0x7ED` | Local UDS Diagnostics | Tester / ECUs | Chassis / Local | Blocked | On-demand | 1000 ms |

## Design Note on `0x084 WHEEL_SPEEDS`
Packing all four wheel speeds into 12-bit unsigned fields (`0.1 km/h/bit`, `0.0..300.0 km/h`, `0xFFF = SNA`) takes 6 bytes instead of four separate CAN frames (`0x300-0x303`), cutting bus load by ~75% while retaining `alive_counter` and `crc8`.

## UDS-light Single-Frame Subset (DLC=8, padding `0xAA`)
- `Byte 0`: PCI = `0x0N` (`1 <= N <= 7`). Multi-frame ISO-TP (`PCI >= 0x10`) returns `AUTOCORE_ERR_NOT_SUPPORTED`.
- `0x11 [0x01|0x03]` -> `0x51 [subFunc]` (ECUReset)
- `0x14 FF FF FF` -> `0x54` (ClearDTC)
- `0x19 0x02 [mask]` -> `0x59 0x02 [avail] [dtc_hi] [dtc_lo] [status]` (ReadDTC)
- Negative response: `0x03 0x7F [SID] [NRC]`

Bit layouts and enum tables are defined in `protocol/autocore.dbc` and validated by `scripts/validate_configs.py`.
