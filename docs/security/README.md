# Security Architecture & Passive IDS (`ECU_SECURITY`)

Classical CAN 2.0A provides no cryptographic authentication, sender identity, or native freshness guarantee. AutoCore combines three layers on its isolated virtual dual-bus network:

1. **E2E Protection:** Alive counter + ID-bound CRC-8 J1850 on safety/status/heartbeat frames.
2. **Domain Isolation & Gateway Enforcement:** Powertrain and Chassis buses separated by `ECU_GATEWAY` (13 allowlisted routes, per-ID token-bucket rate limiting, local-only blocklist, drop-by-default).
3. **Passive Dual-Bus IDS (`ECU_SECURITY`):** Rejects non-`listen_only` bus taps (`AUTOCORE_ERR_PERMISSION`) and correlates events across both buses using a 64-entry event ring buffer and 20 tracked ID policy slots.

## Per-ID IDS Policies (`SEC_POLICIES` in `ecu_security.c`)

| CAN ID | Native Bus | Nominal Period | Min Interval | Max / 200 ms | Timeout | E2E | Comm Check |
|---|---|---|---|---|---|---|---|
| `0x080` | CH (`1`) | 20 ms | 6 ms | 18 | 120 ms | Yes | Yes |
| `0x084` | CH (`1`) | 20 ms | 6 ms | 18 | 120 ms | Yes | Yes |
| `0x100` | PT (`0`) | 50 ms | 18 ms | 9 | 250 ms | Yes | Yes |
| `0x104` | PT (`0`) | 500 ms | 180 ms | 3 | 1800 ms | Yes | Yes |
| `0x200` | PT (`0`) | 50 ms | 18 ms | 9 | 250 ms | Yes | Yes |
| `0x400` | CH (`1`) | 200 ms | 60 ms | 4 | 800 ms | Yes | Yes |
| `0x410` | PT (`0`) | 250 ms | 80 ms | 4 | 900 ms | Yes | Yes |
| `0x411` | PT (`0`) | 250 ms | 80 ms | 4 | 900 ms | Yes | Yes |
| `0x412` | CH (`1`) | 250 ms | 80 ms | 4 | 900 ms | Yes | Yes |
| `0x413` | CH (`1`) | 250 ms | 80 ms | 4 | 900 ms | Yes | Yes |
| `0x414` | BOTH (`2`) | 250 ms | 80 ms | 4 | 900 ms | Yes | Yes |
| `0x415` | CH (`1`) | 250 ms | 80 ms | 4 | 900 ms | Yes | No |
| `0x500` | CH (`1`) | 1000 ms | 50 ms | 6 | 3500 ms | Yes | No |

Local-only Chassis IDs (`0x400`, `0x413`, `0x415`, `0x500`) and Chassis-only diagnostic IDs (`0x7E2-0x7E5`, `0x7EA-0x7ED`) appearing on Powertrain are classified as `ID_ROLE_FORBIDDEN`.

## Event Sub-Codes (`ecu_security.h`)

| Code | Name | Category / Trigger |
|---|---|---|
| `1` | `ECU_SEC_DET_UNKNOWN_ID` | Unrecognized CAN ID (`UNAUTH_ID`) |
| `2` | `ECU_SEC_DET_WRONG_BUS` | Forbidden message observed on wrong bus (`UNAUTH_ID`) |
| `3` | `ECU_SEC_DET_GW_BYPASS` | Cross-bus frame bypassing gateway (`UNAUTH_ID`) |
| `4` / `5` | `ECU_SEC_DET_FLOOD_RATE` / `FLOOD_BUS` | Per-ID or bus-wide rate burst (`FLOOD`) |
| `6` | `ECU_SEC_DET_REPLAY_DUP` | Duplicate/replayed E2E frame (`REPLAY`) |
| `7` / `8` | `ECU_SEC_DET_SEQ_JUMP` / `SEQ_LOST` | Alive-counter discontinuity / drop (`SPOOF` / `ANOMALY`) |
| `9` | `ECU_SEC_DET_CRC_ERROR` | CRC-8 J1850 mismatch (`SPOOF`) |
| `10` / `11` / `12` | `SIGNAL_RANGE` / `SIGNAL_JUMP` / `WHEEL_MISMATCH` | Signal plausibility violation (`ANOMALY`) |
| `13` | `ECU_SEC_DET_COMM_LOSS` | Missing periodic ID past timeout (`COMM_LOSS`) |

All attack scenarios run inside isolated virtual buses (`in-memory` or local `vcan0`/`vcan1`).
