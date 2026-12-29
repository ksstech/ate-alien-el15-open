# Alientek EL15 Open Firmware — On-Device GUI & Menu Reference

**Display:** 1.9" IPS Color LCD, **320 × 170 px** (landscape, RGB565, **NON-TOUCH**, zero-LVGL direct XMC strip rendering + 2-bit anti-aliased fonts)  
**Physical Controls (per *EL15 User Manual V1.3* §2.1–2.2 — 9 buttons, NO rotary encoder, NO touch):**
- `⚙` — Short press: Open/toggle `MENU` · Long press (`>= 1.0 s`): Open 2-page Context **HELP** overlay (hold while plugging USB-C = stock DFU)
- `⌂` — Short press: Active operating screen (`LOAD`/`BATT`/`DCR` or `MAIN`) · Long press (`>= 1.0 s`): Display Sleep now
- `↩` — Consistent 1-level-up Back (pops navigation stack, aborts popover, exits `PLOT` Pause → Live)
- `⏻` — Short press: Immediate Emergency Load OFF from any screen / Load ON · Long press (`>= 1.0 s`): Lock/Unlock keypad (`LCK`)
- `▲` / `▼` — Move Focus Ring / Change selected digit in Popover / Change `PLOT` window (auto-repeats on hold); leaving a row with an unconfirmed inline stepper draft cancels it cleanly
- `◀` / `▶` — Move Focus Ring / Move digit cursor in Popover / Pan `PLOT` trace / Step inline discrete options in `SYSTEM`, `COMM`, and `EDIT PROFILE` (RAM draft, zero Flash writes until `OK`)
- `OK` — Short press: Drill down / Open Digit-Edit Popover / Enter `LIST` `STEP #` inline stepper (`◀ S# MODE ▶`) / Open `PLOT` or `PROTECT` from focused `LIST` `STATE`/`CHECK` hero box / Confirm & persist inline stepper draft to LittleFS / Acknowledge fault · Long press (`>= 1.0 s` on `LIST` `STEP #` card, Load OFF): cycle step mode (`CC → CV → CR → CP`) and persist to `/cfg/seq.bin`; on `LIST` `STATE`/`CHECK` hero box: open secondary shortcut (`PROTECT` when clean, `PLOT` when conflict)

> **Live Hardware Screenshots (`v0.1.16`):** View all 27 actual hardware photos in [`docs/screenshots/README.md`](screenshots/README.md). Early design SVG mockups are also archived in [`docs/ui/index.html`](ui/index.html) (`python3 tools/gen_ui_mockups.py`).

> [!IMPORTANT]
> **Safety Rule:** Holding **⚙** while plugging in USB-C always enters the stock DFU bootloader (`0x08000000`). On the running UI, any latched fault overrides the center view with a high-contrast red banner showing the fault name and requiring explicit acknowledge (`INP:PROT:CLE`, `OK`, or `↩` after fault clears).

---

## 1. Persistent Top Status Bar (320 × 22 px, `y = 0..21`)
Shown on every screen:
```text
┌────────────────────────────────────────────────────────────────┐
│ [CC]  USB  BLE  4W   LOAD:OFF      LOCK  DG  REC    32.4°C     │
└────────────────────────────────────────────────────────────────┘
```
- **Mode badge:** `CC` / `CV` / `CR` / `CP` / `BATT` / `DCR` / `TRAN` / `LIST` (color-coded)
- **Link pills:** `USB` (active USB-CDC), `BLE` / `SPP` (BT active), `4W` (XT30 remote sense enabled)
- **State pills:** `LOAD:ON` (bright green) / `LOAD:OFF` (muted gray) / `FAULT` (flashing red)
- **Safety pills:** `LOCK` (`SYST:RWL`), `DG` (amber when `SYST:DIAG ON` unlocked)
- **Right:** Heatsink temperature (`°C`) + fan icon (0–5 bars)

---

## 2. Screen Hierarchy

```text
ACTIVE OPERATING SCREEN (MAIN / LOAD / BATT / DCR / TRAN / LIST)
 ├─ [Short Press ⏻] ──────── Emergency Load OFF (any screen) / Toggle Load ON
 ├─ [Long Press ⏻ ≥ 1 s] ─── Toggle Keypad Lock (LCK)
 ├─ [Long Press ⌂ ≥ 1 s] ─── Immediate Display Sleep (backlight 0%, any key wakes)
 ├─ [▲▼◀▶ + OK] ──────────── Move cyan Focus Ring & open Digit-Edit Popover (persists to LittleFS)
 └─ [Press ⚙] ────────────── MENU (2×4 Zero-Duplication Tile Grid)
                               ├─ 1. MODE      ── CC / CV / CR / CP / BATT / DCR / TRAN / LIST
                               ├─ 2. PROTECT   ── OVP / OCP / OPP / OTP / UVP / Clear
                               ├─ 3. GRAPHS    ── Live/Paused V/I/P trend (5 / 15 / 30 / 60 / 300 s)
                               ├─ 4. PROFILES  ── P0..P7 NVS Load / Direct Field Editor (`EDIT PROFILE P#`)
                               ├─ 5. SENSE     ── 2-Wire (INT) / 4-Wire XT30 (EXT) toggle
                               ├─ 6. COMM      ── USB-CDC / BT (BLE+SPP) / Name / Failsafe
                               ├─ 7. SYSTEM    ── Brightness, Dim, Saver, Buzzer, Boot Mode, Auto Timer, *RST
                               └─ 8. DIAG      ── About, IDN, SYST:DIAG Unlock, SCPI HELP (9 Topics), DFU
```

---

## 3. Detailed Screen Layouts

### A. `MAIN` (Standby) & `LOAD` (`CC`/`CV`/`CR`/`CP`) Operating Screens
```text
┌────────────────────────────────────────────────────────────────┐
│ [CC]  USB  BLE  2W   OFF                            28.5°C     │
├────────────────────────────────────────────────────────────────┤
│  12.000 V          │  SET:  2.0000 A                           │
│   2.0000 A         │  PLOT ▶      00:12:34  (or T00:02:00)     │
│  24.00 W           │  0.412 Ah    4.94 Wh   OxP 62V 12.5A      │
├────────────────────────────────────────────────────────────────┤
│ ⚙ Menu   ▲▼◀▶ Move   OK Edit   ⏻ Run                           │
└────────────────────────────────────────────────────────────────┘
```
- **Boot screen (`MAIN`):** Standby voltmeter showing passive input voltage, `PROF ◀ P0: DEFAULT CC ▶` profile selector, and active protection summary (Load always boots OFF).
- **Left column (`LOAD` hero digits):** Live `V`, `I` (auto-ranging `0.0000 A -> 10.000 A`), `W`, and `Ω`.
- **Right column:** Active setpoint card (`OK` opens Digit-Edit Popover), `PLOT ▶` shortcut, elapsed time (or `T00:00:00` countdown in amber/green when `Auto Timer` is armed; `BATT` middle bar and `TRAN` top-right hero label `T<sec>s` surface the active timer similarly), and `Ah`/`Wh`.
- **Bottom hint bar (20 px, `y = 150..169`):** Context-sensitive key hints using physical EL15 keycap icons.

### B. `MODE` Submenu (8-Mode Scrollable List with 3 px Scrollbar & Profile Banner)
- **Top banner (`PROFILE`):** Displays the **last used** persisted NVS test profile (or **default** profile at slot `0` if none selected yet), showing profile name and summary (`◀▶` on `MAIN` cycles saved valid NVS profiles `P0..P7`; `OK` activates with Load forced OFF first). A `3 px` vertical scrollbar at the right margin (`x = 313`) indicates the active `6/8` scroll position.
- `CC (Constant Current)` — `0.000 – 12.000 A`
- `CV (Constant Voltage)` — `0.100 – 60.000 V`
- `CR (Constant Resistance)` — `0.1 – 7500.0 Ω`
- `CP (Constant Power)` — `0.00 – 150.00 W`
- `BATT (Capacity Test)` — enters battery discharge view with `Ah`, `Wh`, cutoff voltage
- `DCR (Internal Resistance)` — 2-step pulse measurement returning `mΩ`
- `TRAN (Dynamic Pulse)` — Hardware `TMR5` (`10 µs` tick) CC transient load (`CONT` `0.1–500 Hz` / `1–99%` duty, `PULS` `1 ms–10 s` one-shot, `TOGG` `A ↔ B` toggle) with 2×3 borderless cards (`MODE`, `LVL A`, `LVL B`, timing/`TRIG ▶`, `PLOT ▶`), live `OFF`/`LVL A`/`LVL B` status pill, and automatic Load-OFF persistence to LittleFS `/cfg/seq.bin`
- `LIST (Sequence List)` — Programmable `1..16`-step mixed `CC`/`CV`/`CR`/`CP` sequence (`0.05..86400.00 s` dwell, exact `7`-digit `10 ms` integer popover) persisted to LittleFS `/cfg/seq.bin` (Load-OFF gated; `*RST` resets volatile working state without erasing `/cfg/seq.bin`), with repeat (`0 = INF`, `1..9999`), volatile timed auto-stop (`SOURce:TIMer` `0..86400 s`), pre-flight `OxP` validation of all active steps (top-right red `CHECK` + `S# OxP` pill and per-step red `>OxP!`/`ERR!` on offending `LEVEL` cards while Load is OFF), live active-step tracking while running (preserving edited step index on stop), and a `7`-item Focus Ring (`0..5` = 2×3 cards `STEPS`/`REPEAT`/`TIMER`/`STEP #`/`LEVEL`/`DWELL`, `6` = top-right `STATE`/`CHECK` hero box with `2 px` cyan Focus Ring):
  - **Card `3` (`STEP #`, Load OFF):** Pressing `OK` enters amber `◀ S# MODE ▶` inline stepper (`◀/▶` step backward/forward modulo `STEPS`, `▲/▼` cycle `CC ↔ CV ↔ CR ↔ CP`, `OK` confirm & persist `/cfg/seq.bin` if mode changed, `↩` cancel restoring pre-edit step/mode); `Hold OK >= 1.0 s` remains a direct `CC→CV→CR→CP` shortcut.
  - **Focus `6` (Top-Right `STATE` / `CHECK` Hero Box):** When clean (`STATE IDLE` / running), `OK` opens `PLOT` and `Hold OK` opens `PROTECT` (`OK Plot  HoldOK Prot  ↩ Mode`). When a step conflicts (`CHECK S# OxP`), `OK` opens `PROTECT` and `Hold OK` opens `PLOT` (`OK Prot  HoldOK Plot  ↩ Mode`). Returning via `↩` restores `LIST` focus `6`.

### C. `PROTECT` Submenu (Instant Latched Trips)
| Item | Range | Default | SCPI Equivalent |
| --- | --- | --- | --- |
| `OVP` | `0.5 – 62.0 V` | `62.0 V` | `VOLT:PROT <v>` |
| `OCP` | `0.1 – 12.5 A` | `12.5 A` | `CURR:PROT <a>` |
| `OPP` | `0.5 – 153.0 W` | `153.0 W` | `POW:PROT <w>` |
| `OTP` | `50 – 90 °C` | `85 °C` | `SYST:TEMP:PROT <c>` |
| `UVP` | `OFF / 0.1 – 60.0 V` | `OFF` | `VOLT:OFF <v>` |
| `Clear Fault` | Action | — | `INP:PROT:CLE` |

### D. `GRAPHS` (`PLOT`) Submenu
- **Live vs Paused (`HOLD`):** Pressing **`OK`** (or **`◀`** from `LIVE`) freezes a full `60 KiB` snapshot of both history tiers (`15 s @ 200 Hz` Tier 1 + `300 s @ 10 Hz` Tier 2) while the live `200 Hz` ADC/safety loop and live ring keep recording uninterrupted in the background.
- **`▲` / `▼`:** Select time window (`5 / 15 / 30 / 60 / 300 s`, non-clearing; `▲` = longer, `▼` = shorter). When `PAUSED`, the inspected cursor timestamp stays anchored and the viewport re-centers around it, automatically selecting Tier 1 (`<= 15 s` viewport) or Tier 2 `min/max/avg` (`> 15 s`).
- **`◀` / `▶`:** Move cursor across frozen trace (`1 px` tap, `5 px` hold) and show an auto-flipping exact-value popup (`Δt`, `V` + `min..max`, `I` + `min..max`, `P`). Scrolling past the left/right edge of a zoomed window (e.g. `5 s`) smoothly pans across the full recorded buffer (`0..-15 s` Tier 1 → `-15..-300 s` Tier 2) and hard-clamps at `START` (oldest sample) or `END` (`0.0 s`, stays paused).
- **`↩` (Back):** In `HOLD` exits Pause back to `LIVE`; in `LIVE` exits `GRAPHS` to previous screen.
- **`⏻` (Power):** Always active for immediate Emergency Load OFF even while display is paused.

### E. `COMM` Submenu
Unified inline stepper on editable rows (`Bluetooth`, `BT Disconnect Failsafe`, `Kelvin Sense`): `◀ / ▶` steps the draft value in RAM (highlighted amber inside `◀ ... ▶` chevrons, zero Flash writes), `OK` commits and persists once to LittleFS, and `↩` (or `▲ / ▼`) cancels and reverts cleanly.
- `USB-CDC SCPI`: `ON` (always active on USB-C data, read-only)
- `Bluetooth`: `ON` / `OFF` (`SYST:COMM:BLE:ENAB`) — `◀/▶` step, `OK` save
- `BT Protocol`: Auto-demuxed native SCPI (ASCII) + optional compile-gated `atk-xtool` binary compatibility (`EL15_ENABLE_ATK_PROTO=1`, `0xAF`/`0xDF` framing, `~1.7 KiB` Flash [`1,780 B` CI `14.2.rel1` / `1,768 B` local] / `56 B` RAM)
- `BT Name`: configured via `SYST:COMM:BLE:NAME` (up to 9 chars, default `EL15`; applies immediately via `AT+RESET` and persists in LittleFS)
- `BT Disconnect Failsafe`: `HOLD` / `LOAD OFF` (safety default) — `◀/▶` step, `OK` save
- `Kelvin Sense`: `2-Wire (INT)` / `4-Wire (EXT)` (`VOLT:SENS`) — `◀/▶` step, `OK` save

### F. `SYSTEM` Submenu (`7`-Row Scrollable List with `3 px` Scrollbar)
Unified inline stepper on rows `0–4` (`Brightness`, `Dim Level`, `Screen Saver`, `Buzzer`, `Boot Screen`): `◀ / ▶` steps in RAM with live backlight PWM preview on `Brightness` and live piezo tone preview on `Buzzer` (zero Flash writes), `OK` confirms and persists once to LittleFS, and `↩` (or `▲ / ▼`) cancels and reverts immediately. A `3 px` vertical scrollbar at `x = 313` indicates the `6/7` visible scroll window.
- `Brightness (Active)`: `1 – 10` (`TMR3_CH4` `PC9` PWM: `19% – 100%`, default `7` = `73%`) — `◀/▶` live preview, `OK` save
- `Dim Level`: `0 – 10` (default `1` = `19%`; `0` = backlight OFF) — `◀/▶` step, `OK` save
- `Dim / Screen Saver Period`: `OFF / 1 / 5 / 10 / 30 min` — `◀/▶` step, `OK` save
- `Auto-Wakeup Triggers`: Immediate full-brightness wake on **alarm/trip**, **system error**, **end of timed test cycle** (timer / battery cutoff / LIST), or **any key press** (first key press wakes only and does not toggle Load ON)
- `Buzzer`: `OFF / 1 – 4` — `◀/▶` live tone preview, `OK` save
- `Boot Screen (Log on)`: `MAIN` (default standby, Load OFF) / `CC` / `CV` / `CR` / `CP` / `BATT` / `DCR` / `TRAN` / `LIST` — `◀/▶` step, `OK` save (Load always boots OFF)
- `Auto Timer`: `OFF` / `1 – 86400 s` (volatile RAM-only auto-stop timer across `CC`/`CV`/`CR`/`CP`/`BATT`/`TRAN`/`LIST`; `OK` opens `EDIT_TIMER_S` popover while Load OFF, blocked with `"Stop load to edit"` while Load ON)
- `Test Profiles / State Slots`: Load or directly edit 8 persisted NVS profiles (`P0..P7`, CRC32 verified) via `MENU → PROFILES → EDIT` (`Mode` and `Sense 2W/4W` use the same `◀/▶` step + `OK` save + `↩` cancel inline stepper; numeric setpoints/limits and `Name` open popovers)
- `Factory Reset (*RST)`: Restores defaults & persists on `OK`

### G. `DIAG / INFO` Submenu
- `Model / FW / HW`: `EL15-OPEN v0.4.0`, MCU `AT32F403A`, `1024 KB` Flash, `224 KB` SRAM, `304 KB` LittleFS
- `SCPI HELP (9 Topics)`: Opens the `3 × 3` categorized SCPI Command & Syntax Matrix (`IEEE / *`, `LOAD/MODE`, `PROTECT`, `MEASURE`, `PROFILES`, `DISPLAY`, `SYSTEM`, `LOG/SENS`, `SYNTAX`) matching `ate-atorch-t3-open` (also accessible via `Hold ⚙ >= 1.0 s` → Page 2 → `OK`); each topic opens a full-height `7`-line view with its short tag (`IEEE`..`SYN`) in the Top Bar pill and `start-end/total` counter in the footer
- `Serial / UID`: 96-bit chip UID
- `Self-Test (*TST?)`: Pass/Fail + active fault mask
- `SCPI Error Queue`: Last 4 entries (`SYST:ERR?`)
- `DIAG Unlock`: Toggle `SYST:DIAG ON|OFF` (volatile, clears on reboot/`*RST`, lights amber `DG` pill)
- `Enter DFU Mode`: **Requires `DIAG Unlock` + confirm dialog** → reboots into `2E3C:5745` bootloader
- `Calibrate` (future): Requires `DIAG Unlock`

---

## 4. Fault Overlay (Modal, Highest Priority)
Triggered immediately on any `EL15_FLT_*` bit:
```text
┌────────────────────────────────────────────────────────────────┐
│   ⚠  PROTECTION TRIPPED — LOAD FORCED OFF                      │
│                                                                │
│      [ OVP ]  Over-Voltage  (65.12 V > 62.00 V)                │
│                                                                │
│      Press OK or Back to Clear (once condition clears)         │
└────────────────────────────────────────────────────────────────┘
```
- Blocks `LOAD ON` until the physical fault condition clears **and** the user (or `INP:PROT:CLE`) explicitly clears the latch.
