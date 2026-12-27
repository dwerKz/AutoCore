# ECU Design Notes

All six ECUs are implemented in portable C11 using common helpers from `firmware/common/include/autocore_ecu_common.h` (fixed-size 16-entry DTC table, periodic TX scheduler, RX timeout monitor, and ISO 14229-inspired UDS-light single-frame handler supporting `0x11` ECUReset, `0x14` ClearDiagnosticInformation, `0x19` ReadDTCInformation, and NRC `0x11`/`0x12`/`0x13`).

## 1. `ECU_ENGINE` (`firmware/ecu_engine/ecu_engine.{h,c}`) - Powertrain Bus
- **IDs:** HB `0x410` (250 ms), UDS `0x7E0`/`0x7E8`, Status `0x100`, Thermal `0x104`.
- **States:** `OFF`, `IDLE`, `ACCEL`, `CRUISE`, `DECEL`, `LIMITER` (`>= 6800 rpm`, raw `27200U`), `OVERHEAT` (`>= 115 °C`, raw `155U`, hysteresis recovery at `105 °C` / raw `145U`), `FAULT`.
- **Fault masks / DTCs:** Overheat (`0x0217`), Sensor fault (`0x0100`), Misfire (`0x0300`), TCU comm timeout (`0xC101`).

## 2. `ECU_TCU` (`firmware/ecu_transmission/ecu_tcu.{h,c}`) - Powertrain Bus
- **IDs:** HB `0x411` (250 ms), UDS `0x7E1`/`0x7E9`, Status `0x200`.
- **Modes:** `P`, `R`, `N`, `D`, `M`, `LIMP_HOME` (entered on Engine comm loss or injected limp fault).
- **Protection:** Manual downshift over-rev protection estimates post-shift RPM via `(speed_x10 * 37 * gear_ratio_x100) / 1168` and rejects shifts above `7000 rpm`, latching DTC `0x0730`.
- **DTCs:** Shift rejected (`0x0730`), Engine comm loss (`0xC100`), ABS comm loss (`0xC121`), Limp mode (`0x0700`).

## 3. `ECU_ABS` (`firmware/ecu_abs/ecu_abs.{h,c}`) - Chassis Bus
- **IDs:** HB `0x412` (250 ms), UDS `0x7E2`/`0x7EA`, Brake/ABS `0x080` (20 ms), Wheel speeds `0x084` (20 ms).
- **Model:** Simplified slip/lock detection per wheel (`FL`, `FR`, `RL`, `RR`) with release-phase brake pressure modulation; simplified slip model for simulation (not a production ABS controller).
- **Faults / DTCs:** Individual wheel sensor faults report `AUTOCORE_SNA_U12`, raise ABS warning lamp, degrade ECU health, and latch DTCs `0x5035` (FL), `0x5040` (FR), `0x5045` (RL), `0x5050` (RR).

## 4. `ECU_DASHBOARD` (`firmware/ecu_dashboard/ecu_dashboard.{h,c}`) - Chassis Bus
- **IDs:** HB `0x413` (250 ms), UDS `0x7E3`/`0x7EB`, Status `0x400`.
- **Monitoring:** Tracks Engine (`0x01`), TCU (`0x02`), ABS (`0x04`), and Security (`0x08`) timeouts; reports `AUTOCORE_SNA_U16` for displayed speed when wheel data is stale or ABS times out.
- **Warning lamps:** `MIL (0x01)`, `ABS (0x02)`, `OVERHEAT (0x04)`, `COMM_TIMEOUT (0x08)`, `TCU_DEGRADED (0x10)`, `SECURITY (0x20)`.
- **DTC:** Comm timeout (`0xC140`).

## 5. `ECU_GATEWAY` (`firmware/ecu_gateway/ecu_gateway.{h,c}`) - Both Buses
- **IDs:** HB `0x414` (250 ms on both buses), UDS `0x7E4`/`0x7EC` (Chassis).
- **Default Policy:** Drop-by-default with **13 allowlisted routes** (`0x080`, `0x084`, `0x100`, `0x104`, `0x200`, `0x410`, `0x411`, `0x412`, `0x7DF`, `0x7E0`, `0x7E1`, `0x7E8`, `0x7E9`) and per-route token-bucket rate limiting (`3`-`75 Hz`).
- **Local-Only Blocklist:** `0x400`, `0x413`, `0x414`, `0x415`, `0x500` never cross buses. Non-`0x414` Chassis frames observed by the gateway increment `dropped_policy` (14 frames/s in nominal operation: `0x400` @ 5 Hz + `0x413` @ 4 Hz + `0x415` @ 4 Hz + `0x500` @ 1 Hz = `84` in 6 s, `840` in 60 s) without tripping `ECU_GW_DTC_BLOCKED_STORM`. Unlisted IDs increment `dropped_policy` and latch `0xC402` once `dropped_policy >= 10`.
- **Other DTCs:** Rate limit exceeded (`0xC401`), Malformed ID/DLC (`0xC403`).

## 6. `ECU_SECURITY` (`firmware/ecu_security/ecu_security.{h,c}`) - Passive Tap (Both Buses) + TX Summary (Chassis)
- **IDs:** HB `0x415` (250 ms), Security Summary `0x500` (1000 ms) via dedicated TX Chassis interface.
- **Enforcement:** `ecu_security_init()` returns `AUTOCORE_ERR_PERMISSION` if either tap interface is not opened in `listen_only` mode.
- **DTCs:** Attack detected (`0xC500`), Comm loss (`0xC501`).
- See [docs/security/README.md](../security/README.md) for IDS policies and event codes.
