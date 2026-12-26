# TODO & Living Backlog — Alientek EL15 Open Firmware

This file tracks planned firmware work, hardware verification gates, tooling tasks, and completed milestones.
Follow strict development priority order: **P1 Safety → P2 Reliability → P3 Performance → P4 Efficiency → P5 Documentation Sync**.

---

## 1. Stage 0 — Mandatory Pre-Flash Backup (Must Complete Before First Custom App Flash)

- [x] **`.atk` container tool (`tools/atk_tool.py`):** Inspect, unpack (XOR `A0 63 D0 3C`), and pack `.atk` images; verified on official `atk_el15_v1.8.atk` and `build/el15_dumper.atk`.
- [x] **USB-HID DFU flasher (`tools/el15_flash.py`):** `AF 10`–`AF 15` (`2E3C:5745`), dry-run checksum verified on `atk_el15_v1.8.atk` and `el15_dumper.atk`.
- [x] **Stage 0 read-only dumper skeleton & backup client (`dumper/dumper_main.c`, `tools/el15_backup.py`):** Compiles to `1,044 B` `.text` (`1,057 B` `.atk`), `1,024 KiB` default, CRC32 chunks + SHA-256 manifest verified in `--mock` mode.
- [ ] **Replace `USART1` placeholder in `dumper/dumper_main.c` with `USBD` (`0x40005C00`):** Disassembly proved `USART1` (`PB6`/`PB7`) connects to the internal BT module, not USB-C. Implement minimal USB-CDC or USB-HID (`2E3C:5745`) transport in `dumper/` so Stage 0 backup runs over a single USB-C cable (and optionally document BT SPP fallback).
- [ ] **Implement serial/USB transport in `tools/el15_backup.py`:** Add live USB-CDC/HID reader matching `dumper_proto.h`, verify full `1,024 KiB` capture (`bootloader_4k.bin` + `option_bytes.bin` + `upper_flash.bin` including Bank 2 sector `501` @ `0x080FA800`).

---

## 2. Core Firmware Architecture & Coding Standard Alignment

- [ ] **Refactor existing C modules to approved style (Option 2 FreeRTOS/z-comp Hungarian + Option 3 physical unit suffixes):** Apply `xModFunc` / `vModFunc` / `bModFunc`, `u32Val_mV`, `_mA`, `_uA`, `_mW`, `_mOhm`, `_Wh`, `_Ah`, `_degC`, `_ms`, `_us`, and short factual comments across `core/`, `proto/`, `dumper/`, `app/`, and `sim/`.
- [x] **Freestanding minimal `libc` link for `make arm-fw`:** Implemented zero-heap `bsp/at32f403a/el15_libc_min.c` + `inc_freestanding/*.h` so `build/el15_open.atk` cross-compiles cleanly with `arm-none-eabi-gcc` (`text=24,724 B`, `data=72 B`, `bss=90,176 B`, `0 B` heap).
- [ ] **AT32F403AVGT7 Clock & BSP Drivers (`bsp/at32f403a/`):**
  - [x] Implement `CRM` init (`bsp/at32f403a/el15_bsp_clk.{h,c}`) matching verified `v2_seg2:0x080398FC` (`HEXT 8 MHz → PLL ×30 = 240 MHz`, `HCLK = 240 MHz`, `PCLK2 = 120 MHz`, `PCLK1 = 30 MHz`).
  - [ ] Implement `USBD` (`0x40005C00`) USB-CDC SCPI transport (single-cable USB-C power + SCPI).
  - [ ] Implement `USART1` (`PB6`/`PB7` @ `115200` bps + DMA/IRQ) dual-mode BT AT init (`BLE` + `SPP`) and transparent SCPI transport.
  - [x] Implement hardware-agnostic `SPI4` 24-bit ADC auto-detect driver (`core/el15_adc_drv.{h,c}`) supporting **both HW 1.x (`SC1641` / AD7793-compat)** and **HW 2.x (`LTD2220` / ADS1220-compat)** in one binary (`40..2000 SPS` Turbo + MUX switching; wire to AT32 `SPI4` + `PE3` `EXINT3` HAL next).
  - [x] Implement `SENSe:SAMPling:RATE` and 2-tier `min`/`max`/`avg` transient envelope capture (`core/el15_hist.{h,c}`); wire to live `PE3` `EXINT3` ISR on target.
  - [ ] Implement `DAC_OUT1/2` (`PA4`/`PA5` + `DMA2_Channel1`), `ADC2_IN6` (`PA6`), `PA1` 4-wire XT30 sense switch, `TMR1` (`PA9`/`PA10`), `TMR2` (`PB3`), and `TMR3_CH4` (`PC9`) backlight PWM.
  - [ ] Decompress Keil scatter-loaded `.data` (`0x200000E4`) in `v2_seg1.bin` to verify the exact port (`GPIOA..E`) for each of the 9 keypad `EXINT` lines (`0xFD03`).

---

## 3. Extra Flash Features (`872 KiB` NZW Flash: `0x08020000..0x080F9FFF`)

> **Silicon Constraint (AT32F403A AN0023):** No hardware Read-While-Write (RWW) across internal Flash. All NZW erase/program helpers **must execute from SRAM** (or ZW while modifying NZW) with load safety guarantees and paused fast logging during erase.

- [ ] **LittleFS (`v2.11.3`, `-DLFS_NO_MALLOC`) on NZW Flash (`0x08040000..0x080F9FFF` or `0x08060000..0x080F9FFF`):**
  - [ ] Vendor `littlefs` (`BSD-3-Clause`, zero heap) matching `ate-atorch-t3-open/vendor/littlefs/`.
  - [ ] Implement SRAM-resident `el15_bsp_lfs_{read,prog,erase_2k}` hard-bounded strictly inside NZW `[LFS_BASE .. 0x080F9FFF]` (never touching `< 0x08020000` ZW or `>= 0x080FA000` OEM calibration).
  - [ ] Implement persistent session history storage (`24 B` CRC-8 binary records, `CIRCular` rotation or `STOP` ceiling) and freestanding error/event logging when disconnected from any SCPI host (`MMEMory:*` & `DATA:LOG:*` SCPI commands).
- [ ] **OTA via SCPI over Bluetooth & USB-CDC (`EL15O1` + `LZMA1` / raw):**
  - [ ] Design Stage-Verify-Then-RAM-Commit OTA (`SYSTem:OTA:{BEGin,DATA,POS?,VERify?,COMMit,ABORt,STATus?}` gated by `SYST:DIAG ON` or local panel arm), staging into NZW LittleFS `/ota/stage.bin` and flashing `0x08001000..0x0801FFFF` from an SRAM-resident flash routine without touching the `4 KiB` stock bootloader.

---

## 4. On-Device GUI (Option A Approved: Native Direct XMC + Strip Renderer)

- [x] **Direct XMC LCD driver (`bsp/at32f403a/el15_lcd_xmc.{h,c}`):** Implemented 8-bit 8080 parallel (`CMD=0x60000000`, `DATA=0x60020000`, `ST7789` `170×320` +35 col offset, `PC8` RST, `PC9` `TMR3_CH4` BL).
- [x] **Strip-clipped C rasterizer (`ui/el15_gfx_strip.{h,c}`):** Implemented zero-heap `320×16` RGB565 (`10,240 B`) strip rasterizer; full multi-screen renderer (`ui/el15_ui.{h,c}` + bitmap font) next.
- [x] **Non-clearing `5 / 15 / 30 / 60 / 300 s` history ring buffer (`core/el15_hist.{h,c}`):**
  - [x] Tier 1: `200 Hz × 15 s` (`3,000 × 8 B = 24,000 B`) fixed-point `0.1 mV` / `0.1 mA` raw transient ring.
  - [x] Tier 2: `10 Hz × 300 s` (`3,000 × 12 B = 36,000 B`) `min`/`max`/`avg` envelope ring.
  - [x] Switching intervals (`DISP:PLOT:WIND`) updates read cursor only — **never clears buffer**; min/max bars preserve `5 ms` spikes on `300 s` view (ASan/UBSan verified).
- [x] **Persistent predefined test profiles (`core/el15_profile.{h,c}`):** Implemented 10 CRC32-verified NVS profiles with `psEl15ProfModeBanner()` and `PROF:LOAD` / `PROF:ACT?` SCPI commands (NVS LittleFS persistence wiring pending).
- [x] **Display dimming, screen saver & auto-wakeup FSM (`core/el15_disp_pwr.{h,c}`):** Implemented verified `TMR3_CH4` PWM duty curve (`lvl*9 + 10`), configurable dim/sleep delays, auto-wakeup on `KEY`/`ALARM`/`ERROR`/`CYCLE_END`, and `DISP:BRIG` / `DISP:DIM:LEV` / `DISP:SAV:TIM` / `DISP:STAT?` SCPI commands.
- [x] **Boot-standby `MAIN` screen SCPI setting (`SYSTem:BOOT:MODE`):** Implemented `MAIN|CC|CV|CR|CP|BATT|DCR` SCPI setting; on-device `ui/el15_ui.{h,c}` screen rendering pending.
- [ ] **Idle power optimization (`SYST:POW:ECO`):** Auto screen dim/sleep, `WFI` idle, progressive soft-start fan ramp to reduce USB-C inrush.

---

## 5. Companion Clients (`web/` & Low-Priority `$0/yr` iOS)

- [ ] **Expand `web/index.html` (`trio-panel-5k6w` style):** Add live `5/15/30/60/300 s` canvas plot, Web Serial read loop, Web Bluetooth GATT (`FFF0` / NUS) implementation, and `xScpiDumpJson()` command help drawer.
- [ ] **Low-priority `$0/yr` iOS path:** Package `web/` as an installable PWA (works in iOS Bluefy over BLE or iOS Safari over LAN WebSocket gateway; zero `$99/yr` Apple Developer fee).

---

## 6. Open Hardware Checks (When EL15 Unit Returns to Bench)

- [ ] Probe `AF 10` via `tools/el15_flash.py probe` and record exact device ID, HW revision (`1.x` vs `2.x`), and stock bootloader behavior.
- [ ] Run Stage 0 `dumper/` + `tools/el15_backup.py` and archive SHA-256 verified full `1,024 KiB` dump (`bootloader_4k.bin`, `option_bytes.bin`, `upper_flash.bin` including sector `501` `0x080FA800`).
- [ ] Verify exact `0x1FFFF7E0` Flash size register (`1024 KiB`) and `EOPB0` option byte (`128 KiB` ZW / `224 KiB` SRAM).
- [ ] Confirm whether stock DFU `AF 12` erases only declared segment length or full Flash bank before flashing any custom `.atk`.
- [ ] Verify unmapped GPIO nets (`PA2`, `PB8`, `PB9`, `PE1`, `PA6`, `PA9`/`PA10`, `PB3`, 9 keypad ports) with gate forced OFF.
- [ ] Measure live USB-C current draw across Scenarios 1–5 with inline ATORCH T3 to replace estimated values in `docs/RESEARCH.md`.
- [ ] Verify hardware `OVP`/`OCP`/`OPP`/`OTP`/`UVP`/Reverse trips and `WDT` reset before live 150 W testing.
