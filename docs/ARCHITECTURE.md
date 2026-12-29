# Alientek EL15 Open Firmware — C/C++ Architecture

**Language:** C11 / C99 core (C++ optional for host tests)  
**Coding Style (Approved):** **Option 2 (FreeRTOS / `z-comp` Systems Hungarian)** (`xModFunc`, `vModFunc`, `bModFunc`, `u32Var`, `pcName`, `psCtx`) **+ Option 3 physical unit suffixes** (`_mV`, `_mA`, `_uA`, `_mW`, `_mOhm`, `_Wh`, `_Ah`, `_degC`, `_ms`, `_us`). Short, factual comments only.  
**Target MCU (Verified):** Artery Technology **`AT32F403AVGT7`** (ARM Cortex-M4F @ `240 MHz`, `HCLK = 240 MHz`, `PCLK2 = 120 MHz`, `PCLK1 = 30 MHz`, **`1,024 KiB` Flash**, **`224 KiB` SRAM** via `EOPB0` = `128 KiB` ZW / `896 KiB` NZW).  
**Reference Blueprint:** `ate-atorch-t3-open`  
**Priorities (Strict Order):**
1. **P1. Safety** — Fail-safe power stage, independent hardware protection & watchdog, zero silent faults
2. **P2. Reliability and consistency** — Deterministic state machines, zero heap, lock-free SPSC rings, IEEE 488.2 error queues
3. **P3. Performance** — Full `240 MHz` Cortex-M4F + FPU + DMA + XMC 8080 LCD + high-rate `200+ Hz` 24-bit ADC
4. **P4. Efficiency** — Static accurately sized buffers, `-Os`, native direct XMC strip renderer (Option A), compact `printfx`
5. **P5. Documentation sync** — Maintain accurate, detailed documentation synchronized with all code, functionality, and UI changes

---

## 0. Verified 1,024 KiB Flash & 224 KiB SRAM Memory Map (`AT32F403AVGT7`)

Verified from live Stage 0 `1,024 KiB` Flash backup (`0x1FFFF7E0 = 1024 KiB`, `EOPB0 = 0xFE`) and `v2_seg1.bin` disassembly ([DECOMPILED_FIRMWARE.md](DECOMPILED_FIRMWARE.md), [el15_flash_nzw.h](../bsp/at32f403a/el15_flash_nzw.h)):
- With `224 KiB` SRAM enabled (`EOPB0`), `0x08000000..0x0801FFFF` (`128 KiB`) is **Zero-Wait (ZW)** Flash (full `240 MHz` speed) and `0x08020000..0x080FFFFF` (`896 KiB`) is **Non-Zero-Wait (NZW)** Flash.
- Auto-detecting HW 1.x (`SC1641`) vs HW 2.x (`LTD2220`) on `SPI4` eliminates duplicate firmware images; the complete open firmware (**pinned CI `14.2.rel1`:** `124,924 B` / `122.0 KiB` with `ATK_PROTO=1`, `123,128 B` / `120.2 KiB` with `ATK_PROTO=0`; **local GCC `16.2`:** `124,552 B` / `122,800 B`) fits inside the **`124 KiB` (`126,976 B`) ZW app slot** with **`2,052 B` (`2.00 KiB`) / `3,848 B` (`3.76 KiB`) free** (CI `14.2.rel1`) using `-flto=auto -flto-partition=one`, hardware `fpv4-sp-d16` `float` (`0 B` soft-FP64; `40 B` `libgcc.a` total), error-feedback 64-bit integer `Ah`/`Wh` integrators, 120-rule lossless BPE help compression, compact SCPI descriptors, strip-sliced UI rendering (`P4-RT-01`), and `.ramfunc` cleanly separated from `.data` via ELF `PHDRS` (zero RWX linker warnings).

| Region | Address Range | Size | Wait States | Owner / Purpose |
| --- | --- | --- | --- | --- |
| **Stage-1 Boot Stub** | `0x08000000..0x08000FFF` | `4 KiB` | ZW | **PROTECTED** — Jumps to `0x080C8000` DFU / `0x08001000` app |
| **Open Firmware App** | `0x08001000..0x0801FFFF` | `124 KiB` (`122.0 KiB` `ATK=1` / `120.2 KiB` `ATK=0` CI `14.2.rel1`) | ZW (100% speed) | Real-time safety, control (`CC/CV/CR/CP/BATT/DCR/TRAN/LIST/TIM`), SCPI (`TRACe:*`, `SYST:WEB:*`, `SYST:POW:ECO`), `atk-xtool`, USB-CDC, BT, strip-sliced 18-screen XMC UI, BPE Help, RAM session logger, HW 1.x/2.x auto-detect |
| **Stock `seg2` (Untouched)** | `0x08020000..0x08061FFF` | `264 KiB` | NZW | Preserved untouched (reclaimable if expanded `.rodata` / LittleFS needed; see [GROUP_B_FEASIBILITY.md](GROUP_B_FEASIBILITY.md)) |
| **LittleFS + OTA Staging + Logs** | `0x08062000..0x080ADFFF` | **`304 KiB`** (`152 × 2 KiB` sectors) | NZW | Verified `0xFF`-empty window for zero-heap `littlefs` (`-DLFS_NO_MALLOC`): `/cfg/settings.bin` (`ELS3` with `ELS2` migration), `/cfg/profiles.bin` (`ELP3`), `/cfg/seq.bin` (`ESQ1`), `/log/*`, `/ota/stage.bin`, `/web/app.gz` |
| **OEM NV + Guard Window** | `0x080AE000..0x080C7FFF` | `104 KiB` | NZW | **PROTECTED** — OEM NV (`0x080AF000`) & guard below DFU |
| **Real USB-HID DFU Bootloader** | `0x080C8000..0x080D0FFF` | `36 KiB` | NZW | **STRICTLY PROTECTED** — Stock USB-HID DFU (`2E3C:5745`) |
| **OEM Calibration & Unit ID** | `0x080D1000..0x080FFFFF` | `188 KiB` | NZW | **STRICTLY PROTECTED / READ-ONLY** — Factory ADC cal (sector `501` @ `0x080FA800`), DAC cal (sector `502` @ `0x080FB000`), and Unit ID (sector `511` @ `0x080FF800`) |

**Internal SRAM (`224 KiB` = `229,376 B`, `0x20000000..0x20037FFF`, `0 B` heap):**
- `.ramfunc` (`780 B` at `0x20000000`) + `.data` (`296 B`) + `.bss` (`156,660 B` incl. `124 KiB` shared live+freeze plot / OTA union `g_uHistOta`, `10,240 B` strip buffer, `6,168 B` RAM session logger `g_sSessLog`, `20 B` strip-frame state `g_sUiFrame`, `TRAN`/`LIST` state, web bundle metadata, fan soft-start state, and dedicated `256 B` OTA LittleFS cache) + `._user_stack` (`8,196 B`) = **`165,932 B` (`162.0 KiB`, `72.3%`) used**, **`63,444 B` (`62.0 KiB`, `27.7%`) free** up to `_estack = 0x20038000` (`EL15_PERF=0`; `+120 B` when `EL15_PERF=1`).

> **P1/P2 Flash Write Rule (AT32F403A AN0023):** AT32F403A has no hardware Read-While-Write (RWW) across internal Flash. All NZW erase/program functions and SRAM OTA commit execute strictly from `.ramfunc` in SRAM with per-sector WDT reload and Load forced OFF.

---

## 1. Reusable Local Assets Audit

### From `z-comp/`
| Component | Verdict | Role in EL15 Firmware |
| --- | --- | --- |
| **`scpi`** (`ksstech/scpi`, MIT) | **USE (Core)** | Zero-heap table-driven SCPI-99 / IEEE 488.2 parser (`scpi.c`, `scpi_ieee.c`, `scpi_line.c`). Proven in `ate-atorch-t3-open`. |
| **`buffers`** (`x_ubuf`, `hbuf`) | **USE / ADAPT** | Static ring/byte buffers (or port `t3_rx_ring.{h,c}` directly for exact overflow-gap tracking). |
| **`printfx`** | **USE (Core)** | Compact, deterministic, zero-heap formatted output for SCPI replies & LCD strings. |
| **`stringsX`** | **USE (Select)** | Lightweight numeric/string parsing without pulling heavy libc `sscanf`/`strtod`. |
| **`systiming`** / **`timeoutX`** | **USE (Select)** | Deterministic microsecond/millisecond timing and non-blocking timeouts. |
| **`statistics`** | **USE (Select)** | Running min/max/avg/RMS tracking for telemetry & ripple analysis. |
| **`gui_basic`** & **`fonts`** | **USE / ADAPT** | Zero-LVGL 2D drawing primitives & bitmap fonts for the 320×170 IPS LCD (keeps SRAM & Flash minimal). |
| **`common`** | **USE (Select)** | Shared embedded macros, status codes, bit helpers. |
| `rtclog` / `log` / `syslog` / `cli` / `configs` | **Optional** | Heavy parts (ESP/network) skipped; borrow lightweight concepts only if Flash budget allows. |
| `http`, `mqtt`, `sitewhere`, `thingsboard`, `hal_esp32`, `onewire*`, `modbus` | **SKIP** | Not applicable to bare-metal/RTOS AT32F403A electronic load. |

### From `ate-atorch-t3-open`
| Pattern / File | Reuse in EL15 |
| --- | --- |
| `firmware/transport/t3_rx_ring.{h,c}` | **Port verbatim** (rename `el15_rx_ring`) — pure C99 lock-free SPSC ring buffer with exact overflow-gap (`-363`) and connect/disconnect reset tracking so SCPI commands are never spliced! |
| `firmware/proto/t3_scpi.c` | Structural blueprint for `el15_scpi.c` (Keysight EL30000 / SCPI-99 command table + error queue + IEEE 488.2 status registers). |
| `firmware/core/t3_dbg.h` & `SYST:DIAG` lock | Volatile runtime unlock pattern for disruptive/calibration/raw commands (boot **locked** → `-221`). |
| `firmware/ui/` decoupling | Abstract UI layer (`el15_ui.h`) with direct ST7789/IPS rendering (zero LVGL). |
| `docs/` layout & `tests/host/` | Host-native C test harness with ASan/UBSan + pytest SCPI conformance tests. |

### From `z-repo/`
- **`eez`**: EEZ Studio instrument definitions / `.sdl` catalogue conventions (interoperable with `ksstech/eez-load-el15`).
- **`virtualhere-server`**: Optional remote USB DFU forwarding if flashing from a separate build machine.
- **`Bitwise`** / **`ate-rigol-oosplus`**: Useful SCPI/instrument testing references.

---

## 2. Layered Firmware Architecture

```text
┌─────────────────────────────────────────────────────────────────────────┐
│                    Host / Test Bench (Single Cable or BT)               │
│     USB-C (Power + SCPI/USB-CDC)         Bluetooth (SCPI/SPP or BLE)    │
└──────────────┬──────────────────────────────────────────┬───────────────┘
               │ USBD FS (0x40005C00)                     │ USART1 + DMA
               ▼                                          ▼
┌─────────────────────────────────────────────────────────────────────────┐
│  Transport Layer  (el15_transport.{h,c})                                │
│  • USB-CDC RX/TX  ──┐  Independent el15_rx_ring (SPSC, overflow-safe)   │
│  • BT SPP/BLE RX/TX ─┘  Per-transport line assembler + session arbitration│
│  • Single-command mutex + active-control lease (P1: no conflicting sets)│
└──────────────────────────────────┬──────────────────────────────────────┘
                                   ▼
┌─────────────────────────────────────────────────────────────────────────┐
│  Protocol Layer  (el15_scpi.{h,c} on z-comp/scpi)                       │
│  • Keysight EL30000 / SCPI-99 + IEEE 488.2 (*IDN?, *RST, *SAV/*RCL)     │
│  • CC / CV / CR / CP / BATT / DCR + full protection levels (OVP/OCP/    │
│    OPP/OTP/UVP) — unlike stock firmware, EVERYTHING is SCPI-accessible! │
│  • Runtime-locked CAL:* & DIAG:* (boot locked -> -221)                  │
│  • SYST:COMM:USB / SYST:COMM:BT config & DFU reboot trigger             │
└──────────────────────────────────┬──────────────────────────────────────┘
                                   ▼
┌─────────────────────────────────────────────────────────────────────────┐
│  Core Control & Safety Engine  (platform-independent pure C11)          │
│  • el15_safety.{h,c}  [HIGHEST PRIORITY / ISR]                          │
│      Hard limits: OVP/OCP/OPP/OTP/UVP/Reverse/Supply-UV/NTC-open        │
│      Immediate DAC=0 & Gate=OFF on ANY fault (latched until PROT:CLE)   │
│      Hardware WDT kick gated by health flags (control + sampler alive)  │
│  • el15_ctrl.{h,c}    (CC/CV/CR/CP/BATT/DCR/LIST/DT state machine)      │
│      Slew-rate limiter, 4-wire remote sense compensation, Ah/Wh integ.  │
│  • el15_cal.{h,c}     (Linear/piecewise calibration + CRC32 NV record)  │
│  • el15_ui.{h,c}      (Zero-LVGL 320x170 status/menu/lock/fault screen) │
└──────────────────────────────────┬──────────────────────────────────────┘
                                   ▼
┌─────────────────────────────────────────────────────────────────────────┐
│  HAL / BSP Interface  (el15_hal.h)                                      │
│  ├── bsp/at32f403a/   Real hardware (CRM 240MHz, DAC+DMA, ADC2, TMR1/3/ │
│  │                    5/7, USART1+DMA, USBD-CDC, LCD, Keys/Enc, WDT)    │
│  └── sim/host/        Host-native simulator (TCP:5025 + PTY + fault inj)│
└─────────────────────────────────────────────────────────────────────────┘
```

---

## 3. Priority-Driven Design Choices

### P1 — Safety (Non-Negotiable)
1. **Default-OFF boot state:** MOSFET gate driver forced OFF and DAC set to `0` before peripherals/clocks/USB/BT initialize.
2. **Independent fast fault path:** OVP, OCP, OPP, OTP, UVP, NTC open/short, reverse polarity, and external chip faults (`LTD2220` / `SC1641`) execute in **highest-priority timer/EXTI ISR** — never blocked by USB, BT, SCPI parsing, or LCD drawing.
3. **Health-gated hardware watchdog (`WDT`):** `WDT` is fed **only** when both the control loop and sensor sampler have posted fresh heartbeats within deadline.
4. **Latched faults & safe abort:** Any trip latches load OFF until explicit `INP:PROT:CLE` or front-panel acknowledge. USB/BT disconnect forces remote-started load OFF by default (`SYST:COMM:BT:FAILsafe ON|OFF` — **default ON** for P1 safety, [core/el15_ctrl.c](../core/el15_ctrl.c#L212); set `OFF` only if explicitly configured for unattended discharge).
5. **No remote bricking:** Preserve the stock 4 KB bootloader (`0x08000000..0x08000FFF`) and keep hardware ⚙-button DFU entry intact.

### P2 — Reliability & Consistency
1. **Zero dynamic memory allocation** (`malloc`/`free` forbidden; linker trap on heap use).
2. **Exact-gap SPSC ring buffers (`el15_rx_ring`)** per transport — overflow emits SCPI `-363 Input buffer overrun` and discards through `\n` so two partial commands can **never** merge into a dangerous setpoint (e.g., `CURR 1` + `2\n` → `12 A`!).
3. **CRC32-protected dual-page Flash NV storage** (A/B ping-pong for calibration & `*SAV`/`*RCL` states) — power-loss safe.
4. **Deterministic control-authority arbitration:** Clear ownership between `FRONT_PANEL`, `USB`, and `BT` with atomic setpoint transitions.

### P3 — Performance (~100% MCU Capability)
- Run AT32F403A at full **240 MHz** with hardware single-precision **FPU** (`-mfpu=fpv4-sp-d16 -mfloat-abi=hard`).
- **Interrupt-driven / DMA everywhere:** `USART1` (BT) TX/RX DMA + IDLE IRQ, `USBD` endpoint IRQ, `DAC`+`DMA1`+`TMR7` for waveform/LIST/DT generation, `LCD` DMA updates.
- **Super-loop + prioritized ISR architecture** (or lightweight cooperative tickless scheduler) — avoids RTOS context-switch overhead while keeping hard real-time jitter < 5 µs for safety & control!

### P4 — Efficiency (Verified Static Sizing)
- **SRAM usage** (of verified `224 KiB` = `229,376 B` SRAM, matching Section 0):
  - Shared `g_uHistOta` union (`60 KiB` live 2-tier history ring + `60 KiB` `PLOT HOLD` freeze snapshot, aliased safely with `124 KiB` SRAM OTA commit buffer while load is OFF): **`126,976 B` (`124.0 KiB`)**
  - Direct XMC LCD strip buffer (`320 × 16` RGB565, Option A): **`10,240 B` (`10.0 KiB`)**
  - Guaranteed main stack (`._user_stack`): **`8,196 B` (`8.0 KiB`)**
  - P1-safe RAM session log producer (`g_sSessLog`, `256 × 24 B` records + header): **`6,168 B` (`6.0 KiB`)**
  - Transport rings (`USB` + `BT`), SCPI contexts (`2` channels, `16`-deep error queues), LittleFS static buffers (`-DLFS_NO_MALLOC`), dedicated `256 B` OTA cache, `.ramfunc` (`780 B`), `.data` (`296 B`), UI state (`g_sUiFrame = 20 B`, `sInline = 8 B`), web bundle metadata (`32 B`), fan soft-start state (`8 B`), and control/`TRAN`/`LIST`/profile/cal structs: **`14,352 B` (`14.0 KiB`)**
  - **Total verified static SRAM (`EL15_PERF=0`):** **`165,932 B` (`162.0 KiB`, `72.3%`)** — zero heap, **`63,444 B` (`62.0 KiB`) free** (`+120 B` when `EL15_PERF=1`).
- **Flash usage** (of `124 KiB` = `126,976 B` ZW app slot, matching Section 0):
  - **Pinned CI `14.2.rel1` (`EL15_PERF=0`):** **`124,924 B` (`122.0 KiB`, `2,052 B` / `2.00 KiB` free)** with `ATK_PROTO=1`, **`123,128 B` (`120.2 KiB`, `3,848 B` / `3.76 KiB` free)** with `ATK_PROTO=0` (`125,628 B` with `EL15_PERF=1`; `el15_dumper.bin = 3,524 B`).
  - **Local GCC `16.2` (`EL15_PERF=0`):** **`124,552 B` (`121.6 KiB`, `2,424 B` / `2.37 KiB` free)** with `ATK_PROTO=1`, **`122,800 B` (`119.9 KiB`, `4,176 B` / `4.08 KiB` free)** with `ATK_PROTO=0`.

---

## 4. Repository Structure (Flat — No Extra `firmware/` Level)

Because this repository's primary deliverable is the EL15 firmware itself, keeping the layout flat at the repo root minimizes nesting and path length:

```text
ate-alien-el15-open/
├── .github/workflows/       # CI (ci.yml), tagged releases (release.yml), GitHub Pages (pages.yml)
├── Makefile                 # Dual-target: ASan/UBSan host tests/sim/bench + AT32F403A ELF/BIN/ATK
├── app/                     # Bare-metal firmware entrypoint & super-loop (el15_main.c)
├── core/                    # Pure C11: el15_{safety,ctrl,cal,tran,rx_ring,profile,disp_pwr,hist,
│                            #           adc_drv,storage,sess_log,perf,ota,help}
├── proto/                   # el15_scpi (built on third_party/scpi) + el15_atk_proto
├── ui/                      # el15_ui + el15_gfx_strip + el15_plot_ctrl + 2-bit AA fonts
├── bsp/at32f403a/           # AT32F403A HAL, USBD-CDC, XMC LCD, NZW .ramfunc Flash, linker script
├── dumper/                  # Minimal read-only Stage 0 Flash/option-byte dumper
├── sim/                     # Host-native SCPI-RAW simulator (TCP:5025)
├── web/                     # Zero-install WebBLE/Web Serial/WS console, offline PWA loader & ws_bridge.py
├── third_party/             # Pinned scpi (MIT) and littlefs (BSD-3-Clause)
├── tests/host/              # ASan/UBSan C test suite (test_el15.c) & metrology benchmark (bench_el15.c)
├── docs/                    # Architecture, hardware map, conversion guide, calibration, SCPI ref,
│                            # GUI guide, WebBLE/iOS guide, Group B feasibility study, screenshots
└── tools/
    ├── atk_tool.py          # Inspect / unpack / pack .atk containers
    ├── el15_flash.py        # Cross-platform USB-HID DFU flasher (AF 10..AF 15)
    ├── el15_backup.py       # Cross-platform Stage 0 CRC32/SHA-256 flash backup
    ├── el15_ota.py          # Cross-platform hands-free USB-CDC SCPI OTA updater
    ├── el15_web_upload.py   # Cross-platform pack & USB-CDC/TCP uploader for /web/app.gz
    ├── test_web_e2e.py      # Automated WebBLE console, BLE_BLOCK, FLTS & LittleFS E2E tests
    ├── el15_perf_ab.py      # On-target Cortex-M4 DWT->CYCCNT benchmark & A/B compare tool
    ├── el15_ui_capture.py   # Automated 27-screen SCPI + camera screenshot capture
    ├── gen_fonts.swift      # 2-bit AA AvenirNext + keycap icon font generator
    ├── gen_help_bpe.py      # Deterministic 120-rule lossless BPE help compressor
    └── gen_ui_mockups.py    # 320x170 SVG mockup gallery generator
```

---

## 5. Mandatory Stage 0: Full Flash Backup (Before Any Custom Firmware Flash)

No custom application firmware may be flashed until a verified backup of the device's non-volatile memory is archived and checksummed.

### Minimal Flash Reader (`dumper/`)
- **Why:** The stock DFU bootloader (`AF 10`–`AF 15`) exposes no flash-read command.
- **Design:** A tiny (<16 KB), **read-only**, gate-OFF image linked at `0x08001000` (single `seg1` `.atk`, **never** touches `0x08000000..0x08000FFF`, calibration, or the power stage). It enumerates USB-CDC (or HID) and streams framed chunks with per-chunk CRC32 + final SHA-256:
  1. `0x1FFFF7E0` — AT32 flash size register (definitively resolves 512 KB vs 1 MB)
  2. `0x1FFFF7E8` — 96-bit unique device ID
  3. `0x1FFFF800..0x1FFFF83F` — Option bytes (`EOPB0` SRAM split, FAP/readout flags)
  4. `0x08000000..0x08000FFF` — Stock **4 KB bootloader**
  5. `0x08020000..end_of_flash` — Remaining flash (`seg2`, factory calibration, settings, NV pages)
  6. Safe command to reboot straight back into DFU mode
- **Honest Caveat (important):**
  - Flashing `dumper/` via DFU replaces `seg1` (`0x08001000..`), so the unit's original `seg1` is overwritten (though recoverable from `atk_el15_v1.8.atk`). If `AF 12` erases only `seg1`'s declared size, `seg2` and all calibration pages stay intact and get backed up losslessly.
  - **Only SWD** (opening the enclosure, if AT32 FAP readout protection is off) can read 100% of original flash including `seg1` with zero overwrites.

---

## 6. Living Backlog & Roadmap
For completed bring-up milestones (including `TRACe:*`, `TRANsient:*`, and `LIST:*` / `SOURce:TIMer`), verified hardware gates, and remaining backlog items (optional Ed25519 OTA signing, Group B NZW expansion trigger, and `150 W` / HW 1.x checks), see [docs/TODO.md](TODO.md).
