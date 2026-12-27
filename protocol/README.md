# AutoCore Protocol Definition

- `autocore.dbc` defines every standard 11-bit CAN 2.0A message, signal scale, offset, range, and enum value table.
- All multi-byte signals use **Intel (Little-Endian, `@1+`)** byte ordering.
- All periodic messages and `0x500 SECURITY_SUMMARY` use E2E protection (`Byte 6[3:0]` alive counter, `Byte 7` SAE J1850 CRC-8 over `[can_id_lo, can_id_hi, data[0..6]]`).
- Run `python3 scripts/validate_configs.py` to check bit-overlap and ID consistency with `config/`.
- Note: `UDS_ENGINE_REQ/RESP` and `UDS_TCU_REQ/RESP` are included in the DBC because they cross the Gateway; `0x7E2-0x7E5` / `0x7EA-0x7ED` stay local on Chassis (`vcan1`) or dual-bus Gateway diagnostics and are covered by `autocore_encode_uds_sf` / `autocore_decode_uds_sf`.
