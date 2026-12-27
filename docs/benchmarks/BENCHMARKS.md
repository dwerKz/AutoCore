# AutoCore Performance & Stress Benchmarks

Measured with `test_benchmark_and_stress_60s_sim` in `testing/unit/test_system_integration.c` (in-memory dual-bus backend, all 6 ECUs active, E2E CRC-8 J1850 + alive counter checks, gateway routing, and passive dual-bus IDS inspection).

## Test Configuration

- **Workload:** 60 simulated seconds = **6,000 ticks** (`10 ms` `SIM_TICK`), constant `55%` throttle.
- **Traffic Processed:** `19,800` total dispatched CAN frames (`PT=9,480`, `CH=10,320`).
- **Gateway Traffic:** `PT->CH=3,000`, `CH->PT=6,240`, `drop_policy=840` (nominal local-only Chassis frames), `drop_rate=0`, `drop_malformed=0`.
- **IDS Traffic:** `19,800` inspected frames, **`0` false confirmed attacks**, `0` comm timeouts, `0` bus TX drops.
- **Environment:** `gcc` on `x86_64 Linux` (WSL2).

## Measured Results

| Build Profile | Flags | Wall Time (60 s sim) | Speedup vs. Realtime | Frame Throughput |
|---|---|---:|---:|---:|
| **Debug + Sanitizers (`build_and_test.sh`)** | `-std=c11 -Wall -Wextra -Wpedantic -Werror -Wconversion -Wsign-conversion -Wshadow -Wstrict-prototypes -fsanitize=address,undefined` | **69.14 ms** | **867.8x** | **286,389 frames/s** |
| **Debug + Sanitizers (`make test`)** | same as above | **85.30 ms** | **703.4x** | **232,126 frames/s** |
| **Release (`make bench`, `-O2`)** | `-std=c11 -O2 -Wall -Wextra -Wpedantic -Werror` | **7.46 ms** | **8,046.6x** | **2,655,394 frames/s** |

## Reproduction

```bash
# Release (-O2) benchmark
make bench

# Sanitized (ASan + UBSan) suite including benchmark
make test-san
```

Numbers reflect deterministic in-memory execution without OS socket syscalls. SocketCAN (`vcan0`/`vcan1`) throughput depends on Linux kernel scheduling and virtual netdev overhead; embedded Cortex-M timings require target hardware measurement.
