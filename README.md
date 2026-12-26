# Alientek EL15 Open Firmware (`ate-alien-el15-open`)

Open-source **C11** firmware for the **Alientek EL15** (`AT32F403AVGT7`, `240 MHz` Cortex-M4F, `1,024 KiB` Flash, `224 KiB` SRAM) providing **native SCPI-99 / Keysight EL30000** over **USB-C (single-cable power + control)** and **Bluetooth (BLE / Classic SPP)**.

## Priorities (Strict Order)
1. **P1. Safety** — Default-OFF gate, latched hard-limit fault supervisor, health-gated hardware watchdog, Stage 0 verified `1,024 KiB` Flash backup before first custom flash.
2. **P2. Reliability and consistency** — Zero heap, exact-gap SPSC `el15_rx_ring` (no spliced SCPI lines), CRC32 `*SAV`/`*RCL`, boot-locked `SYST:DIAG` / `SYST:DFU`.
3. **P3. Performance** — `240 MHz` Cortex-M4F + FPU + DMA + direct XMC 8-bit 8080 parallel LCD + `200+ Hz` 24-bit ADC transient capture.
4. **P4. Efficiency** — Static accurately sized memory, `z-comp/scpi` table engine, Option A zero-LVGL strip renderer, `124 KiB` ZW app + `744 KiB` NZW LittleFS/OTA/logs.
5. **P5. Documentation sync** — Maintain accurate, detailed documentation synchronized with all code, functionality, and UI changes.

## Quick Start (Zero Hardware Required)
```bash
make all         # Build ASan/UBSan test binary + host SCPI-RAW simulator
make test        # Run C safety/SCPI/ring tests + Stage 0 1024 KiB mock backup
make arm-dumper  # Cross-compile Stage 0 read-only dumper -> build/el15_dumper.atk
make sim         # Start SCPI-RAW simulator on 127.0.0.1:5025
```

## Tools
- [tools/atk_tool.py](tools/atk_tool.py) — Inspect, unpack (XOR `A0 63 D0 3C`), and pack `.atk` firmware containers.
- [tools/el15_flash.py](tools/el15_flash.py) — Standalone USB-HID DFU flasher (`2E3C:5745`, `AF 10`–`AF 15`).
- [tools/el15_backup.py](tools/el15_backup.py) — Stage 0 CRC32 + SHA-256 verified `1,024 KiB` Flash backup client.
- [tools/gen_ui_mockups.py](tools/gen_ui_mockups.py) — Regenerate all 10 full-color `320×170` SVG mockups + [docs/ui/index.html](docs/ui/index.html).

## Privacy & Local Credentials
- Never commit personal details, MAC allowlists, or site-specific secrets.
- Copy [core/credentials.h.example](core/credentials.h.example) to `core/credentials.h` (strictly gitignored in [.gitignore](.gitignore)) for private build overrides.

## License
Copyright (c) 2026 - André M Maree / KSS Technologies (Pty) Ltd.  
Licensed under the **GNU Affero General Public License v3.0 or later (`AGPL-3.0-or-later`)** — see [LICENSE](LICENSE).  
Vendored `third_party/scpi/` retains its original `MIT` license.

## Documentation
- [CHANGELOG.md](CHANGELOG.md) — Detailed change history
- [docs/TODO.md](docs/TODO.md) — Living backlog and open hardware checks
- [docs/DECOMPILED_FIRMWARE.md](docs/DECOMPILED_FIRMWARE.md) — Verified disassembly of `atk_el15_v1.8.atk` (`HW 1.x SC1641` & `HW 2.x LTD2220`)
- [docs/ASSUMPTION_AUDIT.md](docs/ASSUMPTION_AUDIT.md) — Audit of pre-disassembly assumptions and fixes
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — Flat C architecture, ZW/NZW Flash map, RAM budget, and coding style
- [docs/GUI_MENU.md](docs/GUI_MENU.md) — 9-button `320×170` UI specification + [docs/ui/index.html](docs/ui/index.html)
- [docs/RESEARCH.md](docs/RESEARCH.md) — Official specs, `.atk` format, DFU protocol, open-source ecosystem
- [docs/HARDWARE_MAP.md](docs/HARDWARE_MAP.md) — On-chip peripheral and IRQ reference
- [docs/WEB_AND_IOS.md](docs/WEB_AND_IOS.md) — `trio-panel-5k6w`-style Web UI & `$0/yr` iOS strategy
