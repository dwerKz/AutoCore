# Vehicle Simulation & Fault Injection

Contains the decoupled plant model, deterministic 10 ms `SIM_TICK` control plane, fault/attack injector, and runner executable:

- `src/autocore_plant.c` - Longitudinal vehicle dynamics and tire-road friction / wheel lock model
- `src/autocore_fault_injector.c` - Fault and virtual CAN attack injection helpers
- `src/autocore_control_plane.c` - Clock, pause/resume, speed multiplier, and telemetry helpers
- `src/autocore_sim_engine.c` - Ties all 6 ECUs, dual virtual CAN buses, plant, and fault injector together
- `autocore_runner.c` - CLI, JSONL, Unix Domain Socket IPC server, and optional Linux SocketCAN backend
