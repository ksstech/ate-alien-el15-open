# Group B Feasibility Study — Dual-Region ZW (`seg1`) + NZW (`seg2`) Flash Split (`ate-alien-el15-open`)

**Scope:** Read-only engineering feasibility study (`P3-3`, document only — zero firmware, linker, tool, or device changes).
**Baseline Commit Analyzed:** `67f79c1` (`build/el15_open.elf` / `build/el15_open.map`; local `arm-none-eabi-gcc 16.2.0`: `ATK_PROTO=1` `111,304 B` [`15,672 B` free], `ATK_PROTO=0` `109,500 B` [`17,476 B` free]; CI `arm-none-eabi-gcc 14.2.1` Run `52369818649`: `ATK_PROTO=1` **`111,760 B` [`15,216 B` free]**, `ATK_PROTO=0` `109,924 B` [`17,052 B` free]).
**Priorities (Strict Order):** P1 Safety -> P2 Reliability -> P3 Performance -> P4 Efficiency -> P5 Documentation Sync.
**Evidence Labelling:** Every technical statement below is explicitly marked **verified** (with binary offset, disassembly address, or file reference), **unverified** (not confirmed directly from local silicon or local datasheet PDF), **implied**, or **estimate** (analytical projection).

---

## 1. Executive Recommendation

**Do not implement Group B now.**

- After Phase 2 Group A (`d4f16f6` / `67f79c1`), worst-case free ZW Flash (`ATK_PROTO=1`, CI `arm-none-eabi-gcc 14.2.1`, Run `52369818649`) is **`15,216 B` (`14.86 KiB`)** (`15,672 B` local GCC `16.2.0`; `ATK_PROTO=0`: `17,052 B` CI / `17,476 B` local) [**verified**].
- Queued near-term work (`G-07` session log producer + `P3-2` body-line guard + `C-09` trace export) requires an **estimate** of `2.8–4.4 KiB`, leaving `~10.8–12.4 KiB` free inside the single `124 KiB` ZW image under worst-case CI sizing.
- **Trigger threshold:** Start Group B implementation only when **worst-case free ZW Flash (`ATK_PROTO=1`, across local and CI `arm-none-eabi-gcc`) drops below `4,096 B` (`4 KiB`)**, or immediately before enabling both `C-08` (`LIST:*`) and opt-in `D-01` (`Ed25519` signing) together (Section 9).

---

## 2. Stock DFU Bootloader Behaviour for Second Segment (`0xA1` / `seg2`)

All findings below are **verified** by Thumb-2 disassembly (`arm-none-eabi-objdump -D -b binary -m arm -M force-thumb`) of the archived Stage 0 dumps from **two independent HW 2.0 units**:
- Unit 1 (`JD9853`): `backup_el15/upper_flash.bin` offset `0xA8000..0xB0FFF` (`0x080C8000..0x080D0FFF`, `36,192 B` non-`0xFF`, SHA-256 `be688af6...`).
- Unit 2 (`ST7789V`): `backup_el15/unit2_pass1/upper_flash.bin` offset `0xA8000..0xB0FFF` (`36,184 B` non-`0xFF`, SHA-256 `bdfa5f3b...`).

Across the entire `AF 10..AF 15` protocol handler (`0x080C9AF0..0x080C9F2B`, `1,084 B`), Unit 1 and Unit 2 differ in only `5` bytes (`0x080C9BC0`, `0x080C9CFE..0x080C9D01`, `0x080C9F20`), all representing an exact `-8 B` target-address shift for routines above `0x080CAA90` [**verified**]. The segment table, erase logic, write logic, and verify logic are identical on both HW 2.0 units [**verified**].

### 2.1 `AF 11` Segment Header & Target Address (`0x080C9C1A..0x080C9CAC`)

| Field / Check | `seg1` (Tag `0xA0`) | `seg2` (Tag `0xA1`) | Disassembly Proof (Unit 1) |
| --- | --- | --- | --- |
| Tag dispatch | `0xA0` -> RAM header slot `0x20000E15` | `0xA1` -> RAM header slot `0x20000E22` | `0x080C9B38..0x080C9B5E` [**verified**] |
| Target base address | `0x08001000` | **`0x08020000`** | `0x080C9B70` (lit `0x080C9BAC`), `0x080C9B8A` (lit `0x080C9BB4`) [**verified**] |
| Maximum payload size | `0x1F000` (`126,976 B` = `124 KiB`) | **`0xA8000` (`688,128 B` = `672 KiB`)** | `0x080C9B74`, `0x080C9B8E` [**verified**] |
| Allowed `2 KiB` sectors | `2..63` (`0x08001000..0x0801FFFF`) | **`64..399` (`0x08020000..0x080C7FFF`)** | `0x080C9B7A..0x080C9B80`, `0x080C9B94..0x080C9B9C` [**verified**] |
| Hardware rev check | `hdr[2] / 10 == 2` (HW 2.x only) | `hdr[2] / 10 == 2` (HW 2.x only) | `0x080C9C66..0x080C9C72` [**verified**] |
| Size & bounds check | `0 < len <= 0x1F000` & `last_sec <= 63` | `0 < len <= 0xA8000` & `last_sec <= 399` | `0x080C9AF0..0x080C9B2E` [**verified**] |
| Sector `511` side effect | Invalidates NV Keys `0xF0` & `0xF1` | Invalidates NV Keys `0xF0` & `0xF1` | `0x080C9CA4 -> 0x080C9134`, `0x080C9CA8 -> 0x080C91A2` [**verified**] |

**Key finding:** The bootloader permits `0xA1` up to `672 KiB` (`0x08020000..0x080C7FFF`, stopping immediately below the `36 KiB` DFU bootloader at `0x080C8000`). To protect our LittleFS partition (`0x08062000..0x080ADFFF`, sectors `196..347`), open firmware **must hard-cap `seg2` declared size at `<= 270,336 B` (`264 KiB`, sectors `64..195`, `0x08020000..0x08061FFF`)** [**verified**].

### 2.2 `AF 12` Erase Behaviour (`0x080C9CAE..0x080C9D46`)

1. Re-computes `[first_sector, last_sector]` from the **declared payload size** in `AF 11` (`0x080C9CE6..0x080C9CF0 -> 0x080C9AF0`):
   - `n_sectors = (declared_size >> 11) + ((declared_size & 0x7FF) != 0)` (`0x080C9B0A..0x080C9B12`)
   - `first_sector = seg.first_sector` (`64` for `0xA1`), `last_sector = first_sector + n_sectors - 1` (`0x080C9B14..0x080C9B1E`) [**verified**].
2. Writes **NV Key `0xE3 = 0x01`** (`1 B`, "flash-in-progress" latch) into OEM NV Sectors `503..510` (`0x080FB800..0x080FF7FF`) **before erasing any sector** (`0x080C9CFE -> 0x080CAD06`) [**verified**].
3. Loops `sector = first_sector..last_sector` (`0x080C9D0A -> 0x080C9180 -> 0x080CAC6C`): skips sectors that are already all `0xFF` (`0x080CAC80..0x080CAC96`) and erases only non-blank sectors (`0x080C94FC`) [**verified**].
4. Verifies every byte in `[first_sector..last_sector]` reads `0xFF` (`0x080C9D16 -> 0x080C9F54`) [**verified**].

**Key finding:** `AF 12` erases **only the declared segment size rounded up to `2 KiB`**, never a fixed region [**verified**]. A `<= 264 KiB` `0xA1` segment leaves LittleFS (`0x08062000+`), OEM NV (`0x080AF000+`), DFU (`0x080C8000+`), and OEM calibration (`0x080FA800+`) untouched [**verified**].

### 2.3 `AF 13` Write, `AF 14` Verify, and `AF 15` Reboot

- **`AF 13` (`0x080C9D48..0x080C9E4E`):** Rejects writes if `error_flag != 0` or chunk exceeds remaining `declared_size` or `seg.max_size`; deduplicates repeated packet sequence byte (`0x080C9DBA`); decrypts chunk via XOR key at `0x080D0C08` (`0x080C85D4`); programs sequentially at `seg.base + bytes_written` (`0x080C9E16 -> 0x080C92FC`) [**verified**].
- **`AF 14` (`0x080C9E50..0x080C9EB2`):** Checks ONLY `error_flag == 0`, `active_hdr != NULL`, and `bytes_written == declared_size` (`0x080C9E64..0x080C9E6E`). **It computes NO CRC32 or cryptographic hash over Flash** [**verified**]. When `active_hdr == 0x20000E22` (`0xA1` `seg2`, `0x080C9E74`), it updates Sector `511` Keys `0xF0` (21 B device/FW info) and `0xF1` (13 B `seg1` header) (`0x080C9164`, `0x080C91B4`) [**verified**].
- **`AF 15` (`0x080C9EB4..0x080C9EE8`):** Checks `error_flag == 0 && active_hdr != NULL && bytes_written == declared_size`, clears **NV Key `0xE3`** (`0x080C9EDA -> 0x080C90CC`), and sets state `= 2`, which delays `2,500 ms` (`0x080CAA4A`) and triggers system reset (`0x080CAA7A -> 0x080C853C`) [**verified**].
- **`tools/el15_flash.py:276-328` alignment:** Sends `AF 11..AF 14` for `seg1`, then `AF 11..AF 14` for `seg2`, and sends `AF 15` once at the end [**verified**].

### 2.4 Flash State If Transfer Stops Mid-Flight

| Failure Point | Flash State | NV Key `0xE3` | Next Boot Outcome |
| --- | --- | --- | --- |
| Stop after `AF 12` succeeds | Target `[first..last]` sectors are `0xFF` | **`1`** (set at `0x080C9CFE`) | Bootloader stays safely in USB-HID DFU (`0x080CA9B6`) [**verified**] |
| Stop partway through `AF 13` | Prefix of target segment written, tail `0xFF` | **`1`** | Bootloader stays safely in USB-HID DFU (`0x080CA9B6`) [**verified**] |
| Stop after `seg1` `AF 14`, before `seg2` `AF 15` | `seg1` updated, `seg2` old | **`1`** (`AF 15` not reached) | Bootloader stays safely in USB-HID DFU (`0x080CA9B6`) [**verified**] |
| User flashes ONLY `seg1` or ONLY `seg2` through `AF 15` | `seg1` and `seg2` out of sync | **`0`** (cleared at `0x080C9EDA`) | **HAZARD:** Bootloader jumps to `0x08001000` without checking `0x08020000`! Requires `seg1` boot-time `seg2` check (Section 6) [**verified**] |

---

## 3. Stage-1 Stub (`0x08000000`) & Stage-2 (`0x080C8000`) Boot Decision

- **Stage-1 stub (`backup_el15/bootloader_4k.bin`, `0x08000000..0x080009EB`, `2,540 B` non-`0xFF`, identical on Unit 1 and Unit 2 `sha256=ec079cd0...`):**
  1. `Reset_Handler` (`0x08000224`) calls `0x080005CC` to verify option byte `EOPB0 == 0xFE` (`224 KiB` SRAM / `128 KiB` ZW; programs and resets if not `0xFE`) [**verified**].
  2. Calls `0x08000314` (FPU + HICK reset) and `0x08000184` (C runtime init -> `main()` at `0x080007A4`) [**verified**].
  3. `main()` (`0x080007A4`) configures `240 MHz` PLL (`0x08000914`), loads **`0x080C8000`** (`0x080007AA`, literal `0x080007B4`), disables all NVIC IRQs (`0x080007B8`), sets `PRIMASK = 1`, loads `MSP` + `Reset` from `0x080C8000`, and **unconditionally jumps to the `36 KiB` DFU bootloader** (`0x0800077C..0x0800079C`) [**verified**].
  4. **Stage-1 (`0x08000000`) NEVER reads `0x08001000` or `0x08020000`** [**verified**].
- **Stage-2 DFU bootloader (`0x080C8000`, `main()` at `0x080CA924..0x080CA9E8`):**
  1. Constructs a 21 B device/UID buffer at `0x20000E00` from the MCU 96-bit UID at `0x1FFFF7E8` (literal `0x080CAA90`, 12-character hex conversion loop `0x080CA95C..0x080CA97A`) [**verified**]; this implies the unit's "factory serial" in Sector `511` is generated by the bootloader from the MCU UID [**implied**].
  2. Reads OEM Sector `511` Key `0xF0` (`0x080C9144`). If missing or mismatched against `0x20000E00`, checks ONLY `(*(uint32_t *)0x08001000 >> 24) == 0x20` (valid SRAM `MSP` at `seg1` vector 0, `0x080CA9A2..0x080CA9AA`); if invalid, enters DFU mode (`0x080CA9E8`). If `MSP` is valid, Stage-2 **rewrites Key `0xF0` to Sector `511` during boot** (`0x080CA9AC -> 0x080C9164`) [**verified**] — note that any state leaving Key `0xF0` invalid causes a Flash write in Sector `511` on every boot (Flash wear and power-loss exposure).
  3. Checks NV Key `0xE0` (`0x080CA9B0 -> 0x080C99AC`, set by `SYST:DFU`) and NV Key `0xE3` (`0x080CA9B6 -> 0x080C9914`, set by `AF 12`); if either is non-zero, enters DFU mode [**verified**].
  4. Polls Gear key (`PE15`, `0x080C9A90`) up to `2,000 ms` (`0x080CA9CE`); if released, calls `0x080C9BB8(0x08001000)` to boot `seg1` [**verified**].
  5. **Stage-2 NEVER inspects `0x08020000` (`seg2`) for vector validity, header magic, or CRC** [**verified**].

**Effect of missing or mismatched `seg2`:** If `seg1` at `0x08001000` has a valid `0x20xxxxxx` MSP and NV Keys `0xE0`/`0xE3` are `0`, the bootloader WILL jump to `seg1`. Any unguarded call into `seg2` will immediately execute `0xFFFFFFFF` or stale code and trigger a HardFault (`Default_Handler`, which still forces Load hard-OFF `0x0FFF0000`, but leaves the unit stuck in `wfi` until power-cycled with Gear held). Therefore `seg1` MUST validate `seg2` before referencing any `seg2` address (Section 6).

---

## 4. Flash Bank Layout & Erase-Stall Analysis

| Region | Address Range | Size | Sectors (`2 KiB`) | Flash Bank | Wait State |
| --- | --- | ---: | --- | --- | --- |
| Stage-1 stub | `0x08000000..0x08000FFF` | `4 KiB` | `0..1` | **Bank 1** | ZW (`240 MHz`) |
| App `seg1` | `0x08001000..0x0801FFFF` | `124 KiB` | `2..63` | **Bank 1** | ZW (`240 MHz`) |
| Proposed `seg2` (stock `seg2` slot) | `0x08020000..0x08061FFF` | `264 KiB` | `64..195` | **Bank 1** | NZW (`0.4×`) |
| LittleFS (Bank 1 half) | `0x08062000..0x0807FFFF` | `120 KiB` | `196..255` | **Bank 1** | NZW (`0.4×`) |
| LittleFS (Bank 2 half) | `0x08080000..0x080ADFFF` | `184 KiB` | `256..347` | **Bank 2** | NZW (`0.4×`) |
| OEM NV + guard | `0x080AE000..0x080C7FFF` | `104 KiB` | `348..399` | **Bank 2** | NZW (`0.4×`) |
| Real DFU bootloader | `0x080C8000..0x080D0FFF` | `36 KiB` | `400..417` | **Bank 2** | NZW (`0.4×`) |
| OEM Cal & Unit ID | `0x080D1000..0x080FFFFF` | `188 KiB` | `418..511` | **Bank 2** | NZW (`0.4×`) |

- **Bank boundary (`0x08080000`):** Verified in `v2_seg1:0x08006B66..0x08006B98` and `bsp/at32f403a/el15_flash_nzw.c` [**verified**]. `seg2` (`0x08020000..0x08061FFF`) lies **entirely in Bank 1**; LittleFS (`0x08062000..0x080ADFFF`) crosses from Bank 1 into Bank 2 at `0x08080000` [**verified**].
- **No Read-While-Write (AN0023 / ES0002):** AT32F403A does not support concurrent Flash fetch during erase/program across internal Flash, and `bsp/at32f403a/el15_flash_nzw.c:49-97` executes `xEraseSectorRam()` and `xProgHalfwordsRam()` strictly from `.ramfunc` (SRAM `0x20000000`) with global IRQs disabled (`PRIMASK = 1`) [**verified**].
- **Consequence for `seg2`:** Executing code from `seg2` (Bank 1 NZW) does **not** worsen or improve runtime Flash-write stall behaviour relative to ZW, because **all** Flash writes already execute from SRAM with IRQs masked — freezing `SysTick`, `USART1_IRQHandler`, and the `200 Hz` safety loop regardless of whether app code is in ZW or NZW [**verified**]. Thus the P1 invariant (**zero Flash erase/program while `load_on == true`**) applies identically with or without Group B.
- **AT32F403A Flash Timing & Endurance:** Web-sourced from Artery *AT32F403A Series Datasheet* (*Internal Flash memory characteristics*): `2 KiB` sector erase `tSE` = **max `500 ms`** (typ `~50 ms`, exact typ value **unverified**); half-word/word program `tPROG` = typ `50 µs` / max `200 µs`; endurance `NEND` = min `100,000` cycles. **Local PDF verification status: unverified** (confirm exact datasheet revision/table number against archived Artery `DS_AT32F403A` PDF before hard-coding timing constants).

---

## 5. Measured Hot/Cold Partition (`build/el15_open.elf` & `.map`, `67f79c1`)

Measured directly from `arm-none-eabi-nm -S build/el15_open.elf` and `build/el15_open.map` (`ATK_PROTO=1`, `el15_open.bin = 111,304 B`, `.isr_vector = 404 B`, `.text = 109,848 B` [`73,818 B` code + `35,964 B` rodata], `.ramfunc = 780 B`, `.data = 268 B`, `4 B` align) [**verified**]:

### 5.1 Must Stay in ZW (`seg1`, `0x08001000..0x0801FFFF`)

| Subsystem (ZW Mandatory) | Measured Size (`67f79c1`) | Reason |
| --- | ---: | --- |
| `.isr_vector` + `g_sEl15ImgHdr` + Startup + `Default_Handler` + `SysTick` + `USART1` + Safety + Control + Cal + ADC + Hist + RX Ring | `4,554 B` (named) | Real-time `200 Hz` P1 safety/control & IRQ latency |
| Active UI screens (`LOAD`, `BATT`, `DCR`, `PLOT`, TopBar, Footer, Strip rasterizer) | `7,478 B` (named) | Live waveform & readout rendering at `10–20 Hz` |
| `main()`, BSP, XMC LCD, USB-CDC, `el15_libc_min`, `__popcountsi2`, safe-mode fallback | `32,552 B` (named) | Boot path, USB-CDC SCPI/OTA recovery, hardware drivers |
| `.ramfunc` LMA (`780 B`) + `.data` LMA (`268 B`) + align (`4 B`) | `1,052 B` | Must copy to SRAM before `seg2` validation |
| Unnamed ZW literals/strings (core + BSP + active UI) | `~3,187 B` (**estimate** of `9,687 B` total unnamed) | Inline string/float literals |
| **ZW Base Subtotal** | **`~48,823 B`** | |

### 5.2 Cold Candidates for NZW (`seg2`, `0x08020000..0x08061FFF`)

| Tier & Cold Subsystem | Measured Named Size (`67f79c1`) | Est. Associated Unnamed `.rodata` Strings | Move Priority |
| --- | ---: | ---: | --- |
| **Tier 1a:** Help BPE blobs + tables + decoder (`el15_help*`) | `11,899 B` (`20` syms) [**verified**] | `~0 B` (all BPE in named arrays) | Highest (pure cold data) |
| **Tier 1b:** UI 2-bit AA Font bitmaps (`Md10x16` `5,136 B`, `Lg14x24` `1,920 B`, `Xl18x30` `3,000 B` + metrics) | `10,398 B` (`12` syms) [**verified**] | `0 B` | High (or keep `Lg`/`Xl` in ZW) |
| **Tier 2a:** Non-active UI screens & popovers (`MENU`/`MODE`/`PROT`/`PROF`/`COMM`/`SYS`/`DIAG`/`HELP`/`FAULT`/`TEXT_EDIT`/`NUM_EDIT`/`MAIN`) | `6,012 B` (`12` syms) [**verified**] | `~1,500 B` (**estimate**) | High |
| **Tier 2b:** SCPI descriptors (`s_el15_cmds` `2,492 B`, `asIeee` `588 B`, `P_*`, `KW_*`) | `4,224 B` (`43` syms) [**verified**] | `~4,500 B` (**estimate** — SCPI help/path strings) | High |
| **Tier 2c:** SCPI parser engine & command handlers (`scpi*`, `xCmd*`, `cmd_*`) | `7,948 B` (`115` syms) [**verified**] | `~500 B` (**estimate**) | Medium (keep `INP OFF` / safe-mode stub in ZW) |
| **Tier 3:** LittleFS + Storage + OTA Staging + Profiles (`lfs_*`, `Storage*`, `Ota*`, `Prof*`) | `15,500 B` (`76` syms) [**verified**] | `~0 B` | Medium (runs only when Load OFF; keep `.ramfunc` in ZW) |
| **Total Cold Movable (Tiers 1–3)** | **`55,981 B` named** [**verified**] | **`~6,500 B` strings** (**estimate**) | **Total `~62,481 B`** |

### 5.3 Resulting Footprint After Full Tier 1–3 Split (**Estimate**)

- **ZW (`seg1`):** `~48,823 B` base + `~2,500 B` (`seg2` CRC32/build-ID validator + minimal safe-mode USB OTA responder + cross-segment dispatch veneers) = **`~51.3 KiB` / `124 KiB`** -> **`~72.7 KiB` free ZW** (**estimate**).
- **NZW (`seg2`):** `~62.5 KiB` + `64 B` `seg2` header = **`~62.6 KiB` / `264 KiB`** -> **`~201.4 KiB` free NZW** (**estimate**).
- *(Conservative Tier 1 + Tier 2 data-only split without moving LittleFS or SCPI code: moves `~28–32 KiB`, giving `~43–47 KiB` free ZW with minimal cross-segment coupling [**estimate**].)*

---

## 6. NZW Performance Impact Analysis

- **Documented NZW Speed Ratio:** Per Artery **AN0023** (*AT32F403A/407 Getting Started Guide*, ZW/NZW Flash architecture — web-sourced; **local PDF section number unverified**), NZW execution runs at **`0.4×`** of ZW (`240 MHz × 0.4 = 96 MHz` effective, i.e., `2.5×` slower instruction/rodata fetch than `240 MHz` ZW).
- **Estimated Latency Impact by Function Class (all estimates; unverified on silicon):**

| Function Class | Est. ZW Time (`240 MHz`) | Est. NZW Time (`96 MHz`, `2.5×`) | Practical System Impact |
| --- | --- | --- | --- |
| Help BPE decode (`UI HELP` / `SCPI_TOPIC` / `SYST:HELP?`) | `~5–15 µs` (**estimate**) | `~12–38 µs` (**estimate**) | Negligible (`< 0.12%` of `33 ms` frame) |
| Cold UI screens (`MENU`, `PROT`, `SYS`, `DIAG`, popovers) | `~1–3 ms` (**estimate**) | `~2.5–7.5 ms` (**estimate**) | Imperceptible (XMC LCD bus time dominates; `> 130 fps` cap) |
| Font bitmaps (`.rodata` reads during active `LOAD`/`PLOT`) | `~1–2 ms` (**estimate**) | `~2–4 ms` (**estimate**) | Negligible at `10–20 Hz` UI refresh (or keep `Lg`/`Xl` in ZW) |
| SCPI dispatch (`MEAS:VOLT?`, `CURR`, `SYST:HELP:JSON?`) | `~10–40 µs` / `~1.5 ms` JSON (**estimate**) | `~25–100 µs` / `~3.8 ms` JSON (**estimate**) | Dominated by `1 ms` USB-FS polling & `115200` bps BT UART |
| LittleFS / Storage / OTA staging | `~0.2–1 ms` CPU (**estimate**) | `~0.5–2.5 ms` CPU (**estimate**) | Dominated `100×` by `~50–500 ms` Flash sector erase (Load OFF only) |

Hot real-time paths (`SysTick`, `USART1_IRQ`, `LTD2220`/`SC1641` SPI4 polling, `el15_safety_check`, `el15_ctrl_update_meas`, `vActiveLoadRegulateTick`) remain **100% in ZW (`240 MHz`)** -> **zero impact on P1/P3 control-loop performance**.

---

## 7. OTA Bundle & Power-Loss Safe Design

### 7.1 Bundle Manifest & On-Flash `seg2` Header

- **`seg2` Header at `0x08020000` (`32 B`, `el15_seg2_hdr_t`):**
  - `u32Magic = 0x32475345UL` (`"ESG2"`), `u16BoardId = el15OTA_BOARD_ID` (`0x0307U`, matching `core/el15_ota.h:22` and `tools/el15_ota.py:23`), `u16HdrVer = 1U`, `u32BuildId` (identical 32-bit build hash compiled into `seg1`'s `g_sEl15ImgHdr` at `0x08001184`), `u32PayloadLen` (`<= 264 KiB`), `u32PayloadCrc32` (CRC32 over `0x08020020..0x08020000 + u32PayloadLen`), `u32ApiTableAddr` (fixed dispatch struct pointer in `seg2`), `u32HdrCrc32`.
- **Dual-Segment OTA Bundle (`/ota/stage.bin`, `64 B` `el15_ota_bundle_hdr_t` + `seg2.bin` + `seg1.bin`):**
  - `u32Magic = 0x31424C45UL` (`"ELB1"`), `u32BuildId`, `u32Seg1Off`, `u32Seg1Len`, `u32Seg1Crc32`, `u32Seg2Off`, `u32Seg2Len`, `u32Seg2Crc32`, `u32BundleCrc32`.
  - Backward compatibility: `SYST:OTA:BEG` continues to accept single-segment ZW images (magic at `0x184` = `EL15`) OR `"ELB1"` dual-segment bundles seamlessly.

### 7.2 Mandatory Commit Order & Power-Loss Recovery Matrix

1. **Pre-Commit Gate:** USB-CDC only, `SYST:DIAG ON`, Load forced OFF (`DAC_D12RD = 0x0FFF0000`, `PA1=0`, `PA2=0`, `TMR2_C2DT=0`), full stream verification of `bundle_crc32`, `seg1` vectors + `0x184` marker, `seg2` header + `build_id` match + `seg2_len <= 270,336 B`.
2. **Commit Step 1 — Program `seg2` (`0x08020000`) FIRST:** From existing `.ramfunc` sector erase/program helpers (`el15_flash_nzw.c`, extended to allow `[0x08020000..0x08061FFF]` strictly during verified OTA commit), erase and program `seg2` sector-by-sector with per-sector WDT reload, then verify `seg2` CRC32 directly in Flash.
   - *Power loss during Step 1:* Old `seg1` (`0x08001000`) is intact. On boot, old `seg1` detects `seg2` `build_id`/CRC32 mismatch -> enters **ZW Minimal Safe Mode** (Load hard-OFF `0x0FFF0000`, red LCD notice, USB-CDC alive supporting `*IDN?`, `SYST:DIAG`, `SYST:OTA:*`, `SYST:DFU`). Recovery requires no button press!
3. **Commit Step 2 — Program `seg1` (`0x08001000`) SECOND:** Same atomic SRAM `.ramfunc` commit (`xEl15FlashOtaCommitFromRam`) reading `seg1` from `/ota/stage.bin` (`seg1_off..seg1_off+seg1_len`), `3×` retry, `SCB_AIRCR` reset.
   - *Power loss during Step 2:* Stock Stage-1 (`0x08000000`) and Stage-2 DFU (`0x080C8000`) are never touched; Gear-key USB-HID DFU recovery always restores both segments.

### 7.3 SRAM & LittleFS Space Budget

- **SRAM:** `0 B` extra static SRAM (reuses existing `124 KiB` `g_uHistOta` union or `2 KiB` streaming sector buffer from LittleFS) [**estimate**].
- **LittleFS (`304 KiB` partition, `152 × 2 KiB` sectors):**
  - Combined `seg1` (`~52 KiB`) + `seg2` (`~63 KiB`) + `64 B` header = **`~115 KiB`** (`58` sectors), leaving **`~189 KiB` (`94` sectors)** for `/cfg/*`, `/log/*`, and LittleFS COW metadata [**estimate**].
  - Even at `seg1 = 100 KiB` + `seg2 = 100 KiB` (`200 KiB` bundle), `104 KiB` remains free; if a future bundle ever exceeded `220 KiB`, a two-step OTA (`SYST:OTA:SEG2` then `SYST:OTA:SEG1`) caps peak LittleFS usage at `max(seg1, seg2) <= 124 KiB`.

---

## 8. Risks & Open Questions

1. **HW 1.x (`SC1641`) DFU bootloader (`unverified`):** Both archived dumps are HW 2.0 (`hdr[2]/10 == 2` at `0x080C9C66`). HW 1.x DFU sector limits for `0xA1` and `AF 14` behaviour are **unverified** until a HW 1.x Stage 0 dump is obtained.
2. **Future factory DFU revisions (`unverified`):** Unit 1 (`36,192 B`) and Unit 2 (`36,184 B`) already carry two distinct DFU builds; while their `AF 10..AF 15` logic is identical, future production batches could change `0xA1` bounds or Sector `511` side effects.
3. **Cross-segment LTO discipline:** A single-ELF `.nzw.*` linker split is simpler than two independent ELFs, but GCC LTO (`-flto=auto`) can cross-inline between ZW and NZW unless functions are explicitly tagged (`__attribute__((noinline, section(".nzw.text")))`) and verified by a post-link ELF section-boundary audit script in CI.
4. **Manual single-segment DFU flash hazard:** If a user flashes a single-segment `.atk` over a dual-segment install (or vice versa), `AF 15` clears Key `0xE3` and boots `seg1`. Mandatory `seg1` boot-time `seg2` verification + Minimal Safe Mode completely mitigates bricking.
5. **Local datasheet PDF citation (`unverified`):** Confirm AT32F403A `tSE` (`500 ms` max), `NEND` (`100 kcycles`), and AN0023 `0.4×` NZW ratio against locally archived Artery PDFs prior to implementation.

---

## 9. Quantified Backlog Sizing & Decision Threshold

### 9.1 Verified Baseline Sizes (`67f79c1`, Local vs CI Toolchain)

| Artifact | CI `arm-none-eabi-gcc 14.2.1` (Run `52369818649`) | Local `arm-none-eabi-gcc 16.2.0` | CI Delta | Worst-Case ZW Free (`126,976 B` slot) |
| --- | ---: | ---: | ---: | ---: |
| `el15_open.bin` (`ATK_PROTO=1`) | **`111,760 B`** | `111,304 B` | `+456 B` | **`15,216 B`** (`14.86 KiB`) [**verified**] |
| `el15_open.bin` (`ATK_PROTO=0`) | `109,924 B` | `109,500 B` | `+424 B` | `17,052 B` (`16.65 KiB`) [**verified**] |
| `el15_dumper.bin` | `3,524 B` | `3,556 B` | `-32 B` | `12,860 B` (`16 KiB` cap) [**verified**] |

### 9.2 Queued Backlog Budget (Worst-Case CI Baseline: `15,216 B` Free ZW)

| Queued Backlog Item | Estimated ZW Flash Cost (**Estimate**) | Cumulative Worst-Case Free ZW (`ATK_PROTO=1`, CI `14.2.1`) |
| --- | ---: | ---: |
| Baseline (`67f79c1`, CI `111,760 B` / local `111,304 B`) | `0 B` | **`15,216 B`** (local `15,672 B`) [**verified**] |
| `P3-2` (Help body-line `_Static_assert` + tail skip) | `~40 B` | `~15,176 B` |
| `G-07` (RAM-buffered adaptive session log producer + flush) | `~1,800–2,500 B` | `~12,676–13,376 B` |
| `C-09` (SCPI `TRAC:DATA?` waveform export) | `~1,000–1,800 B` | `~10,876–12,376 B` |
| `C-07` (Transient/dynamic pulse mode `TRAN:*` + UI) | `~2,500–4,000 B` | `~6,876–9,876 B` |
| `C-08` (Sequence/list mode `LIST:*` + `SOUR:TIM`) | `~3,000–5,000 B` | `~1,876–6,876 B` |
| `D-01 / Ed25519` (opt-in `EL15_OTA_SIGN=1`) | `~4,500–7,500 B` | **`-5,624 .. +2,376 B` (OVERFLOW RISK)** |

### Decision Rule
- **Now (`15,216 B` worst-case CI free ZW / `15,672 B` local):** **Keep single-segment `124 KiB` ZW architecture.** Implement `G-07`, `P3-2`, `C-09`, and `C-07` directly in ZW with zero dual-segment OTA/DFU complexity.
- **Start Group B when:**
  1. Worst-case free ZW Flash (`ATK_PROTO=1`, across local and CI `arm-none-eabi-gcc`) falls below **`4,096 B` (`4 KiB`)**; **OR**
  2. Immediately prior to implementing **`C-08` (`LIST:*`) + `D-01` (`Ed25519`)** in the same build.
- **Recommended first step when triggered:** Start with a **Tier 1 data-only `seg2`** (`el15_help_data.h` + `el15_fonts.h`, `~22 KiB`, accessed through a single validated `const el15_seg2_assets_t *` table at `0x08020020`) before moving executable code, yielding `~35 KiB` free ZW with minimal LTO/cross-call risk.
