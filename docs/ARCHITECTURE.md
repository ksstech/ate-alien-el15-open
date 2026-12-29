# Alientek EL15 Open Firmware — Architecture & Memory Map

**Language:** C11 bare-metal core  
**Target MCU:** Artery Technology **`AT32F403AVGT7`** (ARM Cortex-M4F @ `240 MHz`, `HCLK = 240 MHz`, `PCLK2 = 120 MHz`, `PCLK1 = 30 MHz`, **`1,024 KiB` Flash**, **`224 KiB` SRAM** via `EOPB0` = `128 KiB` Zero-Wait / `896 KiB` Non-Zero-Wait).  
**Coding & Verification Standards:** See [CONTRIBUTING.md](../CONTRIBUTING.md).

---

## 1. Verified 1,024 KiB Flash & 224 KiB SRAM Memory Map

Verified from live Stage 0 `1,024 KiB` Flash backups (`0x1FFFF7E0 = 1024 KiB`, `EOPB0 = 0xFE`) on two HW 2.0 units and stock disassembly ([DECOMPILED_FIRMWARE.md](DECOMPILED_FIRMWARE.md), [el15_flash_nzw.h](../bsp/at32f403a/el15_flash_nzw.h)):

- With `224 KiB` SRAM enabled (`EOPB0`), `0x08000000..0x0801FFFF` (`128 KiB`) is **Zero-Wait (ZW)** Flash (full `240 MHz` execution) and `0x08020000..0x080FFFFF` (`896 KiB`) is **Non-Zero-Wait (NZW)** Flash.
- Auto-detecting HW 1.x (`SC1641`) vs HW 2.x (`LTD2220`) on `SPI4` allows a single unified binary. The complete `v0.4.0` firmware fits inside the **`124 KiB` (`126,976 B`) ZW app slot** using `-flto=auto -flto-partition=one`, hardware `fpv4-sp-d16` `float` (`0 B` soft-FP64; `40 B` `libgcc.a` total), error-feedback 64-bit integer `Ah`/`Wh` integrators, 120-rule lossless BPE help compression, strip-sliced UI rendering, and `.ramfunc` cleanly separated from `.data` via ELF `PHDRS` (`0` RWX linker segments).

| Region | Address Range | Size | Wait States | Owner / Purpose |
| --- | --- | --- | --- | --- |
| **Stage-1 Boot Stub** | `0x08000000..0x08000FFF` | `4 KiB` | ZW | **PROTECTED** — Jumps to `0x080C8000` DFU / `0x08001000` app |
| **Open Firmware App** | `0x08001000..0x0801FFFF` | `124 KiB` (`122.0 KiB` `ATK=1` / `120.2 KiB` `ATK=0`) | ZW (100% speed) | Safety supervisor, control (`CC/CV/CR/CP/BATT/DCR/TRAN/LIST/TIM`), SCPI (`TRACe:*`, `SYST:WEB:*`, `SYST:POW:ECO`), optional `atk-xtool`, USB-CDC, BT, strip-sliced 18-screen XMC UI, BPE Help, RAM session logger, HW 1.x/2.x auto-detect |
| **Stock `seg2` (Untouched)** | `0x08020000..0x08061FFF` | `264 KiB` | NZW | Preserved untouched (reclaimable for dual-region expansion; see [GROUP_B_FEASIBILITY.md](GROUP_B_FEASIBILITY.md)) |
| **LittleFS Partition** | `0x08062000..0x080ADFFF` | **`304 KiB`** (`152 × 2 KiB` sectors) | NZW | Verified `0xFF`-empty window for zero-heap `littlefs` (`-DLFS_NO_MALLOC`): `/cfg/settings.bin` (`ELS3` with `ELS2` migration), `/cfg/profiles.bin` (`ELP3`), `/cfg/seq.bin` (`ESQ1`), `/log/*`, `/ota/stage.bin`, `/web/app.gz` |
| **OEM NV + Guard Window** | `0x080AE000..0x080C7FFF` | `104 KiB` | NZW | **PROTECTED** — OEM NV (`0x080AF000`) & guard below DFU |
| **Real USB-HID DFU Bootloader** | `0x080C8000..0x080D0FFF` | `36 KiB` | NZW | **STRICTLY PROTECTED** — Stock USB-HID DFU (`2E3C:5745`) |
| **OEM Calibration & Unit ID** | `0x080D1000..0x080FFFFF` | `188 KiB` | NZW | **STRICTLY PROTECTED / READ-ONLY** — Factory ADC cal (Sector `501` @ `0x080FA800`), DAC cal (Sector `502` @ `0x080FB000`), and Unit ID (Sector `511` @ `0x080FF800`) |

### Verified `v0.4.0` Build Footprint (Authoritative Reference)

| Artifact / Memory Metric | Pinned CI (`arm-gnu-toolchain 14.2.rel1`) | Local (`arm-none-eabi-gcc 16.2.0`) | Limit / Free |
| --- | ---: | ---: | --- |
| `el15_open.bin` (`ATK_PROTO=1`, default) | **`124,924 B`** (`122.0 KiB`) | `124,552 B` (`121.6 KiB`) | `126,976 B` (`2,052 B` / `2,424 B` free ZW) |
| `el15_open_noatk.bin` (`ATK_PROTO=0`) | **`123,128 B`** (`120.2 KiB`) | `122,800 B` (`119.9 KiB`) | `126,976 B` (`3,848 B` / `4,176 B` free ZW) |
| `el15_open_perf.bin` (`EL15_PERF=1`) | `125,628 B` (`122.7 KiB`) | `125,216 B` (`122.3 KiB`) | `126,976 B` (`1,348 B` / `1,760 B` free ZW) |
| `el15_dumper.bin` (Stage 0 backup) | `3,524 B` | `3,556 B` | `16,384 B` |
| Static SRAM (`EL15_PERF=0`, `0 B` heap) | **`165,932 B`** (`162.0 KiB`, `72.3%`) | `165,932 B` | `229,376 B` (`63,444 B` / `62.0 KiB` free) |

### Static SRAM Breakdown (`224 KiB` = `229,376 B`, `0x20000000..0x20037FFF`, `0 B` Heap)
- Shared `g_uHistOta` union (`60 KiB` live 2-tier history ring + `60 KiB` `PLOT HOLD` freeze snapshot, safely aliased with `124 KiB` SRAM OTA commit buffer while Load is OFF): **`126,976 B` (`124.0 KiB`)**
- Direct XMC LCD strip buffer (`320 × 16` RGB565): **`10,240 B` (`10.0 KiB`)**
- Guaranteed main stack (`._user_stack`): **`8,196 B` (`8.0 KiB`)**
- RAM-buffered session log producer (`g_sSessLog`, `256 × 24 B` records + header): **`6,168 B` (`6.0 KiB`)**
- `.ramfunc` (`780 B`), `.data` (`296 B`), USB/BT RX rings, 2-channel SCPI contexts (`16`-deep error queues), LittleFS static buffers (`-DLFS_NO_MALLOC`), dedicated `256 B` OTA cache, UI state, web bundle metadata, fan soft-start state, and control/`TRAN`/`LIST`/profile/cal structs: **`14,352 B` (`14.0 KiB`)**

> **AT32F403A Flash Write Constraint (AN0023):** Internal Flash has no hardware Read-While-Write (RWW). All NZW erase/program functions and SRAM OTA commit execute strictly from `.ramfunc` in SRAM with per-sector watchdog reloads and Load forced OFF.

---

## 2. Layered Firmware Architecture

```text
┌─────────────────────────────────────────────────────────────────────────┐
│                    Host / Test Bench (Single Cable or BT)               │
│     USB-C (Power + SCPI/USB-CDC)         Bluetooth (SCPI/BLE + SPP)     │
└──────────────┬──────────────────────────────────────────┬───────────────┘
               │ USBD FS (0x40005C00)                     │ USART1 (115200)
               ▼                                          ▼
┌─────────────────────────────────────────────────────────────────────────┐
│  Transport Layer  (core/el15_rx_ring.{h,c}, bsp/at32f403a/)             │
│  • USB-CDC RX/TX  ──┐  Independent lock-free SPSC rings (1,024 B each)  │
│  • BT BLE/SPP     ──┘  Exact overflow-gap (-363), no spliced commands   │
│  • Single-channel control lease (SYST:LOCK:REQ?) + emergency OFF bypass │
└──────────────────────────────────┬──────────────────────────────────────┘
                                   ▼
┌─────────────────────────────────────────────────────────────────────────┐
│  Protocol Layer  (proto/el15_scpi.{h,c}, proto/el15_atk_proto.{h,c})    │
│  • Keysight EL30000 / SCPI-99 + IEEE 488.2 on vendored third_party/scpi │
│  • Auto-demuxed optional atk-xtool binary BT protocol (ATK_PROTO=1|0)   │
│  • Volatile USB-only SYST:DIAG unlock (5-min auto-relock) for OTA/DFU   │
└──────────────────────────────────┬──────────────────────────────────────┘
                                   ▼
┌─────────────────────────────────────────────────────────────────────────┐
│  Platform-Independent Core (core/ & ui/, pure C11, host-tested)         │
│  • el15_safety.{h,c}    Latched OVP/OCP/OPP/OTP/UVP/REV/NTC/EXT_IC      │
│  • el15_ctrl.{h,c}      CC/CV/CR/CP/BATT/DCR/TRAN/LIST/TIMer, fan ramp  │
│  • el15_cal.{h,c}       Read-only OEM Sector 501/502/511 cal & ID       │
│  • el15_hist.{h,c}      2-tier non-clearing 200 Hz / 10 Hz ring (60 KiB)│
│  • el15_storage.{h,c}   Atomic LittleFS settings/profiles/seq/logs/web  │
│  • el15_sess_log.{h,c}  RAM-buffered session logger (0 Flash writes ON) │
│  • el15_ota.{h,c}       CRC32 + Cortex-M4 vector staging & verify       │
│  • el15_help.{h,c}      120-rule lossless BPE context & SCPI help       │
│  • el15_ui.{h,c}        18-screen strip-sliced XMC UI + plot controller │
└──────────────────────────────────┬──────────────────────────────────────┘
                                   ▼
┌─────────────────────────────────────────────────────────────────────────┐
│  BSP & Simulator                                                        │
│  ├── bsp/at32f403a/     CRM 240 MHz, USBD-CDC, USART1, SPI4 (LTD2220 /  │
│  │                      SC1641), DAC1/2, ADC2, TMR1/2/3/5, XMC LCD, WDT │
│  └── sim/               Host-native SCPI-RAW simulator (TCP:5025)       │
└─────────────────────────────────────────────────────────────────────────┘
```

---

## 3. Key Architectural Decisions

- **Fail-Safe Power Control:** MOSFET gate and composite DAC (`PA4`/`PA5`) are forced to `0x0FFF0000` (hard-OFF) before clocks, USB, or BT initialize. Any latched fault immediately invokes `vHwGateOff()` and blocks `LOAD ON` until the physical fault clears and the user explicitly acknowledges (`INP:PROT:CLE` or front panel). Bluetooth link-loss failsafe defaults to `ON` ([core/el15_ctrl.c](../core/el15_ctrl.c#L212)).
- **Hardware-Timed Regulation & Dynamic Pulses:** The main control and measurement loop runs phase-locked at `200 Hz` (`1200 SPS` default `LTD2220` with adaptive 2-sample MUX-settle discard). Dynamic `TRANsient` pulses (`0.1–500 Hz` `CONT`/`PULS`/`TOGG`) execute inside the `TMR5` `10 µs` hardware timer ISR with precomputed single-bank DAC pairs so `PA1` never switches mid-pulse.
- **Non-Blocking Strip-Sliced UI Rendering:** `ui/el15_ui.c` renders `320×16` RGB565 strips directly over the 8-bit 8080 parallel XMC bus (`JD9853` and `ST7789V` auto-detected) using zero LVGL, yielding between strips so the `200 Hz` control loop and safety checks stay deterministic (`ctrl_200hz = 1.61 µs` avg on `240 MHz` silicon).
- **Power-Loss-Safe Persistence & Zero-Write Active Load:** All settings (`/cfg/settings.bin`), profiles (`/cfg/profiles.bin`), and `TRAN`/`LIST` sequences (`/cfg/seq.bin`) use atomic LittleFS `.tmp` + CRC32 + rename writes gated on `Load OFF`. Active run telemetry buffers in static RAM (`g_sSessLog`) and flushes in one batch when Load turns OFF.
- **Freestanding Minimal Runtime:** Bare-metal ARM builds link against [bsp/at32f403a/el15_libc_min.c](../bsp/at32f403a/el15_libc_min.c) (`inc_freestanding/`), avoiding `newlib` heap/stdio bloat and keeping `libgcc.a` at `40 B`.

---

## 4. Vendored Third-Party Components

| Directory | Upstream | License | Role |
| --- | --- | --- | --- |
| `third_party/scpi/` | `ksstech/scpi` | `MIT` | Zero-heap table-driven SCPI-99 & IEEE 488.2 parser (`scpi.c`, `scpi_ieee.c`, `scpi_line.c`) |
| `third_party/littlefs/` | `littlefs-project/littlefs` | `BSD-3-Clause` | Power-loss-safe Flash filesystem compiled with `-DLFS_NO_MALLOC` |

---

## 5. Repository Structure

```text
ate-alien-el15-open/
├── .github/workflows/       # CI (ci.yml), tagged releases (release.yml), GitHub Pages (pages.yml)
├── Makefile                 # Host ASan/UBSan tests/sim/bench + AT32F403A ELF/BIN/ATK builds
├── app/                     # Bare-metal firmware entrypoint & super-loop (el15_main.c)
├── core/                    # Pure C11 modules (safety, ctrl, cal, tran, rx_ring, profile,
│                            # disp_pwr, hist, adc_drv, storage, sess_log, perf, ota, help)
├── proto/                   # el15_scpi + optional compile-gated el15_atk_proto
├── ui/                      # 18-screen strip renderer, plot controller, 2-bit AA fonts
├── bsp/at32f403a/           # AT32F403A BSP, USBD-CDC, XMC LCD, NZW .ramfunc Flash, linker script
├── dumper/                  # Read-only Stage 0 Flash/option-byte backup dumper (3.5 KiB)
├── sim/                     # Host-native SCPI-RAW simulator (TCP:5025)
├── web/                     # Zero-install WebBLE/Web Serial/WS console, PWA loader & ws_bridge.py
├── third_party/             # Vendored scpi (MIT) and littlefs (BSD-3-Clause)
├── tests/host/              # ASan/UBSan C test suite (test_el15.c) & benchmark (bench_el15.c)
├── docs/                    # User guides, hardware references, metrology, screenshots
└── tools/                   # Cross-platform backup, DFU flash, OTA, Web uploader & asset generators
```

---

## 6. Stage 0 Read-Only Flash Dumper (`dumper/`)

The stock USB-HID DFU bootloader (`AF 10`–`AF 15`) has no read command. Before flashing custom firmware for the first time, `build/el15_dumper.atk` (`3.5 KiB`, strictly read-only, gate forced OFF, linked at `0x08001000`) enumerates USB-CDC and streams CRC32-checked chunks with a final SHA-256 manifest:

1. `0x1FFFF7E0` — AT32 flash size register (`1024 KiB`)
2. `0x1FFFF7E8` — 96-bit unique device ID
3. `0x1FFFF800..0x1FFFF83F` — Option bytes (`EOPB0`, readout flags)
4. `0x08000000..0x08000FFF` — Stock `4 KiB` Stage-1 boot stub
5. `0x08020000..0x080FFFFF` — Upper Flash (`seg2`, `36 KiB` DFU bootloader, OEM NV, factory calibration, unit ID)
6. Clean reboot command back to DFU mode

> **Honest Note:** Flashing `el15_dumper.atk` overwrites stock `seg1` (`0x08001000`), which is identical across units of the same hardware revision and always available in Alientek's official `atk_el15_v1.8.atk` archive. `0x08000000..0x08000FFF` and `0x08020000..0x080FFFFF` (including all unique per-unit calibration) are backed up completely untouched.

---

## 7. Roadmap & Backlog
See [docs/TODO.md](TODO.md) for open verification gates and planned enhancements.
