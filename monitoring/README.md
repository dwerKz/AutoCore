# AutoCore Monitoring Dashboard

Live telemetry and control dashboard backed directly by the C11 simulator IPC server. If the simulator IPC socket is not reachable, REST endpoints return HTTP `503` and the WebSocket stream emits `{"connected": false, "telemetry": null}`.

## Components

- `backend/ipc_client.py` - Thread-safe Python stdlib Unix Domain Socket JSON-Lines client talking to `autocore_runner --ipc <path>`.
- `backend/app.py` - FastAPI + WebSocket bridge exposing:
  - `GET /api/health`, `GET /api/scenarios`, `GET /api/telemetry`, `GET /api/events`
  - `POST /api/control/pause`, `/resume`, `/reset`, `/speed`, `/driver`, `/fault`, `/attack`, `/scenario`, `/uds`
  - `WS /ws` - broadcasts live telemetry and up to 30 recent IDS events every `AUTOCORE_WS_POLL_S` (default `0.10 s`)
  - `GET /` - serves `frontend/index.html` and static assets under `/static`
- `frontend/` - Offline HTML + CSS + Vanilla JS (`index.html`, `styles.css`, `app.js`) with no external CDN dependency:
  - Canvas chart (Vehicle Speed `0-180 km/h`, Engine RPM `0-8000 rpm`)
  - Warning lamps (`MIL`, `ABS`, `OVERHEAT`, `COMM TMO`, `TCU LIMP`, `SEC ALERT`, `ABS ACTIVE`)
  - Driver & road sliders (`throttle`, `brake`, `road μ`), scenario selector, fault/attack injectors
  - 6-ECU health & DTC matrix + Gateway forwarding/drop counters
  - UDS-light Single-Frame console (`0x19 0x02 ReadDTC`, `0x14 ClearDTC`, `0x11 0x03 SoftReset`)
  - Live `ECU_SECURITY` IDS event feed

## Running Locally

```bash
# Terminal 1: Simulator
./build-make/autocore_runner --ipc /tmp/autocore.sock --realtime --scenario normal_drive

# Terminal 2: Monitoring server (run from monitoring/backend so `ipc_client` resolves cleanly)
cd monitoring/backend
pip install -r requirements.txt
AUTOCORE_IPC_SOCKET=/tmp/autocore.sock uvicorn app:app --host 0.0.0.0 --port 8000
```

Environment variables:
- `AUTOCORE_IPC_SOCKET` (default `/tmp/autocore.sock`)
- `AUTOCORE_WS_POLL_S` (default `0.10`)
- `AUTOCORE_AUTO_STEP_MS` (default `0`; set e.g. `50` when running `autocore_runner --ipc` without `--realtime` so the WebSocket loop drives simulation time)
