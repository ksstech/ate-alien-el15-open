# TODO & Living Backlog — Alientek EL15 Open Firmware

This file tracks planned firmware work, hardware verification gates, tooling tasks, and completed milestones.
Follow strict development priority order: **P1 Safety → P2 Reliability → P3 Performance → P4 Efficiency → P5 Documentation Sync**.

---

## 1. Stage 0 — Mandatory Pre-Flash Backup (Must Complete Before First Custom App Flash)

- [x] **`.atk` container tool (`tools/atk_tool.py`):** Inspect, unpack (XOR `A0 63 D0 3C`), and pack `.atk` images; verified on official `atk_el15_v1.8.atk` and `build/el15_dumper.atk`.
- [x] **USB-HID DFU flasher (`tools/el15_flash.py`):** `AF 10`–`AF 15` (`2E3C:5745`), dry-run checksum verified on `atk_el15_v1.8.atk` and `el15_dumper.atk`.
- [x] **Stage 0 read-only dumper skeleton & backup client (`dumper/dumper_main.c`, `tools/el15_backup.py`):** Compiles to `1,044 B` `.text` (`1,057 B` `.atk`), `1,024 KiB` default, CRC32 chunks + SHA-256 manifest verified in `--mock` mode.
- [x] **Replace `USART1` placeholder in `dumper/dumper_main.c` with `USBD` (`0x40005C00`):** Implemented zero-heap AT32F403A Full-Speed USB-CDC (`bsp/at32f403a/el15_usbd_cdc.{h,c}`, `HICK48` + `ACC` SOF auto-calibration at `240 MHz` SCLK) and wired into `dumper/dumper_main.c` (`2,788 B` `.text`, `2,809 B` `.atk`).
- [x] **Implement serial/USB transport in `tools/el15_backup.py`:** Added POSIX `termios` `SerialCdcTransport` (`--port`, `--reboot-dfu`, 3× retry per chunk) and verified full `1,024 KiB` E2E capture over a live POSIX PTY.
- [x] **Beginner conversion guide (`docs/CONVERSION_GUIDE.md`):** Added step-by-step walkthrough covering **macOS, Linux, and Windows** toolchain install, host tests, DFU probe, mandatory double-read Stage 0 backup, initial flash, SCPI verification, cross-platform OTA updates, stock recovery, and troubleshooting; validated end-to-end on a second unmodified EL15 HW 2.0 unit (`ST7789V` `0x858552`).

---

## 2. Core Firmware Architecture & Coding Standard Alignment

- [ ] **Refactor existing C modules to approved style (Option 2 FreeRTOS/z-comp Hungarian + Option 3 physical unit suffixes):** Apply `xModFunc` / `vModFunc` / `bModFunc`, `u32Val_mV`, `_mA`, `_uA`, `_mW`, `_mOhm`, `_Wh`, `_Ah`, `_degC`, `_ms`, `_us`, and short factual comments across `core/`, `proto/`, `dumper/`, `app/`, and `sim/`.
- [x] **Freestanding minimal `libc` link for `make arm-fw`:** Implemented zero-heap `bsp/at32f403a/el15_libc_min.c` + `inc_freestanding/*.h` so `build/el15_open.atk` cross-compiles cleanly with `arm-none-eabi-gcc` (`text=24,724 B`, `data=72 B`, `bss=90,176 B`, `0 B` heap).
- [ ] **AT32F403AVGT7 Clock & BSP Drivers (`bsp/at32f403a/`):**
  - [x] Implement `CRM` init (`bsp/at32f403a/el15_bsp_clk.{h,c}`) matching verified `v2_seg2:0x080398FC` (`HEXT 8 MHz → PLL ×30 = 240 MHz`, `HCLK = 240 MHz`, `PCLK2 = 120 MHz`, `PCLK1 = 30 MHz`).
  - [x] Implement `USBD` (`0x40005C00`) USB-CDC SCPI transport (`bsp/at32f403a/el15_usbd_cdc.{h,c}` with `HICK48` + `ACC` SOF auto-calibration; single-cable USB-C power + SCPI).
  - [x] Implement `USART1` (`PB6`/`PB7` @ `115200` bps) BT transport (`bsp/at32f403a/el15_bsp_io.{h,c}`, wired to SCPI channel 1).
  - [x] Implement hardware-agnostic `SPI4` 24-bit ADC auto-detect driver (`core/el15_adc_drv.{h,c}`) + `SPI4` BSP (`bsp/at32f403a/el15_bsp_io.{h,c}`) supporting **both HW 1.x (`SC1641`)** and **HW 2.x (`LTD2220`)** in one binary.
  - [x] Implement `SENSe:SAMPling:RATE` and 2-tier `min`/`max`/`avg` transient envelope capture (`core/el15_hist.{h,c}`).
  - [x] Implement `DAC_OUT1/2` (`PA4`/`PA5`), `ADC2_IN6` (`PA6`), `PA1` 4-wire XT30 sense switch, and `TMR3_CH4` (`PC9`) 1 kHz backlight PWM (`bsp/at32f403a/el15_bsp_io.{h,c}`).
  - [x] Verify all 9 physical keypad pins + silkscreen labels live (`K0=PE15 ⚙`, `K1=PE14 ▲`, `K2=PB11 ⌂`, `K3=PE13 ◀`, `K4=PB10 OK`, `K5=PB0 ▶`, `K6=PE12 ↩`, `K7=PB1 ▼`, `K8=PD8 ⏻`) and wire full debounced UI navigation + BT toggle.
  - [x] Implement `TMR1_CH2` (`PA9`, `4 kHz`, shared with `PA10` piezo buzzer) cooling fan PWM + `SYST:FAN:PWM` step override (`0% → 100% → AUTO` verified live on ATORCH T3: `157.1 mA` → `266.3 mA`), `ADC2_IN6` (`PA6`) live NTC temperature (`26.5..28.6 °C`), and read-only OEM factory calibration loader (`core/el15_cal.{h,c}`, sector `501` @ `0x080FA800`).

---

## 3. Extra Flash Features (`304 KiB` Verified-Safe NZW Flash: `0x08062000..0x080ADFFF`)

> **Silicon Constraint (AT32F403A AN0023):** No hardware Read-While-Write (RWW) across internal Flash. All NZW erase/program helpers execute from `.ramfunc` (SRAM) with load safety guarantees.

- [x] **LittleFS (`-DLFS_NO_MALLOC`) on NZW Flash (`0x08062000..0x080ADFFF`, `152 × 2 KiB` verified empty sectors):**
  - [x] Vendored `third_party/littlefs/` (`BSD-3-Clause`, zero heap) from `ate-atorch-t3-open`.
  - [x] Implemented SRAM-resident `.ramfunc` `bsp/at32f403a/el15_flash_nzw.{h,c}` hard-bounded strictly inside `[0x08062000..0x080ADFFF]` (never touching `< 0x08020000` ZW, `0x08020000..0x08061FFF` stock `seg2`, `0x080C8000..0x080D0FFF` real `36 KiB` DFU bootloader, or `0x080E1000..0x080FFFFF` OEM calibration/identity).
  - [x] Implemented `core/el15_storage.{h,c}`: atomic `/cfg/settings.bin` & `/cfg/profiles.bin` NVS persistence, `24 B` CRC-8 circular session history (`/log/session.bin`), and freestanding fault/error event log (`/log/events.bin`) with `DATA:LOG:COUNt?` / `DATA:LOG:CLEar` (verified on strict `1 → 0` NOR Flash simulator under ASan/UBSan).
- [x] **OTA via SCPI over Bluetooth & USB-CDC (`core/el15_ota.{h,c}`, `xEl15FlashOtaCommitFromRam`):**
  - [x] Implemented Stage-Verify-Then-RAM-Commit OTA (`SYSTem:OTA:{BEGin,DATA,POSition?,VERify?,STATus?,ABORt,COMMit}` gated by `SYST:DIAG ON`, load forced OFF, full CRC32 + Cortex-M4 vector table validation, committing strictly inside `0x08001000..0x0801FFFF` without touching the `4 KiB` stock bootloader).

---

## 4. On-Device GUI (Option A Approved: Native Direct XMC + Strip Renderer)

- [x] **Direct XMC LCD driver (`bsp/at32f403a/el15_lcd_xmc.{h,c}`):** Implemented 8-bit 8080 parallel (`CMD=0x60000000`, `DATA=0x60020000`, `ST7789` `170×320` +35 col offset, `PC8` RST, `PC9` `TMR3_CH4` BL).
- [x] **Strip-clipped C rasterizer & 16-screen Focus Ring UI (`ui/el15_gfx_strip.{h,c}`, `ui/el15_fonts.h`, `ui/el15_ui.{h,c}`, `app/el15_main.c`):** Implemented zero-heap `320×16` RGB565 (`10,240 B`) renderer with 2-bit AA auto-fit `AvenirNext-DemiBold` fonts + pixel-crafted `7×12` physical EL15 keycap icons (`▲▼◀▶↩⚙⌂⏻`), flat borderless elevated cards, 2 px cyan Focus Ring across all 16 screens, 8-level navigation stack (`↩` 1-level-up / abort, `OK` drill-down / save & persist to LittleFS `/cfg/settings.bin`), `⏻` long-press Keypad Lock (`LCK`), `⌂` long-press Display Sleep, and D-pad auto-repeat (ASan/UBSan verified).
- [x] **Non-clearing `5 / 15 / 30 / 60 / 300 s` history ring buffer (`core/el15_hist.{h,c}`):**
  - [x] Tier 1: `200 Hz × 15 s` (`3,000 × 8 B = 24,000 B`) fixed-point `0.1 mV` / `0.1 mA` raw transient ring.
  - [x] Tier 2: `10 Hz × 300 s` (`3,000 × 12 B = 36,000 B`) `min`/`max`/`avg` envelope ring.
  - [x] Switching intervals (`DISP:PLOT:WIND`) updates read cursor only — **never clears buffer**; min/max bars preserve `5 ms` spikes on `300 s` view (ASan/UBSan verified).
- [x] **Persistent predefined test profiles (`core/el15_profile.{h,c}`, `ui/el15_ui.c`, `proto/el15_scpi.c`):** Implemented 8 CRC32-verified NVS profiles (`P0..P7`) persisted in LittleFS (`/cfg/profiles.bin`) with `MAIN` valid-only `◀/▶` cycling, direct **`EDIT PROFILE P#`** screen (`Name`, `Mode`, `Setpoint`, `Cutoff`, `OVP/OCP/OPP/OTP`, `2W/4W`, auto-persisting without disturbing live load), 14-char **Profile Name Popover**, and `PROF:{LOAD,SAV,DEL,LIST?,ACT?}` SCPI commands.
- [x] **ISO 9241-13 Focus-Linked Context Help & 9-Category SCPI Help System (`core/el15_help.{h,c}`, `ui/el15_ui.c`, `proto/el15_scpi.c`, `docs/scpi/command-reference.md`):** Implemented `Hold ⚙ >= 1.0 s` 2-page Context Help mapped to `(eScreen, u8Focus)`, on-device `3 × 3` SCPI Topic Matrix + scrollable topic viewer (`DIAG → SCPI HELP` / `Hold ⚙ → Page 2 → OK`), `SYST:HELP:{TOP?,<topic>,HEAD?,SYNT?,JSON?}` matching `ate-atorch-t3-open`, and full categorized `docs/scpi/command-reference.md`.
- [x] **Display dimming, screen saver & auto-wakeup FSM (`core/el15_disp_pwr.{h,c}`):** Implemented verified `TMR3_CH4` PWM duty curve (`lvl*9 + 10`), configurable dim/sleep delays, auto-wakeup on `KEY`/`ALARM`/`ERROR`/`CYCLE_END`, and `DISP:BRIG` / `DISP:DIM:LEV` / `DISP:SAV:TIM` / `DISP:STAT?` SCPI commands.
- [x] **Optional compile-gated `atk-xtool` BT compatibility (`proto/el15_atk_proto.{h,c}`, `ATK_PROTO=1|0`):** Implemented all 9 opcodes (`0x00`, `0x02..0x0A`) with `0xAF`-vs-ASCII auto-demux on `USART1` BT, `100 ms` partial-frame timeout, P1 fault/mode guards, and verbatim `protocol.md` ASan/UBSan tests (`1,840 B` Flash, `56 B` SRAM; `0 B` when `ATK_PROTO=0`).
- [x] **Interactive `GRAPHS` (`PLOT`) pause, zoom, pan, cursor & popup (`ui/el15_plot_ctrl.{h,c}`, `core/el15_hist.{h,c}`, `ui/el15_ui.c`):** Implemented full `60 KiB` freeze snapshot (`OK` pause, `◀/▶` cursor + edge pan across Tier 1 → Tier 2 + `START`/`END` hard clamp, `▲/▼` cursor-anchored period zoom, `↩` Pause → Live → Exit, and auto-flipping exact-value popup; ASan/UBSan verified).
- [x] **Boot-standby `MAIN` screen SCPI setting (`SYSTem:BOOT:MODE`):** Implemented `MAIN|CC|CV|CR|CP|BATT|DCR` SCPI setting and `MAIN` standby voltmeter screen in `ui/el15_ui.c`.
- [x] **Microscope GUI Optical Audit & Screen-by-Screen Ergonomic Redesign (`v0.1.12` → `v0.1.16`):** Captured all screens live under `VMS800S` microscope across 6 iterations (`v0.1.11` → `v0.1.16`), fixed P2 `vEl15DispPwrTick` underflow, completely removed tiny `Sm7x12` (`120,268 B` / `124 KiB` ZW Flash), upgraded all 16 screens, `22 px` Top Bar, `20 px` centered/spaced Footer/Toast, and all list columns (`PROT`, `PROFILES`, `PROF_EDIT`, `COMM`, `SYSTEM`, `MODE`) to proportional-advance hollow-zero `Md10x16` + `10×16` physical keycap icons (`▲▼◀▶↩⚙⌂⏻`), added tabular-digit + tight-decimal metrics on `Lg14x24`/`Xl18x30` with metrology-honest `0.0000A -> 10.000A` right-flush Layout B, and verified live under the microscope (`0,"No error"`).
- [ ] **Idle power optimization (`SYST:POW:ECO`):** Auto screen dim/sleep, `WFI` idle, progressive soft-start fan ramp to reduce USB-C inrush.

---

## 5. Companion Clients (`web/` & Low-Priority `$0/yr` iOS) — Low Priority

- [ ] **(Low Priority) Expand `web/index.html` (`trio-panel-5k6w` style):** Add live `5/15/30/60/300 s` canvas plot, Web Serial read loop, Web Bluetooth GATT (`FFF0` / NUS) implementation, and `SYST:HELP:JSON?` command help drawer.
- [ ] **(Low Priority) `$0/yr` iOS path:** Package `web/` as an installable PWA (works in iOS Bluefy over BLE or iOS Safari over LAN WebSocket gateway; zero `$99/yr` Apple Developer fee).

---

## 6. Open Hardware Checks (When EL15 Unit Returns to Bench)

- [x] Probe `AF 10` via `tools/el15_flash.py probe` and record exact device ID, HW revision (`1.x` vs `2.x`), and stock bootloader behavior (`07 03 14 01` = HW `2.0`, bootloader date `2025-02-20`; `AF 11` requires HW byte `0x14` matching `DF 10`).
- [x] Run Stage 0 `dumper/` + `tools/el15_backup.py` and archive double-read SHA-256 verified full `1,024 KiB` dump (`backup_el15/`, gitignored) — discovered real `36 KiB` USB-HID DFU bootloader at `0x080C8000..0x080D0FFF`, OEM NV at `0x080AF000` / `0x080E1000..0x080FBFFF`, and unit identity at `0x080FF800`; updated `el15_flash_nzw.h` LittleFS ceiling to `0x08062000..0x080ADFFF` (`304 KiB` verified empty NZW).
- [x] Verify exact `0x1FFFF7E0` Flash size register (`1024 KiB`) and `EOPB0` option byte (`0xFE`/`0x01` = `128 KiB` ZW / `224 KiB` SRAM; `FAP=0xFF` SWD readout locked).
- [x] Confirm stock DFU `AF 12` for `0xA0` leaves `0x08020000..0x080FFFFF` (`seg2`, `36 KiB` DFU bootloader, and OEM calibration) untouched.
- [x] **Verify unmapped GPIO nets on live HW 2.0 silicon (gate forced OFF):** Confirmed `JD9853` LCD (`0x985300`), `LTD2220` SPI4 Mode 1, `PA9` (`TMR1_CH2` fan PWM), `PA10` (`TMR1_CH3` buzzer), `PB3` (`TMR2_CH2` aux PWM), `PC9` (`TMR3_CH4` BL), `PA6` (`ADC2_IN6` NTC `B=3950`), `PB6/7/8` BT (`USART1` + AT enable), `PA1` (bank-2 current enable), `PA2` (`CC/CV` loop mux), `PE1` (analog front-end enable), and all 9 physical buttons (`K0..K8`).
- [x] Measure live stock idle USB-C current draw (`191–214 mA`, `0.99–1.02 W`) and live open-firmware fan sweep (`0% = 157.1 mA / 0.827 W` through `100% = 266.3 mA / 1.390 W`) via inline ATORCH T3; active-load measurements pending live DUT.
- [x] Verify live passive voltmeter accuracy (`0.20–11.00 V` vs Keysight 34465A: `-2.62 mV` at `5.00 V` `40 SPS`, `0.0000 A` leakage), live `PB9` polarity sense (`0` @ `0 V` → `1` @ `+3.0 V`), live `OVP`/`OCP`/`OPP`/`UVP` protection trips (`DAC_D12RD = 0x0FFF0000` hard-OFF), active-load regulation (`CC` single-bank `0.10–1.20 A` & dual-bank `1.50–2.00 A` handover, `CR 20 Ω`, `CP 5 W`, `CV 6 V/8 V`, `18 W` sustained `1.80001 A`), OEM Sector `511` real `HW2.0` + factory serial `*IDN?`, live 2-step `DCR` pulse (`43.38 mΩ` vs `42.45 mΩ` 34465A ref, `+0.93 mΩ`), and `4 kHz` `PA10` piezo buzzer (`v0.1.9`).
- [x] Verify `v0.1.10` adaptive MUX-settle discard (`1200 SPS` default / `2000 SPS` = `200–250 Hz` matching `40 SPS` accuracy within `0.4 mV` at `30 V`, `0.016–0.041%` across `5–40 V` vs Keysight 34465A) and **`93 W` sustained dual-bank thermal soak** (`24 V × 3.90 A` = `3.9000 A`, `<= 1.0 mA` / `0.025%` vs EA-PS 2342-06B, automatic cooling fan ramp `0 → 1 → 2 → 3` from `33.3 → 58.3 °C`, `0,"No error"`).
- [x] **Cross-unit HW 2.0 (`ST7789V` `0x858552`) validation, 27-screen live hardware gallery (`docs/screenshots/`) & `1280×640` GitHub social banner (`docs/assets/github-social-banner.png`):** Verified auto-detected `ST7789V` display, untouched OEM Sectors `501`/`502`/`511` calibration (`0.71 mV` spread `40..2000 SPS`, `CC` `0.25–3.00 A`, `CR`/`CP`/`CV`/`DCR`), and hands-free SCPI OTA on a second independent EL15 board.
- [ ] Run full `150 W` thermal/fan soak test (requires `> 100 W` bench supply), test Windows host tools on physical Windows 10/11, and verify physical HW 1.x (`SC1641`) silicon when available.

---

## 7. Deferred Audit Backlog (Tracked from Round 1 Audit)

- [x] **`B-06` (P4 Efficiency):** Implemented deterministic 120-rule lossless BPE compression (`tools/gen_help_bpe.py`, `core/el15_help_data.h`, `core/el15_help.{h,c}`, `ui/el15_ui.c`) across all 9 SCPI help topics and all 54 focus/global help cards (`-4,208 B` ZW Flash, `0 B` heap, `0 B` extra SRAM, 100% bit-exact match); combined with `-flto=auto`, hardware FP32 + error-feedback 64-bit integer `Ah`/`Wh` integrators (`0 B` soft-FP64), and compact SCPI descriptors, total ZW Flash dropped `-13,016 B` to `111,304 B` (`15,672 B` = `15.3 KiB` free, `ATK_PROTO=1`).
- [ ] **`B-08` (P4 Efficiency):** Evaluate moving bulky help strings/tables into NZW Flash (`0x08020000+`) via a dedicated linker section if ZW slot approaches capacity (`14.0 KiB` CI / `14.4 KiB` local currently free at `v0.2.0`; see [docs/GROUP_B_FEASIBILITY.md](GROUP_B_FEASIBILITY.md) — hold until `< 4 KiB` free ZW).
- [x] **`C-07` (P3 Functionality):** Implemented transient/dynamic load pulse mode (`TRANsient:MODE CONT|PULS|TOGG`, `ALEV`, `BLEV`, `FREQ`, `DCYC`, `PWID`, `STAT?`, `*TRG`, `TRIG`, `TMR5` `10 µs` ISR, dual-bank precomputation lock, `el15SCR_TRAN` UI, `18/18` `EL15_PERF=0` & `19/19` `EL15_PERF=1` ASan/UBSan PASS; CI Run `52447008948` `14.2.rel1`: `118,932 B` `ATK=1` / `8,044 B` free ZW) and verified live on HW 2.0 @ `240 MHz` (Load OFF, `0,"No error"`): zero `DWT->CYCCNT` regression (`ctrl_200hz = 1.57 µs`, `LOAD` `loop_iter.max = 2.29 ms`), live Load-OFF `TRAN:*` & `DIAG:SCR 16` verified, clean CI `14.2.rel1` `EL15_PERF=0` binary restored via OTA; active loaded oscilloscope pulse check pending attended bench test.
- [ ] **`C-08` (P3 Functionality):** Add programmable sequence/list mode (`LIST:*`) and timed test cycle auto-stop (`SOURce:TIMer`) with display wake on cycle end.
- [x] **`C-09` (P3 Functionality):** Implemented SCPI waveform/history trace export (`TRACe:FREEze`, `TRACe:POINts?`, `TRACe:DATA?`, `core/el15_hist.{h,c}`, `proto/el15_scpi.{h,c}`, `app/el15_main.c`, `0 B` extra buffer SRAM, `17/17` `EL15_PERF=0` & `18/18` `EL15_PERF=1` ASan/UBSan PASS; CI Run `52391516126` `14.2.rel1`: `114,028 B` `ATK=1` / `12,948 B` free ZW) and verified live on HW 2.0 @ `240 MHz` (Load OFF, `0,"No error"`): zero `DWT->CYCCNT` regression (`ctrl_200hz = 1.57 µs`, `LOAD`/`PLOT` `loop_iter.max <= 2.53 ms`), `TRAC:DATA? 1,0,32` `0.753 ms`, `2,0,16` `0.727 ms`; clean CI `14.2.rel1` `EL15_PERF=0` binary restored via OTA.
- [ ] **`D-01 / Ed25519` (P4 Security — Opt-in):** Add compile-gated (`EL15_OTA_SIGN=1`) Ed25519 signature verification over the OTA image header & payload for deployments requiring cryptographic firmware signing.
- [x] **`G-07` / `P3-1` & `P3-2` (P3 Functionality & Guard — Phase 3):** Implemented P1-safe RAM-buffered session log producer (`core/el15_sess_log.{h,c}`, `256 × 24 B = 6,144 B` static SRAM, adaptive `2:1` fold decimation, exact integer `Ah`/`Wh` counters with `UINT32_MAX` saturation, `0` Flash writes while `load_on == true`, per-op WDT reload + `!load_on` gates in `xNzwWr`/`xNzwEr`/`DATA:LOG:CLE`, batch LittleFS flush `xEl15StorageAppendSessionBatch()` with checked rotation & error resync across all 6 run-end triggers, `15/15` ASan/UBSan tests PASS, `112,568 B` `ATK_PROTO=1` / `14,408 B` free ZW Flash, `165,528 B` SRAM) and `P3-2` help body-line `_Static_assert` + tail-skip fix (`tools/gen_help_bpe.py`, `ui/el15_ui.c`).
- [x] **Live Silicon DWT `CYCCNT` Timing Verification:** Measured apples-to-apples `240 MHz` AT32F403A silicon A/B benchmarks on live HW 2.0 (`8922542` vs `ffa4cb8`, `arm-none-eabi-gcc 16.2.0`, `EL15_PERF=1`, `tools/el15_perf_ab.py`, `0,"No error"`): `ctrl_200hz` **`6.45 → 1.63 µs` avg (`-74.7%`, `4.0×` faster)** / `6.87 → 2.09 µs` max (`-69.6%`); `sess_tick` **`0.25 µs` avg / `0.86 µs` max**; `ui_frame` `LOAD` `18.20 → 17.62 ms` (`-3.2%`), `PLOT` `15.82 → 15.35 ms` (`-3.0%`), `ui_topbar` `2.36 → 2.33 ms` (`-1.2%`), `MENU+HELP` BPE `29.13 → 29.57 ms` (`+1.5%`); `scpi_burst` **`4,828.75 → 1,973.15 µs` avg (`-59.1%`) / `174.64 → 21.51 ms` max (`-87.7%`)**.
- [x] **`P4-RT-01` (P1/P3 Real-Time — Non-Blocking Strip-Sliced UI Rendering):** Implemented zero-heap strip-sliced UI rendering & immediate P1 fault preemption (`ui/el15_ui.{h,c}`, `app/el15_main.c`, `tests/host/test_el15.c`, `16/16` `EL15_PERF=0` & `17/17` `EL15_PERF=1` ASan/UBSan PASS; CI Run `52385250603` `14.2.rel1`: `112,668 B` `ATK_PROTO=1` [`-380 B`, `14,308 B` free ZW]) and verified live on HW 2.0 @ `240 MHz` (`DWT->CYCCNT`, `0,"No error"`): `loop_iter.max` dropped **`17.62 → 2.29 ms` (`-87.0%`)** on `LOAD` (`ctrl_200hz`: `341 → 400`, exact `200.0 Hz`), **`15.44 → 2.57 ms` (`-83.3%`)** on `PLOT` (`360 → 400`, exact `200.0 Hz`), **`29.58 → 4.02 ms` (`-86.4%`)** on `MENU+HELP` (`302 → 379`, `189.5 Hz`), and **`2.34 → 2.29 ms`** on `SCPI_TOPIC` (`399`, `199.5 Hz`); clean CI `14.2.rel1` `EL15_PERF=0` production binary restored and verified via OTA.
- [x] **`F-CI-01` (P2 Reliability — CI Toolchain Drift):** Pinned official Arm GNU Toolchain `14.2.rel1` (`arm-gnu-toolchain-14.2.rel1-x86_64-arm-none-eabi.tar.xz`, SHA-256 `62a63b98...`) in `.github/workflows/ci.yml` and `.github/workflows/release.yml`, printing compiler version + `arm-none-eabi-size` in CI summary and release notes; latest live HW 2.0 hardware verification completed on CI Run `52385250603` (`026f933`) production artifact (`el15_open.bin`, `112,668 B`, `EL15_PERF=0`, SHA-256 verified, `0,"No error"`).
- [x] **CI Actions Node 20 Deprecation:** Updated pinned 40-char SHAs for `actions/checkout` (`v7.0.1`), `actions/upload-artifact` (`v7.0.2`), `actions/download-artifact` (`v8.0.2`), and `actions/setup-python` (`v7.1.0`) to Node 24-compatible releases.
