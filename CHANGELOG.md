# Changelog

All notable changes to **Alientek EL15 Open Firmware (`ate-alien-el15-open`)** are documented in this file.
Format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

---

## [Unreleased]

### Added
- **Live Hardware Discovery, `0x00` Protocol Alignment & ATORCH T3 USB-C Baseline (`proto/el15_atk_proto.c`, `tests/host/test_el15.c`, `docs/RESEARCH.md`, `docs/TODO.md`):**
  - Probed physical EL15 over local BLE (`FFF0`): verified **HW `V2.0` (`0x14`, `LTD2220`)**, stock **FW `V1.8` (`0x12`)**, device ID `0x0307`, BT name `"EL15"`, and exact broadcast identify reply `DF FF FF 00 02 07 03 17`.
  - Updated `proto/el15_atk_proto.c` to echo request `dev_id` on `0x00` broadcast identify (matching stock byte-for-byte) and updated ASan/UBSan test assertion in `tests/host/test_el15.c`.
  - Measured live idle USB-C power draw via inline ATORCH T3 (`0.6.0-scpi`) across `MENU/CC/CV/CR/CP/CAP/DCR` (`5.183–5.188 V`, `190.5–214.0 mA`, `0.990–1.022 W`, `22–29 mV` ripple, `Ths=28.7 °C` at `24.6 °C` ambient) and recorded in `docs/RESEARCH.md`.
- **Compile-Gated `atk-xtool` BT Compatibility & Interactive `GRAPHS` Pause/Zoom/Pan/Popup (`proto/el15_atk_proto.{h,c}`, `ui/el15_plot_ctrl.{h,c}`, `core/el15_hist.{h,c}`, `ui/el15_ui.{h,c}`, `tests/host/test_el15.c`):**
  - Implemented `proto/el15_atk_proto.{h,c}` gated by `EL15_ENABLE_ATK_PROTO` (`Makefile` `ATK_PROTO=1|0`, default `1`): supports all 9 verified `atk-xtool` opcodes (`0x00`, `0x02..0x0A`), auto-demuxes `0xAF` binary frames from ASCII SCPI on `USART1` BT with a `100 ms` truncated-frame timeout, and enforces `el15_ctrl_*`/`el15_safety_*` P1 guards (`1,840 B` Flash, `56 B` SRAM; `0 B` when `ATK_PROTO=0`).
  - Added generalized span query `vEl15HistQuerySpanCol()` and `u32El15HistMaxAge_ms()` to `core/el15_hist.{h,c}` so zoomed viewports seamlessly pan across Tier 1 (`200 Hz`, `<= 15 s`) into Tier 2 (`10 Hz` `min/max/avg`, `15..300 s`).
  - Implemented `ui/el15_plot_ctrl.{h,c}` and updated `ui/el15_ui.c`: `OK` freezes a `60 KiB` full-history snapshot while live recording continues uninterrupted; `▲`/`▼` zooms `5/15/30/60/300 s` anchored on the cursor timestamp; `◀`/`▶` moves the crosshair and pans past viewport edges to hard stops at `START` (oldest sample) / `END` (`0.0 s`) with an auto-flipping exact-value popup (`Δt`, `V`/`min..max`, `I`, `P`); `↩` exits Pause to `LIVE` (and exits `GRAPHS` when already `LIVE`).
  - Verified `11 / 11` ASan/UBSan C test suites and both `ATK_PROTO=0` (`51,132 B` text) and `ATK_PROTO=1` (`52,972 B` text, `152,496 B` bss, `52,989 B` `.atk`, DFU `--dry-run` verified).
- **USB-CDC Single-Cable Transport, Full Peripheral BSP, Option A Multi-Screen UI, LittleFS Storage & SRAM-Commit SCPI OTA:**
  - Verified all 9 physical keypad GPIO pins directly from `v2_seg1.bin:0x08019914..0x0801994B` (`PE15, PE14, PB11, PE13, PB10, PB0, PE12, PB1, PD8`) and verified `LTD2220` 3-channel MUX sequence (`0x90`/`0xA0`/`0xB0` at `EXINT3 0x08001384`).
  - Implemented `bsp/at32f403a/el15_usbd_cdc.{h,c}` (zero-heap AT32F403A Full-Speed CDC-ACM using `HICK48` + `ACC` SOF auto-calibration at `240 MHz` SCLK) and wired it into both Stage 0 `dumper/dumper_main.c` (`2,788 B` `.text`, `2,809 B` `.atk`) and `app/el15_main.c` SCPI channel 0; added POSIX `termios` `SerialCdcTransport` (`--port`, `--reboot-dfu`) to `tools/el15_backup.py` and verified `1,024 KiB` E2E over a live PTY.
  - Implemented `bsp/at32f403a/el15_bsp_io.{h,c}` (`SPI4` `PE2..6`, remapped `USART1` `PB6/PB7` @ `115200` bps BT, `DAC_OUT1/2` `PA4/PA5`, `ADC2_IN6` `PA6`, `PA1` 4W sense, `TMR3_CH4` `PC9` 1 kHz BL PWM, and 9-key sampler).
  - Implemented `ui/el15_ui.{h,c}` + `ui/el15_font5x7.h` (Option A zero-heap `320×16` strip renderer for `MAIN`, `MODE` + NVS profile banner, `LOAD`, `PLOT` `5/15/30/60/300 s`, `BATT`, and `FAULT` screens; ASan/UBSan verified across all 6 screens).
  - Vendored zero-heap `third_party/littlefs/` (`BSD-3-Clause`, `-DLFS_NO_MALLOC`), implemented SRAM-resident `.ramfunc` NZW Flash driver `bsp/at32f403a/el15_flash_nzw.{h,c}` (hard-bounded `[0x08040000..0x080F9FFF]` + `xEl15FlashOtaCommitFromRam` bounded `[0x08001000..0x0801FFFF]`), `core/el15_storage.{h,c}` (atomic profile persistence, `24 B` CRC-8 session log, freestanding fault event log), and `core/el15_ota.{h,c}` (`SYSTem:OTA:{BEGin,DATA,POSition?,VERify?,STATus?,ABORt,COMMit}` + `DATA:LOG:{COUNt?,CLEar}`); verified on a strict `1 → 0` NOR Flash simulator under ASan/UBSan.
  - Complete cross-compiled ARM image `build/el15_open.elf`: **`50,160 B` (`49.0 KiB`, `39.5%`)** of `124 KiB` ZW Flash (`0x08001000..0x0801FFFF`), **`92,976 B` (`90.8 KiB`, `40.5%`)** of `224 KiB` SRAM (including `60 KiB` history ring + `10 KiB` strip buffer + `8 KiB` guaranteed stack + `516 B` `.ramfunc`), **`0 B` heap**, packed to `build/el15_open.atk` (`50,173 B`, 896 DFU chunks, `--dry-run` verified).
- **Full ARM Cross-Compiled Open Firmware (`build/el15_open.atk`), History Ring, Auto-Detect ADC, XMC LCD & Strip Renderer:**
  - Verified full freestanding Cortex-M4F build (`make arm-all`): `build/el15_open.elf` (`text=24,724 B`, `data=72 B`, `bss=90,176 B`, `0 B` heap, fits in `19.5%` of `124 KiB` ZW Flash and `39.3%` of `224 KiB` SRAM) packed to `build/el15_open.atk` (`24,813 B`, `MSP=0x20038000`, `Reset=0x0800118D`, DFU `--dry-run` verified).
  - Implemented `core/el15_hist.{h,c}`: `60 KiB` static 2-tier non-clearing `5/15/30/60/300 s` history ring (Tier 1: `200 Hz × 15 s` = `3,000 × 8 B = 24,000 B` at `0.1 mV / 0.1 mA`; Tier 2: `10 Hz × 300 s` = `3,000 × 12 B = 36,000 B` `min`/`max`/`avg` envelope preserving `5 ms` spikes across interval changes).
  - Implemented `core/el15_adc_drv.{h,c}`: hardware-agnostic `SPI4` 24-bit ADC driver with runtime auto-detection of **HW 1.x (`SC1641` / AD7793-compat)** and **HW 2.x (`LTD2220` / ADS1220-compat)** plus `40..2000 SPS` Turbo rate selection and MUX switching.
  - Implemented `ui/el15_gfx_strip.{h,c}` (Option A zero-heap `320×16` RGB565 strip-clipped rasterizer = `10,240 B`), `bsp/at32f403a/el15_lcd_xmc.{h,c}` (direct 8-bit 8080 parallel XMC `ST7789` driver with `+35` column offset and `TMR3_CH4` backlight PWM), `bsp/at32f403a/el15_bsp_clk.{h,c}` (verified `240 MHz` PLL init), and `bsp/at32f403a/el15_libc_min.c` + `inc_freestanding/*.h` (zero-heap freestanding C runtime with 64-bit overflow-safe float formatting).
  - Extended `proto/el15_scpi.{h,c}` with `PROFile:LOAD`, `PROFile:ACTive?`, `DISPlay:BRIGhtness`, `DISPlay:DIM:LEVel`, `DISPlay:SAVer:TIMe`, `DISPlay:STATe?`, `DISPlay:PLOT:WINDow`, `SYSTem:BOOT:MODE`, and `SENSe:SAMPling:RATE`; verified in `tests/host/test_el15.c` (ASan/UBSan) and live TCP E2E against `build/el15_sim`.
  - Standardized `core/credentials.example.h` (renamed from `credentials.h.example` to match `ate-pdu-ext6ch` / `esp-tether`) with optional `#if __has_include("credentials.h")` in `core/el15_config.h`.
- **AGPLv3 License & Public-Repo Privacy Hygiene (`LICENSE`, `.gitignore`, `core/credentials.example.h`, `README.md`):**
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
