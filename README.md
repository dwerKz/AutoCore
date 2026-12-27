# AutoCore - Virtual Automotive ECU Ecosystem

AutoCore is a modular **Embedded C11** automotive ECU ecosystem, dual-bus CAN 2.0A gateway, passive Intrusion Detection System (IDS), fault/attack simulator, and web telemetry dashboard designed to run without physical hardware on Linux (native or WSL2), while keeping firmware APIs structured for a future **ARM Cortex-M + FreeRTOS** port.

> Educational simulation project (not AUTOSAR-compliant, not ISO 26262-certified, not hard real-time on Linux, simplified ABS model). All fault and attack scenarios run on isolated virtual buses (`in-memory` or local `vcan0`/`vcan1`).

## Architecture Overview

| Subsystem | Scope |
|---|---|
| **Common Library (`firmware/common/`)** | C11 types, HAL & CAN transport interfaces, E2E protection (CRC-8 J1850 + alive counter), codec (`0x080-0x500` + UDS-light SF), deterministic in-memory CAN bus, DTC/periodic/comm-monitor helpers |
| **Core ECUs (`firmware/ecu_*/`)** | `ECU_ENGINE`, `ECU_TCU`, `ECU_ABS`, `ECU_DASHBOARD` (state machines, DTC tables, UDS-light SF, stale-data timeouts) |
| **Gateway (`firmware/ecu_gateway/`)** | Dual-bus allowlist (13 routes), token-bucket rate limiting, local-only blocklist, diagnostics |
| **Passive IDS (`firmware/ecu_security/`)** | Listen-only dual-bus IDS detecting flood, replay, spoof/CRC, wrong-bus, unknown ID, anomaly, and comm loss |
| **Simulation & Fault Injection (`simulation/`)** | Decoupled vehicle plant, control plane (`SIM_TICK` / pause / speed), 10 built-in scenarios, `autocore_runner.c` (CLI / JSONL / Unix socket IPC / SocketCAN) |
| **Web Dashboard (`monitoring/`)** | `ipc_client.py` (Python stdlib UDS client), FastAPI + WebSocket bridge (`app.py`), offline HTML/CSS/JS Canvas UI |
| **Tests & Tooling (`testing/`, `docker/`, `scripts/`)** | `test_can_protocol.c` (Unity), `test_system_integration.c` (11/11), ASan+UBSan, `-O2` 60 s benchmark, `CMakeLists.txt`, `Makefile`, Dockerfiles + Compose, GitHub Actions CI |

## Screenshots

### Live Telemetry Dashboard (`normal_drive`)
![AutoCore normal drive dashboard](docs/images/dashboard-normal.png)

### Active IDS Detection & UDS Diagnostics (`wrong_bus` + `overheat`)
![AutoCore IDS alerts and UDS ReadDTC](docs/images/dashboard-ids-uds.png)

### CLI Scenarios (`autocore_runner`)
![AutoCore CLI scenario outputs](docs/images/cli-output.png)

## Repository Layout

- `firmware/common/` - Portable C11 types, HAL & CAN transport interfaces, E2E protection, fixed-size in-memory bus, codecs, shared DTC/periodic/comm-monitor/UDS helpers.
- `firmware/ecu_engine/`, `ecu_transmission/`, `ecu_abs/`, `ecu_dashboard/`, `ecu_gateway/`, `ecu_security/` - Six independent C11 ECU modules.
- `simulation/` - Vehicle plant physics, fault/attack injector, deterministic 10 ms `SIM_TICK` control plane, `autocore_runner.c` (CLI, JSONL, Unix Domain Socket IPC, optional SocketCAN).
- `platform/linux/` - Linux RAW SocketCAN backend (`vcan0` / `vcan1`).
- `platform/stm32_freertos/` - STM32 / FreeRTOS port target notes.
- `protocol/` - Vector-format `autocore.dbc` (18 messages matching the C11 codec).
- `config/` - JSON definitions for buses, ECUs, gateway allowlist routes, and 10 scenarios.
- `monitoring/backend/` - Python stdlib `ipc_client.py` + FastAPI/WebSocket server `app.py`.
- `monitoring/frontend/` - Offline dashboard (`index.html`, `styles.css`, `app.js` with Canvas Speed/RPM chart, 6-ECU matrix, gateway counters, UDS console, IDS feed).
- `testing/unit/` - `test_can_protocol.c` (Unity) and `test_system_integration.c` (standalone C11 unit/integration/security/benchmark suite).
- `docker/` - `Dockerfile.sim`, `Dockerfile.monitoring`, `docker-compose.yml`.
- `scripts/` - `build_and_test.sh`, `validate_configs.py`, `setup_vcan.sh`.
- `docs/` - [Architecture](docs/architecture/ARCHITECTURE.md), [diagrams](docs/architecture/DIAGRAMS.md), [CAN matrix](docs/can_protocol/CAN_MATRIX.md), [ECU design](docs/ecu_design/README.md), [security notes](docs/security/README.md), [protocol tests](docs/testing/PROTOCOL_TESTS.md), [verification report](docs/testing/VERIFICATION.md), and [benchmarks](docs/benchmarks/BENCHMARKS.md) (`docs/images/` holds the README screenshots).

## Quick Start (Linux / WSL2)

```bash
# 1. Validate configs, syntax-check Python backend, build (C11, -Werror, ASan+UBSan), run tests & smoke check
./scripts/build_and_test.sh

# 2. Or use Make directly (works even without CMake)
make all          # builds build-make/autocore_runner and runs test_system_integration (ASan+UBSan)
make runner       # builds build-make/autocore_runner only
make test         # validates configs, runs tests, and py_compile
make bench        # -O2 60 s simulation benchmark

# 3. Run any built-in scenario from CLI
./build-make/autocore_runner --list-scenarios
./build-make/autocore_runner --scenario flood_attack --duration-ms 1000
```

### Live IPC + Web Monitoring Dashboard

```bash
# Terminal 1: Start C11 simulator IPC server (deterministic in-memory bus)
./build-make/autocore_runner --ipc /tmp/autocore.sock --realtime --scenario normal_drive

# Terminal 2: Start FastAPI + WebSocket bridge
cd monitoring/backend
python3 -m venv ~/.venvs/autocore
source ~/.venvs/autocore/bin/activate
pip install -r requirements.txt
AUTOCORE_IPC_SOCKET=/tmp/autocore.sock python -m uvicorn app:app --host 0.0.0.0 --port 8000
```

Then open `http://localhost:8000`. Or launch both services together with Docker Compose:

```bash
cd docker && docker compose up --build
```

## Verification Summary

- Config/DBC validation (`scripts/validate_configs.py`): **18 DBC messages + all JSON configs valid** (RC=0)
- `test_can_protocol` (`CMake` + Unity): **8 unit tests** (CRC-8, E2E, codecs, UDS-light SF, in-memory bus)
- `test_system_integration` (ASan+UBSan & `-O2`): **11/11 passed**
- 60 s simulated stress run (`19,800` CAN frames, `0` false confirmed IDS attacks, `x86_64` WSL2):
  - ASan+UBSan (`build_and_test.sh`): **69.14 ms** (`867.8x` realtime, `286,389 frames/s`)
  - `-O2` Release (`make bench`): **7.46 ms** (`8,046.6x` realtime, `2,655,394 frames/s`)
- Python <-> C11 Unix socket IPC (`ipc_client.py` <-> `autocore_runner --ipc`): **PASSED** (step, pause/freeze, `wrong_bus` attack detection, cross-gateway UDS `0x19 0x02 0x09` -> `0x7E8: 59 02 01 02 17 09`, reset)

See [docs/testing/VERIFICATION.md](docs/testing/VERIFICATION.md) and [docs/benchmarks/BENCHMARKS.md](docs/benchmarks/BENCHMARKS.md) for full details.

## License

MIT License - see [LICENSE](LICENSE).
