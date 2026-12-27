"""AutoCore FastAPI + WebSocket telemetry bridge.

Connects directly to the live C11 simulation via Unix Domain Socket IPC
(`AUTOCORE_IPC_SOCKET`, default `/tmp/autocore.sock`). If the simulator is not
running, endpoints return HTTP 503 and the WebSocket emits `connected: false`.
"""

from __future__ import annotations

import asyncio
import os
from collections import deque
from pathlib import Path
from typing import Any

from fastapi import FastAPI, HTTPException, WebSocket, WebSocketDisconnect
from fastapi.responses import FileResponse
from fastapi.staticfiles import StaticFiles
from pydantic import BaseModel, Field

from ipc_client import AutoCoreIPCClient, AutoCoreIPCError

IPC_SOCKET_PATH = os.environ.get("AUTOCORE_IPC_SOCKET", "/tmp/autocore.sock")
POLL_INTERVAL_S = float(os.environ.get("AUTOCORE_WS_POLL_S", "0.10"))
AUTO_STEP_MS = int(os.environ.get("AUTOCORE_AUTO_STEP_MS", "0"))

FRONTEND_DIR = Path(__file__).resolve().parent.parent / "frontend"

app = FastAPI(title="AutoCore Monitoring API", version="2.0.0")
client = AutoCoreIPCClient(socket_path=IPC_SOCKET_PATH, timeout_s=1.5)
recent_events: deque[dict[str, Any]] = deque(maxlen=120)

SCENARIOS = [
    "normal_drive",
    "hard_brake_ice",
    "engine_overheat",
    "ecu_comm_loss",
    "flood_attack",
    "replay_attack",
    "spoof_attack",
    "wrong_bus_attack",
    "anomaly_attack",
    "unknown_id_attack",
]


class DriverPayload(BaseModel):
    ignition_on: bool | None = None
    throttle_pct: float | None = Field(default=None, ge=0.0, le=100.0)
    brake_pct: float | None = Field(default=None, ge=0.0, le=100.0)
    road_friction_mu: float | None = Field(default=None, ge=0.15, le=1.0)
    shift_mode: int | None = Field(default=None, ge=0, le=5)
    manual_gear: int | None = Field(default=None, ge=0, le=8)


class SpeedPayload(BaseModel):
    multiplier: float = Field(ge=0.25, le=4.0)


class FaultPayload(BaseModel):
    fault: str


class AttackPayload(BaseModel):
    attack: str
    ticks: int = Field(default=20, ge=1, le=500)


class ScenarioPayload(BaseModel):
    name: str


class UDSPayload(BaseModel):
    req_id: int = Field(default=0x7E0, ge=0x7DF, le=0x7E5)
    sid: int = Field(default=0x19)
    sub: int = Field(default=0x02, ge=0, le=255)
    mask: int = Field(default=0x09, ge=0, le=255)


def _call_ipc(fn: Any, *args: Any, **kwargs: Any) -> dict[str, Any]:
    try:
        return fn(*args, **kwargs)
    except AutoCoreIPCError as exc:
        raise HTTPException(status_code=503, detail=f"AutoCore simulator unavailable: {exc}") from exc


@app.get("/api/health")
def api_health() -> dict[str, Any]:
    try:
        telem = client.get_telemetry()
        return {"connected": True, "socket": IPC_SOCKET_PATH, "sim_time_ms": telem.get("sim_time_ms")}
    except AutoCoreIPCError as exc:
        return {"connected": False, "socket": IPC_SOCKET_PATH, "error": str(exc)}


@app.get("/api/scenarios")
def api_scenarios() -> dict[str, Any]:
    return {"scenarios": SCENARIOS}


@app.get("/api/telemetry")
def api_telemetry() -> dict[str, Any]:
    return _call_ipc(client.get_telemetry)


@app.get("/api/events")
def api_events() -> dict[str, Any]:
    try:
        fresh = client.pop_events(32)
        for ev in fresh:
            recent_events.appendleft(ev)
    except AutoCoreIPCError:
        pass
    return {"events": list(recent_events)}


@app.post("/api/control/pause")
def api_pause() -> dict[str, Any]:
    return _call_ipc(client.pause)


@app.post("/api/control/resume")
def api_resume() -> dict[str, Any]:
    return _call_ipc(client.resume)


@app.post("/api/control/reset")
def api_reset() -> dict[str, Any]:
    recent_events.clear()
    return _call_ipc(client.reset)


@app.post("/api/control/speed")
def api_speed(body: SpeedPayload) -> dict[str, Any]:
    return _call_ipc(client.set_speed, body.multiplier)


@app.post("/api/control/driver")
def api_driver(body: DriverPayload) -> dict[str, Any]:
    return _call_ipc(
        client.set_driver,
        ignition_on=body.ignition_on,
        throttle_pct=body.throttle_pct,
        brake_pct=body.brake_pct,
        road_friction_mu=body.road_friction_mu,
        shift_mode=body.shift_mode,
        manual_gear=body.manual_gear,
    )


@app.post("/api/control/fault")
def api_fault(body: FaultPayload) -> dict[str, Any]:
    return _call_ipc(client.inject_fault, body.fault)


@app.post("/api/control/attack")
def api_attack(body: AttackPayload) -> dict[str, Any]:
    return _call_ipc(client.inject_attack, body.attack, body.ticks)


@app.post("/api/control/scenario")
def api_scenario(body: ScenarioPayload) -> dict[str, Any]:
    if body.name not in SCENARIOS:
        raise HTTPException(status_code=400, detail=f"Unknown scenario: {body.name}")
    recent_events.clear()
    return _call_ipc(client.load_scenario, body.name)


@app.post("/api/control/uds")
def api_uds(body: UDSPayload) -> dict[str, Any]:
    return _call_ipc(client.send_uds, body.req_id, body.sid, body.sub, body.mask)


@app.websocket("/ws")
async def websocket_telemetry(ws: WebSocket) -> None:
    await ws.accept()
    try:
        while True:
            try:
                if AUTO_STEP_MS > 0:
                    telem = client.step(AUTO_STEP_MS)
                else:
                    telem = client.get_telemetry()
                fresh = client.pop_events(32)
                for ev in fresh:
                    recent_events.appendleft(ev)
                await ws.send_json({
                    "connected": True,
                    "telemetry": telem,
                    "events": list(recent_events)[:30],
                })
            except AutoCoreIPCError as exc:
                await ws.send_json({
                    "connected": False,
                    "error": str(exc),
                    "telemetry": None,
                    "events": list(recent_events)[:30],
                })
            await asyncio.sleep(POLL_INTERVAL_S)
    except WebSocketDisconnect:
        return


if FRONTEND_DIR.is_dir():
    app.mount("/static", StaticFiles(directory=str(FRONTEND_DIR)), name="static")

    @app.get("/")
    def serve_index() -> FileResponse:
        return FileResponse(str(FRONTEND_DIR / "index.html"))
