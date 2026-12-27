# AutoCore Verification Report

Results below come from running the validation, build, test, CLI, and IPC checks with strict C11 warning flags and AddressSanitizer + UndefinedBehaviorSanitizer enabled.

## Environment

- **Compiler:** `gcc` (`-std=c11 -Wall -Wextra -Wpedantic -Werror -Wconversion -Wsign-conversion -Wshadow -Wstrict-prototypes`)
- **Platform:** `x86_64 Linux` (WSL2)
- **SocketCAN compile flag:** `-DAUTOCORE_WITH_SOCKETCAN` (compiled cleanly, RC=0)

## 1. Config & DBC Validation (`scripts/validate_configs.py`)

- **Command:** `python3 scripts/validate_configs.py`
- **Result:** `RC=0` - `OK: Validated 18 DBC messages and all JSON configs.`

## 2. CAN Protocol Unit Tests (`testing/unit/test_can_protocol.c`)

8 Unity unit tests covering CRC-8 J1850 vectors and ID binding, E2E counter rollover/replay/bitflip, all periodic/event CAN codecs, UDS-light single-frame framing, and in-memory bus arbitration/filtering/listen-only/overflow behavior.

Built via CMake with `ThrowTheSwitch/Unity` (`v2.6.0`, auto-fetched via `FetchContent` or placed under `third_party/unity/`):

```bash
cmake -S . -B build -DAUTOCORE_ENABLE_SANITIZERS=ON -DAUTOCORE_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

## 3. Integration, Fault, Security & Stress Suite (`testing/unit/test_system_integration.c`)

- **`./scripts/build_and_test.sh` (ASan+UBSan):** **11/11 passed** (`69.14 ms`, `867.8x` realtime, `286,389 frames/s`, `false_confirmed=0`)
- **`make test` (ASan+UBSan):** **11/11 passed** (`85.30 ms`, `703.4x` realtime, `232,126 frames/s`, `false_confirmed=0`)
- **`make bench` (`-O2` Release):** **11/11 passed** (`7.46 ms`, `8,046.6x` realtime, `2,655,394 frames/s`, `false_confirmed=0`)

Covered tests:
- `test_normal_drive_and_gateway_routing` (`gw_drop_policy == 84` local-only CH frames over 6 s, `drop_rate == 0`, `sec_confirmed_attacks == 0`, all 6 ECUs `OPERATIONAL`)
- `test_pause_freezes_clock_no_false_timeout`
- `test_abs_ice_braking_and_wheel_sensor_fault`
- `test_engine_overheat_misfire_and_sensor_fault`
- `test_comm_loss_limp_home_and_stale_speed`
- `test_tcu_manual_downshift_protection`
- `test_gateway_allowlist_and_rate_limit`
- `test_security_listen_only_enforcement`
- `test_security_ids_all_attack_scenarios` (`flood_attack`, `replay_attack`, `spoof_attack`, `wrong_bus_attack`, `unknown_id_attack`, `anomaly_attack`, plus `ecu_comm_loss`)
- `test_uds_light_cross_gateway_and_local` (`0x19 0x02 0x09` -> `0x7E8`, `0x14`, `0x11 0x03`, unsupported `0x3E` -> NRC `0x11`)
- `test_benchmark_and_stress_60s_sim` (`gw_drop_policy == 840` over 60 s, `0` false confirmed attacks, `0` timeouts, `0` TX drops)

## 4. CLI Scenarios (`autocore_runner`, ASan+UBSan)

| Scenario | Arg `--duration-ms` | Final `sim_time_ms` | Speed (km/h) | Gear | Lamps | DTCs | GW `drop_policy` / `drop_rate` | IDS `inspected` / `events` / `confirmed` | Max Sev / Last Cat / ID |
|---|---:|---:|---:|---:|---|---:|---|---|---|
| `normal_drive` | 6000 | 6000.0 | 42.85 | 5 | `0x00` | 0 | 84 / 0 | 1980 / 0 / 0 | `NONE` / `NONE` / `0x000` |
| `hard_brake_ice` | 2000 | 5500.0 | 26.31 | 3 | `0x00` | 0 | 78 / 0 | 1816 / 0 / 0 | `NONE` / `NONE` / `0x000` |
| `engine_overheat` | 1500 | 1500.0 | 11.04 | 3 | `0x01` | 1 | 22 / 0 | 496 / 0 / 0 | `NONE` / `NONE` / `0x000` |
| `ecu_comm_loss` | 1000 | 1500.0 | 6.45 | 5 | `0x38` | 3 | 24 / 0 | 446 / 2 / 0 | `MEDIUM` / `COMM_LOSS` / `0x410` |
| `flood_attack` | 1000 | 1400.0 | 7.77 | 3 | `0x20` | 2 | 25 / 175 | 656 / 381 / 378 | `CRITICAL` / `FLOOD` / `0x100` |
| `replay_attack` | 1000 | 1400.0 | 7.77 | 3 | `0x20` | 2 | 23 / 7 | 482 / 28 / 27 | `HIGH` / `FLOOD` / `0x100` |
| `spoof_attack` | 1000 | 1400.0 | 7.77 | 3 | `0x20` | 2 | 23 / 3 | 476 / 15 / 12 | `CRITICAL` / `SPOOF` / `0x100` |
| `wrong_bus_attack` | 1000 | 1400.0 | 7.77 | 3 | `0x20` | 2 | 33 / 0 | 479 / 20 / 20 | `CRITICAL` / `UNAUTH_ID` / `0x100` |
| `anomaly_attack` | 1000 | 1400.0 | 7.77 | 3 | `0x20` | 2 | 23 / 1 | 474 / 11 / 11 | `HIGH` / `REPLAY` / `0x100` |
| `unknown_id_attack` | 1000 | 1400.0 | 6.50 | 3 | `0x20` | 2 | 26 / 0 | 472 / 3 / 3 | `HIGH` / `UNAUTH_ID` / `0x666` |

`hard_brake_ice`, `ecu_comm_loss`, and the attack scenarios run an internal startup ramp inside `autocore_sim_load_scenario()`, so final `sim_time_ms` can exceed `--duration-ms`.

## 5. Python <-> C11 IPC Check

- **`py_compile` (`ipc_client.py`, `app.py`):** `RC=0`.
- **Unix Domain Socket integration (`ipc_client.py` <-> `autocore_runner --ipc`):**
  - Initial speed `0.0` -> after `step(2000)`: `19.17 km/h`, `actual_gear=3`.
  - Pause/freeze: `2000.0 == 2000.0`, `comm_timeout_mask=0`.
  - Injected `wrong_bus` attack (`step(500)`): `frames_inspected=870`, `total_events=82`, `confirmed_attacks=82`, `max_severity=CRITICAL`, `last_category=UNAUTH_ID`, `last_offending_id=0x100`.
  - UDS `0x19 0x02 0x09` to `0x7E0` (after injecting `overheat`): `resp_id='0x7E8'`, `len=6`, `hex='59 02 01 02 17 09'`.
  - Reset: `sim_time_ms=0.0`, `total_dtcs=0`.

## Notes

- Running live `vcan0`/`vcan1` capture requires Linux kernel `vcan` support and `NET_ADMIN` privileges (`sudo ./scripts/setup_vcan.sh up`).
- On Ubuntu/WSL2 with Python 3.12, install `monitoring/backend/requirements.txt` inside a virtual environment (`python3 -m venv ~/.venvs/autocore`).
