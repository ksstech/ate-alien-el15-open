# Alientek EL15 Open Firmware (`ate-alien-el15-open`)

Open-source **C11** firmware for the **Alientek EL15** (AT32F403A, 240 MHz Cortex-M4F) providing **native SCPI-99 / Keysight EL30000** over **USB-C (single-cable power + control)** and **Bluetooth (BLE / Classic SPP)**.

## Priorities
1. **P1. Safety** — default-OFF gate, latched hard-limit fault supervisor, health-gated hardware watchdog, Stage 0 full flash backup before first custom flash.
2. **P2. Reliability & Consistency** — zero heap, exact-gap SPSC `el15_rx_ring` (no spliced SCPI lines), CRC32 `*SAV`/`*RCL`, boot-locked `SYST:DIAG` / `SYST:DFU`.
3. **P3. Performance** — 240 MHz Cortex-M4F + FPU + DMA everywhere.
4. **P4. Efficiency** — static sizing, compact `z-comp/scpi` table engine, zero-LVGL UI target.

## Quick Start (Zero Hardware Required)
```bash
make all        # Build ASan/UBSan test binary + host SCPI-RAW simulator
make test       # Run C safety/SCPI/ring tests + Stage 0 mock flash backup
make sim        # Start SCPI-RAW simulator on 127.0.0.1:5025
```

## Tools
- `tools/atk_tool.py` — inspect, unpack (XOR `A0 63 D0 3C`), and pack `.atk` firmware containers.
- `tools/el15_flash.py` — standalone USB-HID DFU flasher (`2E3C:5745`, `AF 10`–`AF 15`).
- `tools/el15_backup.py` — Stage 0 CRC32 + SHA-256 verified flash backup client (`--mock` tested).

## Documentation
- [docs/RESEARCH.md](docs/RESEARCH.md) — Specs, `.atk` format, DFU protocol, open-source ecosystem
- [docs/HARDWARE_MAP.md](docs/HARDWARE_MAP.md) — Static AT32F403A peripheral, IRQ, and BT AT-command map
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — Flat C/C++ architecture, asset audit, and Stage 0 backup plan
- [docs/WEB_AND_IOS.md](docs/WEB_AND_IOS.md) — Web UI (`trio-panel-5k6w` style) & $0 iOS options
