# Changelog

All notable changes to **Alientek EL15 Open Firmware (`ate-alien-el15-open`)** are documented in this file.
Format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

---

## [Unreleased]

### Added
- **AGPLv3 License & Public-Repo Privacy Hygiene (`LICENSE`, `.gitignore`, `core/credentials.h.example`, `README.md`):**
  - Attached `AGPL-3.0-or-later` `LICENSE`, updated project SPDX headers, verified zero private paths/IPs/credentials in tracked files, added `credentials.h` / `**/credentials.h` / `.env` / `*.key` / `*.pem` to `.gitignore`, and added sanitized `core/credentials.h.example` template.
- **Persistent Predefined Test Profiles & Display Dim/Wake State Machine (`core/el15_profile.{h,c}`, `core/el15_disp_pwr.{h,c}`, `tests/host/test_el15.c`, `tools/gen_ui_mockups.py`, `docs/ui/mode_select.svg`, `docs/GUI_MENU.md`):**
  - Implemented `el15_profile.{h,c}` (10 CRC32-verified NVS profiles with `u8LastUsedIdx` / `u8DefaultIdx` banner for the `MODE` screen, safe load-OFF before profile switch, built-in `DEFAULT CC` and `LI-ION 1S 1A` presets) using Option 2 Hungarian + Option 3 physical unit suffixes (`_mV`, `_mA`, `_mW`, `_mOhm`, `_degC`, `_s`).
  - Implemented `el15_disp_pwr.{h,c}` (active level `1..10`, verified `TMR3_CH4` PWM formula `lvl*9 + 10`, configurable dim level and screen saver delay, auto-wakeup on `KEY`, `ALARM`, `ERROR`, and `CYCLE_END`, absorbing the wake key press for P1 safety).
  - Updated `mode_select.svg` mockup and `docs/GUI_MENU.md` with the persisted NVS profile banner and display dim/wake rules; synced `docs/RESEARCH.md` and `docs/HARDWARE_MAP.md` to `docs/DECOMPILED_FIRMWARE.md` (including verified USB-C `5 V ⎓ 2 A` input range and `1,024 KiB` Flash map).
- **Full Disassembly Reference of Official `atk_el15_v1.8.atk` (`docs/DECOMPILED_FIRMWARE.md`):**
  - Disassembled `v1_seg1.bin` (`41,774` lines), `v2_seg1.bin` (`40,958` lines), and `v2_seg2.bin` (`85,606` lines) using `arm-none-eabi-objdump` (binutils `2.47`).
  - Proved `AT32F403AVGT7` (`1,024 KiB` Flash, `224 KiB` expanded SRAM via `EOPB0`, `128 KiB` ZW / `896 KiB` NZW split, `8 MHz` `HEXT`, `PLL ×30 = 240 MHz`, `HCLK = 240 MHz`, `PCLK2 = 120 MHz`, `PCLK1 = 30 MHz`).
  - Solved dual-pair `.atk` structure: Pair 1 (`v1`) targets **HW 1.x (`SC1641` / AD7793-compatible 24-bit ADC)**; Pair 2 (`v2`) targets **HW 2.x (`LTD2220` / ADS1220-compatible 24-bit ADC on `SPI4` + `PE3` `DRDY`)**.
  - Verified Bank 2 NV calibration location at **sector `501` (`0x080FA800`)**, XMC 8-bit 8080 parallel ST7789 LCD (`CMD=0x60000000`, `DATA=0x60020000`, `PD0/1/4/5/7/12/14/15`, `PE7..10`, `PC8` `RST`, `PC9` `TMR3_CH4` BL PWM), remapped `USART1` (`PB6`/`PB7` @ `115200` bps), `SPI4` (`PE2/4/5/6`, Mode 3, `<= 10 MHz`), `DAC_OUT1/2` (`PA4`/`PA5` + `DMA2_Channel1`), `ADC2_IN6` (`PA6`), `PA1` 4-wire sense control, and active 9-button `EXINT` mask (`0xFD03`).
- **Assumption Audit & Living Backlog (`docs/ASSUMPTION_AUDIT.md`, `docs/TODO.md`, `CHANGELOG.md`, `.gitignore`):**
  - Audited and documented all 10 pre-disassembly assumptions with exact binary/manual references and corrective actions.
  - Added project `.gitignore`, Keep-a-Changelog `CHANGELOG.md`, and structured `docs/TODO.md`.
- **Full-Color `320×170` IPS UI Mockups (`tools/gen_ui_mockups.py`, `docs/ui/*.svg`, `docs/ui/index.html`, `docs/GUI_MENU.md`):**
  - Generated 10 pixel-accurate `320×170` full-color SVG mockups and an interactive HTML gallery matching the verified non-touch 1.9" IPS display and 9-button physical keypad (`EL15 User Manual V1.3` §2.1–2.2).
- **Host-Testable Core, SCPI-99 Engine, Simulator & Web Panel (`core/`, `proto/`, `sim/`, `tests/host/`, `web/`):**
  - Vendored zero-heap `ksstech/scpi` (`third_party/scpi/`) and ported lock-free SPSC `el15_rx_ring.{h,c}` from `ate-atorch-t3-open`.
  - Implemented `el15_safety.{h,c}` (latched `OVP`/`OCP`/`OPP`/`OTP`/`UVP`/`REV`/`NTC`/`EXT_IC`, health-gated `WDT`), `el15_ctrl.{h,c}` (`CC`/`CV`/`CR`/`CP`/`BATT`/`DCR`, `Ah`/`Wh` integration, `10` CRC32 `*SAV`/`*RCL` slots), and `el15_scpi.{h,c}` (Keysight EL30000 / SCPI-99 with boot-locked `SYST:DIAG` / `SYST:DFU`).
  - Implemented `sim/el15_sim.c` (TCP `5025` SCPI-RAW simulator), `web/index.html` + `web/ws_bridge.py` (RFC 6455 WebSocket bridge), and ASan/UBSan test suite `tests/host/test_el15.c`.
- **Stage 0 Flash Backup & `.atk` Tooling (`bsp/at32f403a/`, `dumper/`, `tools/`):**
  - Built `tools/atk_tool.py` (inspect/unpack/pack with XOR `A0 63 D0 3C`), `tools/el15_flash.py` (USB-HID DFU `2E3C:5745`, `AF 10`–`AF 15`), and `tools/el15_backup.py` (CRC32 + SHA-256 manifest verifier).
  - Cross-compiled freestanding Cortex-M4F Stage 0 read-only dumper (`build/el15_dumper.atk`, `1,057 B` total, `1,044 B` `.text`, `0 B` `.data`, `8,192 B` stack `.bss`).

### Changed
- **1,024 KiB Flash Protection & Backup Boundaries (`bsp/at32f403a/el15_at32f403a.ld`, `dumper/dumper_main.c`, `tools/el15_backup.py`):**
  - Updated Flash capacity from assumed `512 KiB` to verified `1,024 KiB` (`AT32F403AVGT7`), protecting `0x08000000..0x08000FFF` (`4 KiB` stock bootloader) and `0x080FA000..0x080FFFFF` (`24 KiB` OEM Bank 2 NV/calibration around sector `501`).
- **Architecture & Style Contract (`docs/ARCHITECTURE.md`, `README.md`):**
  - Adopted **P5** (documentation sync), **Option A** (native direct XMC 8-bit 8080 + strip-clipped renderer), **Option 2 + Option 3 physical unit suffixes** (`xModFunc`, `u32Val_mV`), `128 KiB` ZW / `896 KiB` NZW Flash partitioning (LittleFS + OTA/BT + freestanding error/session logging), and 2-tier non-clearing `5/15/30/60/300 s` history ring buffer.
