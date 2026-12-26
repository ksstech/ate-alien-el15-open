# Alientek EL15 — Hardware, Firmware & Custom SCPI Feasibility Research

**Date:** 2026-12-26  
**Target Firmware Analyzed:** `atk_el15_v1.8.atk` (official package dated 2026-08-19, build date 2026-08-13, 742,376 bytes)  
**Objective:** Custom open-source firmware providing **native SCPI over USB** (single-cable power + control) and **native SCPI over Bluetooth** (BLE / Classic SPP).

---

## 1. Key Findings Summary

| Area | Finding | Confidence |
| --- | --- | --- |
| **MCU Family** | **Artery Technology `AT32F403AVGT7`** (ARM Cortex-M4F, hardware FPU, `240 MHz`, `HCLK = 240 MHz`, `PCLK2 = 120 MHz`, `PCLK1 = 30 MHz`, 81 IRQs, LQFP100, **`1,024 KiB` Flash** [`128 KiB` ZW / `896 KiB` NZW], **`224 KiB` expanded SRAM** via `EOPB0`) | **Verified by disassembly** ([DECOMPILED_FIRMWARE.md](DECOMPILED_FIRMWARE.md)) |
| **USB-C Power & Data** | **Power:** Strictly **`5 V ⎓ 2 A`** nominal (`4.75–5.25 V`, NO USB-PD negotiation; exact min brownout & abs-max survival voltage **unverified** — do not exceed `5.25 V`). **Data:** Wired directly to AT32 `USBD` (`0x40005C00`). Stock firmware only activates USB in DFU mode (`2E3C:5745`). **Native SCPI/USB (USB-CDC) is purely a firmware change.** | **Verified** (Manual V1.3 Table 1.0 & `v2_seg2:0x080391A4`) |
| **Display Bus** | **8-bit 8080 Parallel XMC** (`CMD=0x60000000`, `DATA=0x60020000`) driving **ST7789-class** `170×320` (+35 col offset), `PC8` `RST`, `PC9` `TMR3_CH4` backlight PWM (`duty = lvl*9 + 10`) | **Verified by disassembly** (`v2_seg1:0x080092C0..0x08009758`, `0x08019608..0x080197E0`) |
| **24-bit ADC (`SPI4`)** | `SPI4` (`0x40004000`, `PE2/4/5/6`, Mode 3, `<= 10 MHz`): **HW 1.x = `SC1641`** (AD7793-compat, Pair 1 in `.atk`); **HW 2.x = `LTD2220`** (ADS1220-compat + `PE3` `DRDY`, Pair 2 in `.atk`) | **Verified by disassembly** (`v1_seg1:0x0800142C`, `v2_seg1:0x08001400..0x0800151C`) |
| **Bluetooth Hardware** | External **dual-mode BLE + Classic BT SPP** module on remapped `USART1` (`PB6`/`PB7` @ `115200` bps 8N1) controlled via AT commands (`AT+SBN%s_BLE`, `AT+SSN%s_SPP`, `AT+SBSW%c`, `AT+SSSW%c`). | **Verified by disassembly** (`v2_seg1:0x080194F4..0x080195B8`) |
| **Firmware Encryption** | **4-byte repeating XOR** with key `A0 63 D0 3C` (`0x3CD063A0` LE). No AES, no cryptographic signature in `.atk` header. | **Verified** |
| **Bootloader Protocol** | USB-HID vendor reports (64 bytes, usage page `0xFF00`, `VID=0x2E3C`, `PID=0x5745` `ATK-PTEL15`). Commands `AF 10`–`AF 15`. Bootloader accepts raw `.atk` XOR-encoded segment payloads and decodes on chip. | **Verified** (wire-captured in `rssdev10/el15`) |
| **Flash Layout** | `0x08000000..0x08000FFF` (`4 KiB` stock bootloader, **protected**); `seg1` (`0xA0`, ~103 KB) at **`0x08001000`** (`124 KiB` ZW slot); `seg2` (`0xA1`, ~267 KB) at **`0x08020000`** (NZW); OEM Bank 2 NV/calibration at **`0x080FA800`** (`sector 501`, **protected** `0x080FA000..0x080FFFFF`). | **Verified by disassembly** (`SCB->VTOR = 0x08001000`, `v2_seg1:0x08002B3A`, `0x08006B6A`) |

---

## 2. Official Specs & Reference Sources

### Specifications (User Manual V1.3)
- **Operating Modes:** CC (0–12 A), CV (0.1–60 V), CR (0.1–7500 Ω), CP (0–150 W)
- **Extra Functions:** Battery Capacity (`CAP`), Internal Resistance (`DCR`), Dynamic (`DT`/`AUTO`), `LIST`/`SCAN`
- **Readback Accuracy:**
  - Voltage: 1 mV resolution, ±(0.05% + 0.1% FS)
  - Current: 0.1 mA resolution, ±(0.025% + 0.025% FS)
- **Protections:** OVP (0.5–62 V), OCP (0.1–12.4/12.5 A), OPP (0.5–153 W), OTP (50–90 °C), UVP (0.1–60 V), Reverse Polarity
- **Display:** 1.9" IPS color LCD (320 × 170)
- **Power Input:** USB-C 5 V ⎓ 2 A (isolated from DUT)
- **Terminals:** 4 mm banana jacks + XT30 remote sense (4-wire Kelvin)

### Live Measured USB-C Baseline (2026-12-26, Inline ATORCH T3 `0.6.0-scpi`)
Measured directly over local BLE on **EL15 HW `V2.0` / Stock FW `V1.8`** (`T3_MTR` inline, `V_DUT = 0 V`, Load OFF, Fan OFF, BT ON, LCD ON, ambient `24.6 °C`, EL15 heatsink `28.7 °C`):

| Stock Mode (`0x08` State) | `T3` `V_USB` | `T3` `I_USB` | `T3` `P_USB` | `T3` `V_RIPP` |
| --- | --- | --- | --- | --- |
| `MENU / STANDBY` (`0x0000`) | `5.188 V` | `191.0 mA` | `0.990 W` | `22 mV` |
| `CC` Idle (`0x0001`, set `2.0 A`) | `5.188 V` | `214.0 mA` | `1.001 W` | `23 mV` |
| `CV` Idle (`0x0009`, set `5.0 V`) | `5.187 V` | `209.5 mA` | `1.022 W` | `22 mV` |
| `CR` Idle (`0x0011`, set `10.0 Ω`) | `5.183 V` | `192.0 mA` | `0.991 W` | `29 mV` |
| `CP` Idle (`0x0019`, set `10.0 W`) | `5.183 V` | `190.5 mA` | `0.999 W` | `23 mV` |
| `CAP` Idle (`0x0002`) | `5.187 V` | `194.0 mA` | `0.993 W` | `25 mV` |
| `DCR` Idle (`0x000A`) | `5.187 V` | `193.5 mA` | `0.994 W` | `25 mV` |

### Official Download
- **English Product Page:** `https://en.alientek.com/Product_Details/72.html`
- **Resource Archive (52.1 MB ZIP, requires `Referer: https://en.alientek.com/download/p-10-10.html`):**  
  `https://omo-oss-file110.thefastfile.com/portal-saas/pg2024032519535207092/cms/file/el15%20dc%20electronic%20load.zip`
- **Archive Contents:**
  - `EL15 DC Electronic Load User Manual V1.3.pdf` (2.0 MB)
  - `firmware/ATK-EL15 UPGRADE.exe` (494 KB, obfuscated .NET C# `ATK_PTEL.exe`)
  - `firmware/atk_el15_v1.8.atk` (742 KB, build date `2026-08-13`)
  - `firmware/Update Notes.txt` (V1.1 factory `2025-04-12` → V1.6 BLE added `2025-08-27` → V1.7 `2025-11-03` → V1.8 UI tweaks `2026-08-03`)
  - `APP/atk-xtool.apk` (53.8 MB, .NET MAUI Android app)
- **Chinese Docs Portal:** `https://www.openedv.com/docs/tool/dianzifuzai/EL15.html`
- **OpenEdv Discussion Thread:** `https://www.openedv.com/thread-351581-1-1.html`

### Open-Source Ecosystem
| Repository | Language | Highlights |
| --- | --- | --- |
| [`rssdev10/el15`](https://github.com/rssdev10/el15) | Rust (MIT) | Cross-platform iced GUI, CLI, **verified USB-HID DFU flasher** (`el15-app/src/hid_flash.rs`), Rigol DL3000-style SCPI server over BLE |
| [`ksstech/eez-load-el15`](https://github.com/ksstech/eez-load-el15) | Python (MIT) | Keysight EL30000 / SCPI-1999 BLE bridge, EEZ Studio extension, thorough `docs/protocol.md` & `docs/scpi-reference.md`, User Manual V1.3 PDF |
| [`bruno-ntmr/atk-el15`](https://github.com/bruno-ntmr/atk-el15) | Python / Web BT (GPL) | BLE client/server and Web Bluetooth UI |

> **No official SDK or schematics exist.** Alientek keeps schematics and instrument firmware closed-source.

---

## 3. Binary & Architecture Analysis (`atk_el15_v1.8.atk`)

### 3.1 `.atk` Container Format
The file contains **4 concatenated segments** — two complete firmware pairs (`v1` and `v2`), each with a 13-byte header followed by the XOR-encoded payload:

```text
Offset   Size  Field
0..2     2     Device ID (07 03 => 0x0307, matches BLE protocol!)
2        1     Format / HW byte (0x0A)
3        1     Sub-byte (0x01)
4        1     Segment tag / verify byte (0xA0 = seg1, 0xA1 = seg2)
5        1     Flag (0x20)
6..9     3     Payload length (uint24 LE) — exact match on all 4 segments!
9        1     High byte of uint32 LE length (0x00)
10..13   3     Build date: YY MM DD (1A 08 0D = 2026-08-13)
```

| Block | File Offset | Declared Size | Actual Size | Tag | Build Date |
| --- | --- | --- | --- | --- | --- |
| `v1_seg1` | `0x00000` | 104,792 (`0x19958`) | 104,792 | `0xA0` | 2026-08-13 |
| `v1_seg2` | `0x19965` | 267,884 (`0x4166C`) | 267,884 | `0xA1` | 2026-08-13 |
| `v2_seg1` | `0x5AFDE` | 102,764 (`0x1916C`) | 102,764 | `0xA0` | 2026-08-13 |
| `v2_seg2` | `0x74157` | 266,884 (`0x41284`) | 266,884 | `0xA1` | 2026-08-13 |

> **Important note:** `rssdev10/el15/el15-app/src/hid_flash.rs` skips the first pair (`v1_seg1`+`v1_seg2`) assuming it was an obfuscated block, and flashes the second pair (`v2_seg1`+`v2_seg2`). In reality **both** pairs are valid ARM Cortex-M4F firmware decoded by the same 4-byte XOR key `A0 63 D0 3C` (likely two hardware revisions/builds). When the device is available, confirm which pair matches the unit's `AF 10` identity response.

### 3.2 Vector Table & MCU Identification (`v2_seg1.bin`)
- **Initial MSP:** `0x2002E9F0` (`v1_seg1`: `0x2002ECB8`) → ~190.5 KB+ SRAM (AT32F403A expanded 224 KB SRAM mode).
- **Reset Handler:** `0x08001239` (Thumb, code present at `v2_seg1[0x238]` relative to `0x08001000`).
- **Exception Table Length:** `0x184` bytes = **97 entries** (16 core + **81 IRQs**).
- **`SCB->VTOR`:** explicitly set to **`0x08001000`** in `SystemInit` (`v2_seg1[0x674]`).
- **`FPU_CPACR` (`0xE000ED88`):** explicitly enabled in `SystemInit` (`v2_seg1[0x668]`) → **Cortex-M4F**.
- **Peripheral Base Addresses Found in Literal Pools:**
  - `CRM` (RCC): `0x40021000`
  - `FLASH`: `0x40022000` (with unlock keys `0x45670123`, `0xCDEF89AB`, option bytes `0x1FFFF800`)
  - `DMA1` / `DMA2`: `0x40020000` / `0x40020400`
  - `GPIOA..E`: `0x40010800`, `0x40010C00`, `0x40011000`, `0x40011400`, `0x40011800`
  - `IOMUX` / `EXINT`: `0x40010000` / `0x40010400`
  - `ADC2`: `0x40012800`, `TMR1`: `0x40012C00`, `TMR3/5/7/13/14`: `0x40000400..0x40002000`
  - `USART1`: `0x40013800`, `UART5`: `0x40005000`
  - `USBD`: `0x40005C00` (USB Full-Speed Device)
  - `DAC`: `0x40007400`
  - `WDT`: `0x40003000`

### 3.3 External Subsystems Revealed by Firmware Strings
- **Fault strings in `v2_seg2.bin`:**
  - `LTD2220 Fault`
  - `SC1641 Fault`
  - `ADC Fault`
  - `NTC Fault`
  - `Reverse Protection Fault!`
  - `Calibration Required` / `Initial self-calibration`
- **Bluetooth AT commands in `v2_seg1.bin`:**
  - `AT+CBN`, `AT+CBSW`, `AT+RESET`
  - `AT+SBN%s_BLE`, `AT+SBSW%c` (BLE name & switch)
  - `AT+SSN%s_SPP`, `AT+SSSW%c` (Classic BT SPP name & switch)
  - `AT+SLED0`, `AT+SPR0`

This confirms the BT radio is a **UART-connected dual-mode BLE + Classic SPP module**, allowing custom firmware to expose **SCPI/BT** over SPP (virtual serial port) and/or BLE GATT.

---

## 4. Firmware Upgrade Process & Bootloader Protocol

### Entering DFU Mode
1. **Menu:** `Settings → Others → DFU`
2. **Hardware fallback:** Hold the **⚙** button while connecting USB-C power.

In DFU mode, the EL15 enumerates as:
- **VID:PID:** `2E3C:5745` (`ALIENTEK ATK-PTEL15`)
- **Interface:** USB-HID, 64-byte vendor reports (Usage Page `0xFF00`, Interface 0).

### HID Wire Protocol
All frames:
- Host → Device: `AF <cmd> <sub> <len> [<data[len]>] <csum>` (zero-padded to 64 bytes)
- Device → Host: `DF <cmd> <sub> <len> [<data[len]>] <csum>`
- Checksum: `(-sum(bytes[0..4+len])) & 0xFF`

| Cmd | Purpose | Payload / Notes |
| --- | --- | --- |
| `0x10` | Query device info | Empty payload; reply bytes `[4..8]` must match firmware header `[0..4]` (`07 03 0a 01`) |
| `0x11` | Send segment header | 13-byte `.atk` segment header |
| `0x12` | Erase flash segment | Empty payload; wait up to 15 s |
| `0x13` | Write data chunk | `sub = chunk_idx % 256`, `len = 56` (max), raw XOR-encoded bytes from `.atk` |
| `0x14` | Commit segment | Empty payload; wait up to 10 s |
| `0x15` | Verify & reboot | 1 byte = `main_hdr[4]` (`0xA0`); device reboots (expect `0x90` status) |

---

## 5. Optimized & Automated Development Workflow (Hardware-Independent)

Because the EL15 is not currently on hand, we should decouple all development from physical hardware until bring-up:

### Recommended Repository Layout
```text
ate-alien-el15-open/
├── docs/
│   └── RESEARCH.md          # This document
├── firmware/
│   ├── core/                # Pure platform-independent C (or Rust no_std):
│   │   ├── scpi_parser/     # SCPI-1999 / Keysight EL30000 command engine
│   │   ├── load_fsm/        # CC/CV/CR/CP/BATT/DCR state machine + safety limits
│   │   └── transport/       # Abstract byte-stream ring buffers (USB + BT)
│   ├── bsp/
│   │   └── at32f403a/       # AT32F403A drivers (CRM, USB-CDC, UART-BT, ADC/DAC, LCD)
│   └── sim/                 # Host-native simulator binary (TCP/PTY SCPI server)
├── tools/
│   ├── atk_tool.py          # Pack/unpack/inspect .atk firmware files (XOR A063D03C)
│   └── el15_flash.py        # CLI USB-HID DFU flasher (AF 10..AF 15) + verify
└── tests/                   # Host unit tests + SCPI conformance tests (pytest)
```

### Automation Pipeline (Zero Hardware Required Until Bring-Up)
1. **SCPI Engine & State Machine (100% Host-Testable):**
   - Implement the **Keysight EL30000 / SCPI-1999** command surface (matching `ksstech/eez-load-el15` so existing EEZ Studio extensions & pyvisa scripts work out of the box!).
   - Build a host simulator exposing the exact same SCPI engine over a TCP socket (port `5027` or `5025`) and/or a PTY serial port.
   - Run automated `pytest` suites covering every command, error code (`-113`, `-222`, `-230`), `*SAV`/`*RCL`, protection trips, and streaming telemetry.
2. **Firmware Cross-Compilation & `.atk` Packaging:**
   - Install `arm-none-eabi-gcc` (or Rust `thumbv7em-none-eabihf`) and CMake/Ninja.
   - Link app code starting at `0x08001000` (keeping the stock 4 KB bootloader region `0x08000000..0x08000FFF` untouched).
   - Post-build step automatically invokes `tools/atk_tool.py pack` to wrap `.bin` into a valid XOR-encoded `.atk` image with exact `uint24 LE` sizes and headers.
3. **One-Command Flash & Smoke Test (When Hardware Arrives):**
   - `make flash` → runs `tools/el15_flash.py` (or `rssdev10/el15 --flash`) over USB-HID `2E3C:5745`.
   - `make hil-test` → connects over USB-CDC and BT SPP/BLE, sends `*IDN?`, `*TST?`, and runs non-destructive telemetry checks.

### Critical Bring-Up & Safety Checklist
- [x] **First capture:** Probed `AF 10` on live HW 2.0 unit (`07 03 14 01`, bootloader date `2025-02-20`) and archived double-read SHA-256 verified Stage 0 `1,024 KiB` backup.
- [x] **Protect `0x08000000..0x08000FFF` and `0x080C8000..0x080D0FFF`** (Stage-1 boot stub + real `36 KiB` USB-HID DFU bootloader).
- [x] **Keep hardware button DFU entry working** (hold `⚙` on USB plug-in) plus hands-free SRAM-commit SCPI OTA (`tools/el15_ota.py`).
- [x] **Verified pinout, `JD9853` LCD, `LTD2220` SPI4 Mode 1, `PA9` fan PWM, `PA6` NTC, USB-CDC, and BT UART on HW 2.0 silicon** (MOSFET gate forced OFF).
- [x] **Confirmed Flash size & SKU:** `0x1FFFF7E0 = 1024 KiB` (`AT32F403AVGT7`), `EOPB0 = 0xFE` (`128 KiB` ZW / `224 KiB` SRAM).
- [ ] **Active power-stage safety gate (pending bench DUT):** Verify hardware `OVP`/`OCP`/`OPP`/`OTP`/`UVP`/Reverse trips, `PB9` fault pin, DAC calibration, and `WDT` reset before enabling `DAC_OUT1/2` (`PA4`/`PA5`) for live load testing.
