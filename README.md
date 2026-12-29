![Alientek EL15 Open Firmware](docs/assets/github-social-banner.png)

# Alientek EL15 Open Firmware (`ate-alien-el15-open`)

[![CI](https://github.com/ksstech/ate-alien-el15-open/actions/workflows/ci.yml/badge.svg)](https://github.com/ksstech/ate-alien-el15-open/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/ksstech/ate-alien-el15-open?display_name=tag)](https://github.com/ksstech/ate-alien-el15-open/releases)
[![License: AGPL v3](https://img.shields.io/badge/License-AGPLv3-blue.svg)](LICENSE)

Open-source **C11** firmware (`v0.4.0`) for the **Alientek EL15** (`AT32F403AVGT7`, `240 MHz` Cortex-M4F, `1,024 KiB` Flash, `224 KiB` SRAM) providing **native SCPI-99 / Keysight EL30000** over **USB-C (single-cable power + control)** and **Bluetooth (BLE `FFF0` + Classic SPP)**, a zero-install **WebBLE / Web Serial SCPI Console** ([live on GitHub Pages](https://ksstech.github.io/ate-alien-el15-open/), also hostable inside EL15 LittleFS `/web/app.gz` via `SYST:WEB:*`), plus optional compile-gated `atk-xtool` binary compatibility (`ATK_PROTO=1|0`).

> **Current Hardware Bring-Up Status (`v0.4.0`, Two Independent HW 2.0 Units Verified — `JD9853` & `ST7789V`):**
> - **Verified Live:** Stage 0 `1,024 KiB` Flash backup, OEM Sector `511` real hardware revision (`HW 2.0`) & factory serial in `*IDN?` and `DIAG`, **both `JD9853` (`0x985300`) and `ST7789V` (`0x858552`)** LCD auto-detect, microscope-calibrated 18-screen high-legibility Focus-Ring UI (`Sm7x12` removed; proportional-advance hollow-zero `Md10x16` minimum font across all 18 screens including `TRAN` & `LIST` with live active-step tracking, per-step `OxP` conflict badges, `MODE` scrollbar, and automatic SCPI↔UI mode sync, unified `◀/▶` step + `OK` save + `↩` cancel inline stepper across all 10 discrete list options, `22/125/20 px` bar/body/footer layout, `10×16` physical keycap icons `▲▼◀▶↩⚙⌂⏻`, tabular-digit tight-decimal `Lg14x24` + `XL 18×30` hero numerals with metrology-honest 5-digit auto-ranging `0.0000A -> 10.000A`, borderless flat elevated cards, symmetric `3×39 px` `LOAD` grid, 100% dark-on-green pill contrast, WCAG AA crimson `FAULT`), **non-blocking strip-sliced phase-locked `200.0 Hz` UI & immediate P1 fault preemption (`P4-RT-01` + `E4`)**, **P1-safe RAM-buffered session logging (`G-07`, `0` Flash writes while Load ON)**, **SCPI waveform trace export (`TRACe:*`), live-verified dynamic pulse transient mode (`TRANsient:*`, `TMR5` `10 µs` ISR, `10/100/500 Hz` `CONT`/`PULS`/`TOGG`), live-verified programmable `1..16`-step mixed-mode `LIST:*` sequences & `SOURce:TIMer` auto-stop**, **`240 MHz` `DWT->CYCCNT` silicon verification (`ctrl_200hz = 1.61 µs` avg / `2.07 µs` max, exact `400/400` `200.0 Hz` across `LOAD`/`PLOT`/`MENU+HELP`/`SCPI_TOPIC`)**, 9-button keypad (incl. `Hold OK` `LIST` step mode toggle), Digit-Edit & Profile-Name Popovers, ISO 9241-13 focus-linked Context Help + 7-row zero-duplication 9-category SCPI Help Matrix, factory-calibrated `LTD2220` voltmeter/dual-bank ammeter (OEM Sector `501`, adaptive MUX-settling discard at `1200/2000 SPS` matching `40 SPS` accuracy to `<= 0.7 mV`), **live-verified `4W` XT30 Kelvin remote sense (`+0.4 mV` at `12 V / 1.5 A`, `-3.0 mV` at `24 V / 3.0 A`)**, active load sinking (`CC` single/dual-bank `1.20 A` handover, `CV`, `CR`, `CP`, `BATT`, and 2-step `DCR` pulse), **`93 W` sustained dual-bank thermal soak (`3.9000 A`, `0.025%` vs EA-PS 2342-06B, auto fan ramp `0 → 1 → 2 → 3`)**, live `OVP`/`OCP`/`OPP`/`UVP`/`PB9` polarity protection trips (`0x0FFF0000` hard-OFF), `PA6` NTC temperature, `PA9` `4 kHz` fan PWM, `PA10` `4 kHz` piezo buzzer, `304 KiB` LittleFS persistence, dual-protocol USB-CDC + BLE SCPI/`atk-xtool`, and hands-free SRAM-commit SCPI OTA.
> - **Pending:** Full `150 W` soak (tested to `93 W` on `100 W` PSU channel) and physical **HW 1.x (`SC1641`)** silicon verification.

## Live Hardware Screenshots (`320×170` IPS)

| Live `LOAD` (`CC`, `12 V / 1.25 A`) | Live `PLOT` (`HOLD` Crosshair & Popup) |
| :---: | :---: |
| ![LOAD CC Live](docs/screenshots/05_load_cc.jpg) | ![PLOT HOLD Live](docs/screenshots/12_plot_hold.jpg) |

| `MENU` (`2 × 4` Tile Grid) | `PROTECT` (`OVP/OCP/OPP/OTP/UVP`) |
| :---: | :---: |
| ![MENU](docs/screenshots/03_menu.jpg) | ![PROTECT](docs/screenshots/13_prot.jpg) |

> **Browse all 27 actual hardware screenshots:** [docs/screenshots/README.md](docs/screenshots/README.md)

## Priorities (Strict Order)
1. **P1. Safety** — Default-OFF gate, latched hard-limit fault supervisor, `OxP` vs setpoint conflict lock, health-gated hardware watchdog, Stage 0 verified `1,024 KiB` Flash backup before first custom flash.
2. **P2. Reliability and consistency** — Zero heap, exact-gap SPSC `el15_rx_ring` (no spliced SCPI lines), CRC32 `*SAV`/`*RCL` & LittleFS settings/profiles, boot-locked `SYST:DIAG` / `SYST:DFU` / `SYST:OTA`.
3. **P3. Performance** — `240 MHz` Cortex-M4F + FPU + direct XMC 8-bit 8080 parallel LCD + `200 Hz` 24-bit ADC transient capture (`5/15/30/60/300 s` non-clearing plot ring).
4. **P4. Efficiency** — Static accurately sized memory (pinned CI `14.2.rel1`: `124,924 B` / `122.0 KiB` of `124 KiB` ZW Flash with `ATK_PROTO=1`, `2,052 B` / `2.00 KiB` free; `123,128 B` / `120.2 KiB` with `ATK_PROTO=0`, `3,848 B` / `3.76 KiB` free; local GCC `16.2`: `124,552 B` / `122,800 B`; `165,932 B` / `162.0 KiB` of `224 KiB` SRAM, `63,444 B` / `62.0 KiB` free, `0 B` heap, `0 B` soft-FP64, `40 B` `libgcc.a`), deterministic single-partition LTO + hardware FP32 + BPE-compressed help, `ksstech/scpi` table engine, zero-LVGL strip renderer, `304 KiB` verified-safe NZW LittleFS.
5. **P5. Documentation sync** — Maintain accurate, detailed documentation synchronized with all code, functionality, and UI changes.

## Quick Start
```bash
make all         # Build ASan/UBSan test binary + host SCPI-RAW simulator
make test        # Run 22 C safety/SCPI/UI/NOR/OTA/WEB tests (23 with EL15_PERF=1) + Stage 0 mock + WebBLE E2E
make web-pack    # Gzip standalone web/console.html -> build/el15_console.html.gz (<= 16 KiB)
make arm-all     # Cross-compile Stage 0 dumper + full EL15 firmware -> build/el15_open.{bin,atk}
make sim         # Start host SCPI-RAW simulator on 127.0.0.1:5025
```
Optional build variants (disable `atk-xtool` BT compatibility, or enable the compile-gated Cortex-M4 `DWT->CYCCNT` silicon timing probe):
```bash
make arm-fw ATK_PROTO=0    # Minimal SCPI-only build (-1.8 KiB ZW Flash)
make arm-fw EL15_PERF=1    # Enable DIAG:PERF? / DIAG:PERF:RES silicon cycle telemetry
```

## Flashing & Hands-Free Updates (macOS, Linux & Windows)
> **First time converting an EL15?** Follow the complete beginner walkthrough for **macOS, Linux, and Windows** in [docs/CONVERSION_GUIDE.md](docs/CONVERSION_GUIDE.md).

1. **Mandatory Stage 0 Backup (first time on any unit):** Flash `build/el15_dumper.atk` via `tools/el15_flash.py` (hold `⚙` while plugging USB-C for stock DFU `2E3C:5745`) and archive a double-read SHA-256 backup using `tools/el15_backup.py`.
2. **Initial Open-Firmware Flash:** Flash `build/el15_open.atk` via `tools/el15_flash.py`.
3. **Hands-Free SCPI OTA Updates (no DFU button needed — auto-detects port on macOS, Linux & Windows):**
   ```bash
   python3 tools/el15_ota.py build/el15_open.bin
   ```

## Tools
- [tools/el15_ota.py](tools/el15_ota.py) — Cross-platform hands-free USB-CDC SCPI OTA updater (macOS/Linux `termios`, Windows `pyserial`; stages into LittleFS, verifies CRC32 + vectors, commits from SRAM).
- [tools/el15_web_upload.py](tools/el15_web_upload.py) — Cross-platform pack & USB-CDC/TCP uploader for the LittleFS-hosted WebBLE SCPI console (`SYST:WEB:*`, `/web/app.gz`).
- [tools/test_web_e2e.py](tools/test_web_e2e.py) — Automated end-to-end verification of `web/` console, `FLTS` bitmask, `BLE_BLOCK`, CSWSH `403`, and LittleFS CRC32/gzip round-trip.
- [tools/atk_tool.py](tools/atk_tool.py) — Inspect, unpack (XOR `A0 63 D0 3C`), and pack `.atk` firmware containers.
- [tools/el15_flash.py](tools/el15_flash.py) — Standalone cross-platform USB-HID DFU flasher (`2E3C:5745`, `AF 10`–`AF 15`).
- [tools/el15_backup.py](tools/el15_backup.py) — Cross-platform Stage 0 CRC32 + SHA-256 verified `1,024 KiB` Flash backup client.
- [tools/el15_ui_capture.py](tools/el15_ui_capture.py) — Automated hands-free 27-screen SCPI + camera screenshot capture tool.
- [tools/el15_perf_ab.py](tools/el15_perf_ab.py) — Cross-platform on-target Cortex-M4 `DWT->CYCCNT` silicon benchmark & A/B compare tool (`EL15_PERF=1`).
- [tools/gen_fonts.swift](tools/gen_fonts.swift) — Regenerate 2-bit anti-aliased auto-fit `AvenirNext-DemiBold` + physical keycap icon font header (`ui/el15_fonts.h`).
- [tools/gen_help_bpe.py](tools/gen_help_bpe.py) — Deterministic 120-rule lossless BPE generator for SCPI & ISO 9241-13 focus help tables (`core/el15_help_data.h`).
- [tools/gen_ui_mockups.py](tools/gen_ui_mockups.py) — Regenerate full-color `320×170` SVG mockups + [docs/ui/index.html](docs/ui/index.html).

## License
Copyright (c) 2026 - André M Maree / KSS Technologies (Pty) Ltd.  
Licensed under the **GNU Affero General Public License v3.0 or later (`AGPL-3.0-or-later`)** — see [LICENSE](LICENSE).  
Vendored `third_party/scpi/` retains its `MIT` license; `third_party/littlefs/` retains its `BSD-3-Clause` license.

## Documentation
- [docs/CONVERSION_GUIDE.md](docs/CONVERSION_GUIDE.md) — Complete beginner step-by-step EL15 conversion, backup, OTA, and stock-recovery guide (**macOS, Linux & Windows**)
- [docs/screenshots/README.md](docs/screenshots/README.md) — All 27 live hardware UI screenshots (`v0.1.16`, `320×170` IPS)
- [docs/CALIBRATION_AND_VERIFICATION.md](docs/CALIBRATION_AND_VERIFICATION.md) — Read-only OEM factory calibration math (`501`/`502`/`511`), adaptive MUX-settling discard, and live dual-unit HW 2.0 bench metrology
- [docs/scpi/command-reference.md](docs/scpi/command-reference.md) — Complete categorized SCPI-99 / Keysight EL30000 command & syntax reference
- [docs/GUI_MENU.md](docs/GUI_MENU.md) — 9-button `320×170` Focus-Ring UI specification + [docs/ui/index.html](docs/ui/index.html)
- [docs/HARDWARE_MAP.md](docs/HARDWARE_MAP.md) — Live-verified peripheral, pinout, calibration, and IRQ map
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — Flat C architecture, verified Flash/SRAM map, and coding style
- [docs/GROUP_B_FEASIBILITY.md](docs/GROUP_B_FEASIBILITY.md) — Dual-region ZW (`seg1`) + NZW (`seg2`) Flash expansion feasibility study and backlog trigger threshold
- [docs/DECOMPILED_FIRMWARE.md](docs/DECOMPILED_FIRMWARE.md) — Verified disassembly of `atk_el15_v1.8.atk` (`HW 1.x SC1641` & `HW 2.x LTD2220`)
- [docs/ASSUMPTION_AUDIT.md](docs/ASSUMPTION_AUDIT.md) — Audit of pre-disassembly assumptions and fixes
- [docs/RESEARCH.md](docs/RESEARCH.md) — Official specs, `.atk` format, DFU protocol, USB-C power baseline
- [docs/WEB_AND_IOS.md](docs/WEB_AND_IOS.md) — `beacio`-compatible WebBLE/Web Serial/WS SCPI console (`web/`), LittleFS hosting (`SYST:WEB:*`), & `$0/yr` iOS PWA strategy
- [docs/TODO.md](docs/TODO.md) — Living backlog and remaining hardware verification gates
- [CHANGELOG.md](CHANGELOG.md) — Detailed Keep-a-Changelog history
