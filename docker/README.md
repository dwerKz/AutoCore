# Docker Deployment

The Compose stack runs two services sharing a Unix Domain Socket volume (`/ipc/autocore.sock`) using the deterministic **in-memory CAN backend** by default (no kernel module or privileged mode required):

1. `autocore-sim`: C11 Release build of `autocore_runner` running `--ipc /ipc/autocore.sock --realtime --scenario normal_drive`.
2. `autocore-monitoring`: FastAPI + WebSocket bridge (`monitoring/backend/app.py`) serving the offline dashboard UI (`monitoring/frontend/`) on `http://localhost:8000`.

## Quick Start

```bash
cd docker
docker compose up --build
```

Open `http://localhost:8000` in your browser, or query the REST health endpoint:

```bash
curl http://localhost:8000/api/health
```

To run the simulator in step-on-demand mode instead of `--realtime`, override `command` without `--realtime` and set `AUTOCORE_AUTO_STEP_MS: "50"` on `autocore-monitoring`.

## Optional Linux `vcan` (SocketCAN) Mode

`autocore_runner` is compiled with `-DAUTOCORE_WITH_SOCKETCAN` inside `Dockerfile.sim`. Using virtual CAN interfaces (`vcan0` / `vcan1`) from a container requires host-kernel `vcan` module support and running the container with `network_mode: host` and `cap_add: [NET_ADMIN]` after running `sudo ./scripts/setup_vcan.sh up` on the host. This is optional and not enabled in the default Compose file.
