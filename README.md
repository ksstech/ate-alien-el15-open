![Alientek EL15 Open Firmware](docs/assets/github-social-banner.png)

# Alientek EL15 Open Firmware (`ate-alien-el15-open`)

[![CI](https://github.com/ksstech/ate-alien-el15-open/actions/workflows/ci.yml/badge.svg)](https://github.com/ksstech/ate-alien-el15-open/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/ksstech/ate-alien-el15-open?display_name=tag)](https://github.com/ksstech/ate-alien-el15-open/releases)
[![License: AGPL v3](https://img.shields.io/badge/License-AGPLv3-blue.svg)](LICENSE)

Open-source **C11** replacement firmware (`v0.4.1`) for the **Alientek EL15** (`60 V / 12 A / 150 W` DC electronic load, `AT32F403AVGT7` `240 MHz` Cortex-M4F). It adds **native SCPI-99 / Keysight EL30000** control over **single-cable USB-C** and **Bluetooth (BLE `FFF0` + Classic SPP)**, a zero-install **[WebBLE / Web Serial SCPI Console](https://ksstech.github.io/ate-alien-el15-open/)** (also hostable inside the EL15's internal Flash), high-rate `200 Hz` plotting, programmable `TRANsient` / `LIST` / `TIMer` automation, and hands-free USB-C OTA updates — while keeping your unit's factory calibration and stock DFU recovery bootloader completely untouched.

---

## Why Replace Stock Firmware?

| Capability | Stock Alientek (`V1.8`) | `ate-alien-el15-open` (`v0.4.1`) |
| --- | --- | --- |
| **Single-cable USB-C power + control** | DFU only (no USB control) | Native **USB-CDC SCPI-99** (`1209:E115`, inbox OS drivers) |
| **Bluetooth protocol** | Proprietary binary (`atk-xtool`) | Native **SCPI-99** over BLE `FFF0` & SPP (+ optional `atk-xtool` auto-demux) |
| **Browser control (macOS, iOS, Windows, Linux, Android)** | Mobile app only | Zero-install **[WebBLE / Web Serial Console](https://ksstech.github.io/ate-alien-el15-open/)** + offline LittleFS hosting |
| **Operating modes & automation** | `CC/CV/CR/CP/CAP/DCR/DT/LIST` | Full SCPI + front-panel `CC/CV/CR/CP/BATT/DCR/TRAN` (`0.1–500 Hz`), `1..16`-step mixed `LIST`, `0..86400 s` `Auto Timer`, `8` persistent profiles |
| **Waveform capture & plotting** | Basic on-device view | `200 Hz` (`15 s`) + `10 Hz` (`300 s`) non-clearing ring, pause/zoom/pan cursor, `TRACe:DATA?` SCPI export & CSV download |
| **Firmware updates & recovery** | Windows `.exe` over DFU | Cross-platform hands-free **USB-C SCPI OTA**; **100% reversible** to stock anytime via hardware DFU |

---

## Hardware Support & Verification Status

| Variant / Test | Status | Notes |
| --- | --- | --- |
| **EL15 HW 2.0 (`LTD2220` ADC, `JD9853` LCD `0x985300`)** | **Verified Live** | Full bring-up, 2W/4W Kelvin accuracy, `CC/CV/CR/CP/BATT/DCR/TRAN/LIST/TIM`, protections, USB-CDC, BLE, WebBLE, and OTA |
| **EL15 HW 2.0 (`LTD2220` ADC, `ST7789V` LCD `0x858552`)** | **Verified Live** | Auto-detected LCD, untouched OEM calibration (`0.71 mV` spread `40..2000 SPS`), active modes, BLE, and OTA |
| **EL15 HW 1.x (`SC1641` ADC)** | **Unverified on Silicon** | Auto-detection implemented from stock disassembly and covered by host unit tests; physical HW 1.x board not yet tested |
| **Thermal / Power Soak** | **Verified to `93 W`** | Sustained `24 V × 3.90 A` (`0.025%` vs bench PSU) with automatic fan ramp `0 → 3`; `150 W` full-rated soak pending `> 100 W` PSU |

---

## Live Hardware Screenshots (`320×170` IPS)

| Live `LOAD` (`CC`, `12 V / 1.25 A`) | Live `PLOT` (`HOLD` Crosshair & Popup) |
| :---: | :---: |
| ![LOAD CC Live](docs/screenshots/05_load_cc.jpg) | ![PLOT HOLD Live](docs/screenshots/12_plot_hold.jpg) |

| `MENU` (`2 × 4` Tile Grid) | `PROTECT` (`OVP/OCP/OPP/OTP/UVP`) |
| :---: | :---: |
| ![MENU](docs/screenshots/03_menu.jpg) | ![PROTECT](docs/screenshots/13_prot.jpg) |

> **Browse all 27 actual hardware screenshots (`v0.1.16` gallery):** [docs/screenshots/README.md](docs/screenshots/README.md)

---

## Safety & Engineering Highlights

- **Fail-Safe Hardware Protection:** Load always boots OFF (`DAC = 0x0FFF0000`), enforces latched `OVP`/`OCP`/`OPP`/`OTP`/`UVP` and reverse-polarity (`PB9`) trips, blocks `LOAD ON` whenever a setpoint exceeds active protection limits, defaults Bluetooth link-loss failsafe to `LOAD OFF`, and feeds the hardware watchdog only when control and sampler loops are healthy.
- **Preserves Factory Calibration & Recovery Bootloader:** OEM ADC/DAC calibration (Sectors `501`–`502`), unit identity (Sector `511`), Stage-1 boot stub (`0x08000000`), and the `36 KiB` stock USB-HID DFU bootloader (`0x080C8000`) are strictly read-only. Holding **`⚙`** while plugging in USB-C always enters stock DFU for recovery or returning to stock firmware.
- **Deterministic Real-Time Control:** Zero dynamic memory allocation (`0 B` heap), lock-free SPSC transport rings (preventing command splicing on overflow), phase-locked `200 Hz` control and sampling with non-blocking strip-sliced LCD rendering, and RAM-buffered session logging (`0` Flash writes while Load is ON).
- **Compact Bare-Metal Footprint:** Fits entirely inside the AT32F403A's `124 KiB` Zero-Wait Flash slot with hardware FP32 (`0 B` soft-FP64), lossless BPE-compressed on-device help, and a `304 KiB` LittleFS partition for settings, `8` profiles, `TRAN`/`LIST` configs, logs, OTA staging, and hosted Web console (see [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for exact memory maps and build sizes).

---

## Quick Start

### 1. Install on an EL15 (macOS, Linux & Windows)
First-time users should follow the step-by-step **[Conversion Guide](docs/CONVERSION_GUIDE.md)** (includes mandatory Stage 0 double-read SHA-256 Flash backup, initial DFU install, and stock recovery).

Pre-built checksummed binaries are attached to every [GitHub Release](https://github.com/ksstech/ate-alien-el15-open/releases). Once open firmware is installed, future updates run hands-free over USB-C without holding any button:
```bash
python3 tools/el15_ota.py build/el15_open.bin
```

### 2. Open the Zero-Install WebBLE / Web Serial Console
Open **[https://ksstech.github.io/ate-alien-el15-open/](https://ksstech.github.io/ate-alien-el15-open/)** in Chrome/Edge (WebBLE + USB-C Web Serial) or macOS/iOS Safari with `beacio` (WebBLE). See [docs/WEB_AND_IOS.md](docs/WEB_AND_IOS.md) for multi-platform setup, offline LittleFS hosting (`SYST:WEB:*`), and multi-unit bench naming.

### 3. Build & Test From Source
```bash
make all         # Build ASan/UBSan test binary + host SCPI-RAW simulator
make test        # Run 22 C tests (23 with EL15_PERF=1) + Stage 0 mock + Web E2E tests
make arm-all     # Cross-compile Stage 0 dumper + full EL15 firmware -> build/el15_open.{bin,atk}
make sim         # Start host SCPI-RAW simulator on 127.0.0.1:5025
```
Optional build flags:
```bash
make arm-fw ATK_PROTO=0    # Exclude stock atk-xtool BT binary compatibility (-1.8 KiB Flash)
make arm-fw EL15_PERF=1    # Enable DIAG:PERF? Cortex-M4 DWT->CYCCNT cycle telemetry
make web-pack              # Gzip web/console.html -> build/el15_console.html.gz (<= 16 KiB)
```

---

## Host Tools

- [tools/el15_backup.py](tools/el15_backup.py) — Cross-platform Stage 0 CRC32 + SHA-256 verified `1,024 KiB` Flash backup client.
- [tools/el15_flash.py](tools/el15_flash.py) — Cross-platform USB-HID DFU flasher (`2E3C:5745`, `AF 10`–`AF 15`).
- [tools/el15_ota.py](tools/el15_ota.py) — Cross-platform hands-free USB-CDC SCPI OTA updater.
- [tools/el15_web_upload.py](tools/el15_web_upload.py) — Pack and upload `web/console.html` into EL15 LittleFS (`/web/app.gz`).
- [tools/atk_tool.py](tools/atk_tool.py) — Inspect, unpack, and pack `.atk` firmware containers.
- [tools/el15_ui_capture.py](tools/el15_ui_capture.py) / [tools/el15_perf_ab.py](tools/el15_perf_ab.py) — Automated UI screenshot capture and on-target `DWT->CYCCNT` A/B benchmark tools.
- [tools/gen_fonts.swift](tools/gen_fonts.swift) / [tools/gen_help_bpe.py](tools/gen_help_bpe.py) / [tools/gen_ui_mockups.py](tools/gen_ui_mockups.py) — Asset generators for anti-aliased fonts, BPE help tables, and SVG UI mockups.

---

## Documentation

### For Users
- [docs/CONVERSION_GUIDE.md](docs/CONVERSION_GUIDE.md) — Step-by-step backup, installation, OTA update, and stock recovery guide (**macOS, Linux & Windows**)
- [docs/WEB_AND_IOS.md](docs/WEB_AND_IOS.md) — WebBLE / Web Serial / WebSocket SCPI console, LittleFS hosting, and multi-platform browser guide
- [docs/GUI_MENU.md](docs/GUI_MENU.md) — 9-button `320×170` on-device UI & menu reference (+ [docs/ui/index.html](docs/ui/index.html))
- [docs/scpi/command-reference.md](docs/scpi/command-reference.md) — Complete SCPI-99 / Keysight EL30000 command & error reference
- [docs/screenshots/README.md](docs/screenshots/README.md) — 27 live hardware UI photographs

### For Developers & Hardware Researchers
- [CONTRIBUTING.md](CONTRIBUTING.md) — Development priorities, C11 coding style, testing gates, and commit guidelines
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — Firmware architecture, verified Flash/SRAM memory map, and build footprints
- [docs/CALIBRATION_AND_VERIFICATION.md](docs/CALIBRATION_AND_VERIFICATION.md) — OEM factory calibration math (`501`/`502`/`511`), adaptive MUX-settling discard, and live dual-unit bench metrology
- [docs/GROUNDING_AND_INTEROP.md](docs/GROUNDING_AND_INTEROP.md) — Non-isolated USB-C grounding analysis, interoperability with low-side-shunt PSUs (`DP100`), `34465A` measurements, and `EL15_FLT_REV` AC common-mode findings
- [docs/HARDWARE_MAP.md](docs/HARDWARE_MAP.md) — Verified AT32F403AVGT7 peripheral, pinout, IRQ, and BT AT command map
- [docs/DECOMPILED_FIRMWARE.md](docs/DECOMPILED_FIRMWARE.md) — Disassembly reference of stock `atk_el15_v1.8.atk` (`HW 1.x SC1641` & `HW 2.x LTD2220`)
- [docs/RESEARCH.md](docs/RESEARCH.md) — Stock specifications, `.atk` container format, DFU HID protocol, and stock USB-C power baseline
- [docs/GROUP_B_FEASIBILITY.md](docs/GROUP_B_FEASIBILITY.md) — Dual-region ZW (`seg1`) + NZW (`seg2`) Flash expansion design study
- [docs/TODO.md](docs/TODO.md) — Open backlog and hardware verification gates
- [CHANGELOG.md](CHANGELOG.md) — Release history (Keep a Changelog format)

---

## License

Copyright (c) 2026 - André M Maree / KSS Technologies (Pty) Ltd.  
Licensed under the **GNU Affero General Public License v3.0 or later (`AGPL-3.0-or-later`)** — see [LICENSE](LICENSE).  
Vendored `third_party/scpi/` retains its `MIT` license; `third_party/littlefs/` retains its `BSD-3-Clause` license.
