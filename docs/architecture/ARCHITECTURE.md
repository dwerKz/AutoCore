# AutoCore - Architecture Overview

## 1. Scope & Limitations
AutoCore is a modular embedded-C11 automotive ECU simulation platform running on Linux (native or WSL2) without physical hardware, structured for future portability to ARM Cortex-M + FreeRTOS.

Limitations:
- Not AUTOSAR-compliant or ISO 26262-certified.
- Not hard real-time on Linux.
- Simplified slip-based ABS model for simulation.
- Attack scenarios run only inside isolated virtual CAN networks.

## 2. Two Separate Communication Planes

1. **CAN Data Plane** (ECU-to-ECU):
   - **BUS 0 - Powertrain CAN (`vcan0`):** `ECU_ENGINE`, `ECU_TCU`, `ECU_GATEWAY`.
   - **BUS 1 - Chassis/Body CAN (`vcan1`):** `ECU_ABS`, `ECU_DASHBOARD`, `ECU_GATEWAY`.
   - `ECU_SECURITY` attaches in **passive / listen-only** mode to both buses simultaneously (enforced at the transport interface).
   - ECUs communicate over CAN frames rather than direct cross-ECU function calls or shared memory.

2. **Simulation Control & Telemetry Plane** (separate IPC, e.g. Unix Domain Socket):
   - Carries `SIM_TICK` (deterministic simulated clock), `PAUSE`/`RESUME`/`RESET`, speed multiplier, sensor inputs from the Vehicle Plant Engine, fault-injection triggers, process metrics (uptime, drops, CPU), and structured security event records.
   - **Closed-loop rule:** Vehicle Plant Engine feeds sensor inputs over the Control Plane and passively listens to CAN actuator messages (`actual_gear` from `0x200`, `brake_pressure` / `abs_active` from `0x080`).
   - Pausing freezes `SIM_TICK`, preventing false communication timeouts while paused.

## 3. CAN Security & E2E Framing
Classical CAN 2.0A provides no sender authentication or freshness. Protected frames carry:
- `Byte 6 [3:0]`: 4-bit rolling `alive_counter` (`0..15`).
- `Byte 7`: SAE J1850 `crc8` (poly `0x1D`, init `0xFF`, xorout `0xFF`) computed over `[can_id_lo, can_id_hi, data[0..6]]`, binding the checksum to the CAN ID.

Intrusion detection relies on timing/interval deviation, E2E CRC/sequence errors, physical signal plausibility, unauthorized IDs, and **wrong-bus injection** (e.g., `0x100` appearing directly on Chassis CAN bypassing the Gateway).

## 4. Health Model & Diagnostics
Every ECU exposes a 5-state health machine (`INITIALIZING`, `OPERATIONAL`, `DEGRADED`, `FAULT`, `OFFLINE`) via heartbeat frames `0x410-0x415`.
Diagnostic subset (UDS-light, Single-Frame only, DLC=8):
- `0x11` ECUReset (`0x01` Hard / `0x03` Soft)
- `0x14` ClearDTC (`FF FF FF`)
- `0x19 0x02` ReadDTCByStatusMask (1 DTC per SF; multi-frame ISO-TP not implemented)

## 5. Engineering Standards
- C11 with no dynamic allocation in runtime ECU/CAN paths.
- Compiler warnings: `-Wall -Wextra -Wpedantic -Werror -Wconversion -Wsign-conversion -Wshadow -Wstrict-prototypes`.
- Unit test framework: **Unity** (no Ceedling/Ruby).
- Dual backend: deterministic **in-memory** bus (logical ID arbitration at dispatch boundary + FIFO tie-break, acceptance filters, listen-only) and Linux **SocketCAN** (`vcan0`/`vcan1`).
- CI runs in-memory tests under **ASan + UBSan**; SocketCAN checks depend on host kernel `vcan` availability.
