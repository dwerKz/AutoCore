#!/usr/bin/env python3
"""Validate AutoCore JSON configs and DBC bit layout consistency."""

import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def validate_dbc(dbc_path: Path) -> set[int]:
    text = dbc_path.read_text(encoding="utf-8")
    msg_re = re.compile(r"^BO_\s+(\d+)\s+(\w+):\s+(\d+)\s+(\w+)\s*$")
    sig_re = re.compile(
        r"^\s+SG_\s+(\w+)\s*:\s*(\d+)\|(\d+)@([01])([+-])\s+"
        r"\(([^,]+),([^)]+)\)\s+\[([^|]+)\|([^\]]+)\]\s+\"([^\"]*)\"\s+(\S+)\s*$"
    )

    msg_ids: set[int] = set()
    current_msg = None
    used_bits: list[tuple[str, int, int]] = []

    def flush():
        nonlocal current_msg, used_bits
        if current_msg is None:
            return
        mid, mname, dlc = current_msg
        max_bits = dlc * 8
        occupied: dict[int, str] = {}
        for sname, start, length in used_bits:
            if start + length > max_bits:
                raise ValueError(f"{mname} (0x{mid:X}): signal {sname} exceeds DLC={dlc} ({start}+{length}>{max_bits})")
            for b in range(start, start + length):
                if b in occupied:
                    raise ValueError(f"{mname} (0x{mid:X}): bit {b} overlap between {occupied[b]} and {sname}")
                occupied[b] = sname
        current_msg = None
        used_bits = []

    for line in text.splitlines():
        m = msg_re.match(line)
        if m:
            flush()
            mid, mname, dlc_s, _tx = m.groups()
            can_id = int(mid)
            dlc = int(dlc_s)
            if not (0 <= can_id <= 0x7FF):
                raise ValueError(f"Non-11-bit CAN ID in DBC: 0x{can_id:X}")
            if not (0 <= dlc <= 8):
                raise ValueError(f"Invalid DLC={dlc} for {mname}")
            if can_id in msg_ids:
                raise ValueError(f"Duplicate CAN ID in DBC: 0x{can_id:X}")
            msg_ids.add(can_id)
            current_msg = (can_id, mname, dlc)
            continue

        s = sig_re.match(line)
        if s:
            if current_msg is None:
                raise ValueError(f"Signal outside message: {line}")
            sname, start_s, len_s, byte_order = s.group(1), s.group(2), s.group(3), s.group(4)
            if byte_order != "1":
                raise ValueError(f"Expected Intel little-endian (@1) for {sname}")
            used_bits.append((sname, int(start_s), int(len_s)))

    flush()
    if not msg_ids:
        raise ValueError("DBC contains zero messages")
    return msg_ids


def validate_json_configs(dbc_ids: set[int]) -> None:
    buses = json.loads((ROOT / "config/can_config/buses.json").read_text(encoding="utf-8"))
    ecus = json.loads((ROOT / "config/ecu_config/ecus.json").read_text(encoding="utf-8"))
    routes = json.loads((ROOT / "config/routing_config/gateway_routes.json").read_text(encoding="utf-8"))

    bus_names = {b["name"] for b in buses["buses"]}
    assert bus_names == {"powertrain", "chassis"}, f"Unexpected buses: {bus_names}"

    ecu_names = {e["name"] for e in ecus["ecus"]}
    expected_ecus = {
        "ECU_ENGINE", "ECU_TCU", "ECU_ABS",
        "ECU_DASHBOARD", "ECU_GATEWAY", "ECU_SECURITY",
    }
    assert ecu_names == expected_ecus, f"Unexpected ECUs: {ecu_names}"

    for e in ecus["ecus"]:
        hb_id = int(e["heartbeat_id"], 16)
        if hb_id not in dbc_ids:
            raise ValueError(f"Heartbeat ID {e['heartbeat_id']} for {e['name']} missing from DBC")

    for r in routes["allowlist"]:
        can_id = int(r["can_id"], 16)
        if can_id not in dbc_ids:
            raise ValueError(f"Routed ID {r['can_id']} missing from DBC")
        if r["src_bus"] not in bus_names or r["dst_bus"] not in bus_names or r["src_bus"] == r["dst_bus"]:
            raise ValueError(f"Invalid route bus pair for {r['can_id']}")
        if r["max_rate_hz"] <= 0:
            raise ValueError(f"Invalid max_rate_hz for {r['can_id']}")

    for blocked in routes["explicit_blocklist"]:
        can_id = int(blocked["can_id"], 16)
        if can_id not in dbc_ids:
            raise ValueError(f"Blocklisted ID {blocked['can_id']} missing from DBC")


def main() -> int:
    dbc_ids = validate_dbc(ROOT / "protocol/autocore.dbc")
    validate_json_configs(dbc_ids)
    print(f"OK: Validated {len(dbc_ids)} DBC messages and all JSON configs.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
