"""Unix Domain Socket client (Python stdlib only) for the AutoCore C11 simulation IPC plane."""

from __future__ import annotations

import json
import socket
import threading
from typing import Any


class AutoCoreIPCError(RuntimeError):
    """Raised when the AutoCore simulation IPC server is unreachable or returns an error."""


class AutoCoreIPCClient:
    """Thread-safe JSON-Lines client speaking to `autocore_runner --ipc <path>`."""

    def __init__(self, socket_path: str = "/tmp/autocore.sock", timeout_s: float = 2.0) -> None:
        self.socket_path = socket_path
        self.timeout_s = timeout_s
        self._sock: socket.socket | None = None
        self._buf = b""
        self._lock = threading.Lock()

    def connect(self) -> None:
        with self._lock:
            if self._sock is not None:
                return
            sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            sock.settimeout(self.timeout_s)
            try:
                sock.connect(self.socket_path)
            except OSError as exc:
                sock.close()
                raise AutoCoreIPCError(f"Failed to connect to {self.socket_path}: {exc}") from exc
            self._sock = sock
            self._buf = b""

    def close(self) -> None:
        with self._lock:
            if self._sock is not None:
                try:
                    self._sock.close()
                except OSError:
                    pass
                self._sock = None
                self._buf = b""

    def request(self, payload: dict[str, Any]) -> dict[str, Any]:
        line = (json.dumps(payload, separators=(",", ":")) + "\n").encode("utf-8")
        with self._lock:
            if self._sock is None:
                sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                sock.settimeout(self.timeout_s)
                try:
                    sock.connect(self.socket_path)
                except OSError as exc:
                    sock.close()
                    raise AutoCoreIPCError(f"Cannot reach IPC socket {self.socket_path}: {exc}") from exc
                self._sock = sock
                self._buf = b""

            try:
                self._sock.sendall(line)
                while b"\n" not in self._buf:
                    chunk = self._sock.recv(8192)
                    if not chunk:
                        raise AutoCoreIPCError("IPC server closed connection")
                    self._buf += chunk
                raw_line, self._buf = self._buf.split(b"\n", 1)
            except (OSError, AutoCoreIPCError) as exc:
                try:
                    self._sock.close()
                except OSError:
                    pass
                self._sock = None
                self._buf = b""
                raise AutoCoreIPCError(str(exc)) from exc

        try:
            data = json.loads(raw_line.decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError) as exc:
            raise AutoCoreIPCError(f"Malformed IPC JSON response: {exc}") from exc
        if not isinstance(data, dict):
            raise AutoCoreIPCError("IPC response must be a JSON object")
        return data

    def get_telemetry(self) -> dict[str, Any]:
        return self.request({"cmd": "get_telemetry"})

    def step(self, ms: int = 50) -> dict[str, Any]:
        return self.request({"cmd": "step", "ms": int(ms)})

    def pop_events(self, max_events: int = 32) -> list[dict[str, Any]]:
        resp = self.request({"cmd": "pop_events", "max": int(max_events)})
        events = resp.get("events", [])
        return events if isinstance(events, list) else []

    def pause(self) -> dict[str, Any]:
        return self.request({"cmd": "pause"})

    def resume(self) -> dict[str, Any]:
        return self.request({"cmd": "resume"})

    def reset(self) -> dict[str, Any]:
        return self.request({"cmd": "reset"})

    def set_speed(self, multiplier: float) -> dict[str, Any]:
        return self.request({"cmd": "set_speed", "multiplier": float(multiplier)})

    def set_driver(
        self,
        *,
        ignition_on: bool | None = None,
        throttle_pct: float | None = None,
        brake_pct: float | None = None,
        road_friction_mu: float | None = None,
        shift_mode: int | None = None,
        manual_gear: int | None = None,
    ) -> dict[str, Any]:
        msg: dict[str, Any] = {"cmd": "set_driver"}
        if ignition_on is not None:
            msg["ignition_on"] = bool(ignition_on)
        if throttle_pct is not None:
            msg["throttle_pct"] = float(throttle_pct)
        if brake_pct is not None:
            msg["brake_pct"] = float(brake_pct)
        if road_friction_mu is not None:
            msg["road_friction_mu"] = float(road_friction_mu)
        if shift_mode is not None:
            msg["shift_mode"] = int(shift_mode)
        if manual_gear is not None:
            msg["manual_gear"] = int(manual_gear)
        return self.request(msg)

    def inject_fault(self, fault: str) -> dict[str, Any]:
        return self.request({"cmd": "inject_fault", "fault": str(fault)})

    def inject_attack(self, attack: str, ticks: int = 20) -> dict[str, Any]:
        return self.request({"cmd": "inject_attack", "attack": str(attack), "ticks": int(ticks)})

    def load_scenario(self, name: str) -> dict[str, Any]:
        return self.request({"cmd": "load_scenario", "name": str(name)})

    def send_uds(self, req_id: int, sid: int, sub: int = 2, mask: int = 9) -> dict[str, Any]:
        return self.request({
            "cmd": "uds",
            "req_id": int(req_id),
            "sid": int(sid),
            "sub": int(sub),
            "mask": int(mask),
        })
