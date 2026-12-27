# CAN Protocol & Common Library Tests

## Covered Artifacts
- Portable C11 headers/sources in `firmware/common/` (no `malloc`, fixed-size queues).
- Linux RAW SocketCAN backend in `platform/linux/`.
- Vector DBC (`protocol/autocore.dbc`) + JSON configs validated by `scripts/validate_configs.py`.
- Unit test suite (`testing/unit/test_can_protocol.c`) covering:
  - CRC-8 SAE J1850 known vectors (`0x00 -> 0x3B`, `0xFF -> 0xFF`, `"123456789" -> 0x4B`) and ID binding.
  - E2E counter rollover (`0..15..0`), duplicate detection, lost-frame delta, replay rejection, and bit-flip CRC failure.
  - All 8 periodic/event codecs (`0x080`, `0x084`, `0x100`, `0x104`, `0x200`, `0x400`, `0x410..0x415`, `0x500`) including range rejections and high-nibble preservation on Byte 6.
  - UDS-light single-frame encode/decode, padding byte (`0xAA`), and rejection of multi-frame PCI / non-UDS IDs.
  - In-memory bus logical 11-bit arbitration order, FIFO tie-break, acceptance filter, listen-only send rejection, bus isolation, RX overflow drop stats, and loopback.

## Commands
```bash
python3 scripts/validate_configs.py
cmake -S . -B build -DAUTOCORE_ENABLE_SANITIZERS=ON -DAUTOCORE_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Note: Live `vcan0`/`vcan1` SocketCAN frame exchange requires a Linux kernel with the `vcan` module enabled (`sudo ./scripts/setup_vcan.sh up`).
