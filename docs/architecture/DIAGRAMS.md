# AutoCore Architecture Diagrams

## 1. Two-Plane System Architecture & CAN Topology

```mermaid
flowchart LR
    subgraph PT["Powertrain CAN (vcan0 / bus 0)"]
        ENG["ECU_ENGINE\n0x100, 0x104, 0x410"]
        TCU["ECU_TCU\n0x200, 0x411"]
    end

    GW["ECU_GATEWAY\nAllowlist + Rate Limit\n0x414"]

    subgraph CH["Chassis / Body CAN (vcan1 / bus 1)"]
        ABS["ECU_ABS\n0x080, 0x084, 0x412"]
        DASH["ECU_DASHBOARD\n0x400, 0x413"]
    end

    SEC["ECU_SECURITY (Passive Dual-Bus IDS)\nlisten-only taps on bus 0 & bus 1"]
    SIM["Vehicle Plant & Control Plane\n(SIM_TICK, sensors, fault injection)"]

    ENG <--> PT
    TCU <--> PT
    PT <--> GW
    GW <--> CH
    ABS <--> CH
    DASH <--> CH

    PT -. listen-only .-> SEC
    CH -. listen-only .-> SEC
    SIM -. Control IPC .-> ENG
    SIM -. Control IPC .-> TCU
    SIM -. Control IPC .-> ABS
    SIM -. Control IPC .-> DASH
    SIM -. Control IPC .-> GW
    SEC -. Security Event IPC .-> SIM
```

## 2. ECU Health & Recovery Lifecycle

```mermaid
stateDiagram-v2
    [*] --> INITIALIZING
    INITIALIZING --> OPERATIONAL : Self-test OK & CAN bound
    OPERATIONAL --> DEGRADED : Peer timeout / sensor SNA / soft fault
    DEGRADED --> OPERATIONAL : Peer frames & valid signals restored
    DEGRADED --> FAULT : Persistent fault / watchdog warning
    OPERATIONAL --> FAULT : Critical internal fault / E2E storm
    FAULT --> INITIALIZING : Reset / UDS 0x11 / watchdog recovery
    OPERATIONAL --> OFFLINE : Process stop / bus disconnect
    DEGRADED --> OFFLINE : Process stop
    FAULT --> OFFLINE : Process stop
    OFFLINE --> INITIALIZING : Process restart
```

## 3. Gateway Forwarding Decision Flow

```mermaid
flowchart TD
    RX["Frame received on src_bus"] --> VAL{"Valid 11-bit ID &\nDLC <= 8?"}
    VAL -- No --> DROP1["Drop + increment malformed counter"]
    VAL -- Yes --> ACL{"ID in src->dst\nallowlist?"}
    ACL -- No --> DROP2["Drop + increment blocked counter"]
    ACL -- Yes --> RATE{"Rate <= 1.5x\nnominal Hz?"}
    RATE -- No --> DROP3["Drop + increment rate-limit counter"]
    RATE -- Yes --> TX["Forward frame unchanged to dst_bus"]
```

## 4. Security Detection Workflow

```mermaid
flowchart LR
    TAP["Dual-Bus Passive Tap"] --> CHK_BUS{"Allowed on\nthis bus?"}
    CHK_BUS -- No --> EV1["UNAUTH_ID / Wrong-Bus Spoof"]
    CHK_BUS -- Yes --> CHK_RATE{"Inter-arrival\n< min threshold?"}
    CHK_RATE -- Yes --> EV2["FLOOD / Timing Anomaly"]
    CHK_RATE -- No --> CHK_E2E{"E2E CRC-8 &\nalive counter OK?"}
    CHK_E2E -- No --> EV3["REPLAY / CORRUPT / SPOOF"]
    CHK_E2E -- Yes --> CHK_PHYS{"Physical signal\nplausible?"}
    CHK_PHYS -- No --> EV4["SIGNAL_ANOMALY"]
    CHK_PHYS -- Yes --> OK["Update state tracker"]
```
