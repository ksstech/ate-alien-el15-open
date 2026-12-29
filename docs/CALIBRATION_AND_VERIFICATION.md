# Calibration Architecture & Bench Verification

This document describes how `ate-alien-el15-open` preserves and evaluates the Alientek EL15 factory calibration stored in internal Flash, how the 24-bit ADC and composite 16-bit dual-DAC control loop operate, and the live bench verification results measured across **two independent HW 2.0 units** (`JD9853` `0x985300` and `ST7789V` `0x858552`).

> [!IMPORTANT]
> **Factory Data Integrity:** Open firmware treats all OEM calibration, settings, bootloader, and unit-identity sectors (`0x080AF000..0x080FFFFF`) as **strictly read-only**. Factory calibration data is never erased, patched, or overwritten. Every unit retains its original factory calibration and can be restored to stock firmware at any time (see [CONVERSION_GUIDE.md](CONVERSION_GUIDE.md)).

---

## 1. Read-Only OEM Factory Flash Records

The AT32F403AVGT7 (`1,024 KiB` Flash, `2 KiB` sectors) stores factory calibration and unit identity inside Bank 2 NZW Flash using Artery's `0xAA 0xAA` key-value byte-pair encoding (`[u8Key, u8Val]` pairs terminated by `0xFF 0xFF`).

| OEM Sector | Flash Address | Key(s) | Payload | Purpose | Firmware Implementation |
| --- | --- | --- | --- | --- | --- |
| **Sector 501** | `0x080FA800` | `1`, `3`, `5`, `6` | `24 B` each (`6 × float`) | 3-point piecewise-linear **24-bit ADC** calibration (`V2W`, `V4W`, `IBank1`, `IBank2`) | `bEl15CalLoadOemSector()` ([core/el15_cal.c](../core/el15_cal.c#L111-L127)) |
| **Sector 502** | `0x080FB000` | `9` | `52 B` (`13 × float`) | Composite coarse+vernier **DAC** calibration (`FineGain`, `CC1`, `CC2`, `CV2W`, `CV4W`) | `bEl15CalLoadOemDacSector()` ([core/el15_cal.c](../core/el15_cal.c#L129-L167)) |
| **Sector 511** | `0x080FF800` | `0xF0` / `0x00` | `21 B` | Unit identity (`07 03`, `HW*10` e.g. `0x14` = `HW 2.0`, 12-char ASCII serial) | `bEl15CalLoadOemUnitId()` ([core/el15_cal.c](../core/el15_cal.c#L169-L198)) |

### 1.1 Record Validation & Safe Fallbacks
- Every key-value record is checked for the `0xAA 0xAA` header, exact byte count, finite IEEE-754 floats (`isfinite()`), non-zero segment spans, negative inverting vernier gain (`-200.0 <= fFineGain <= -1.0`), and positive DAC slopes ([core/el15_cal.c](../core/el15_cal.c#L8-L167)).
- If a sector is blank (for example on the host simulator or an uncalibrated board), `vEl15CalInitDefaults()` supplies nominal HW 2.0 curves without crashing or producing `NaN` ([core/el15_cal.c](../core/el15_cal.c#L38-L65)).
- Sector `511` populates `*IDN?` and the `DIAG` screen with the unit's real hardware revision and factory serial (example anonymized format: `ALIENTEK,EL15-OPEN,000000000001,0.4.0-HW2.0`) ([app/el15_main.c](../app/el15_main.c#L1910-L1918)).

---

## 2. 24-Bit ADC Calibration & Adaptive MUX-Settling Discard

### 2.1 Piecewise-Linear ADC Evaluation (Sector `501`)
Each of the four ADC channels (`V2W` Key `1`, `V4W` Key `3`, `IBank1` Key `5`, `IBank2` Key `6`) stores three factory points $(x_0, y_0)$, $(x_1, y_1)$, $(x_2, y_2)$, where $x_i$ is raw signed 24-bit ADC counts and $y_i$ is engineering units (`V` or `A`).

At boot, `bCurvePrecompute()` computes two exact linear segments matching stock `v2_seg1:0x080036C8` ([core/el15_cal.c](../core/el15_cal.c#L20-L25)):

$$m_0 = \frac{y_1 - y_0}{x_1 - x_0}, \quad b_0 = y_0 - m_0 x_0$$

$$m_1 = \frac{y_2 - y_1}{x_2 - x_1}, \quad b_1 = y_1 - m_1 x_1$$

During runtime, `fEl15CalEval()` selects segment `0` when $x_{\text{raw}} < x_1$ and segment `1` when $x_{\text{raw}} \ge x_1$ ([core/el15_cal.c](../core/el15_cal.c#L200-L208)):

$$y(x_{\text{raw}}) = \begin{cases} b_0 + m_0 x_{\text{raw}}, & x_{\text{raw}} < x_1 \\ b_1 + m_1 x_{\text{raw}}, & x_{\text{raw}} \ge x_1 \end{cases}$$

### 2.2 Dual-Bank Shunt Current Summing
The EL15 uses two parallel MOSFET power banks with independent shunt amplifiers connected to `LTD2220` inputs `AIN2` (Bank 1) and `AIN3` (Bank 2), plus voltage sensing on `AIN1` ([core/el15_adc_drv.c](../core/el15_adc_drv.c#L123-L133), [app/el15_main.c](../app/el15_main.c#L2174-L2191)):
- **Single-Bank (`PA1 = 0`, `CC <= 1.20 A`):** ADC cycles 2 channels (`AIN1` → `AIN2`). Total current is $I_{\text{total}} = I_{\text{Bank1}}$.
- **Dual-Bank (`PA1 = 1`, `CC > 1.20 A` or `CV`):** ADC cycles 3 channels (`AIN1` → `AIN2` → `AIN3`). Total current is $I_{\text{total}} = I_{\text{Bank1}} + \max(0, I_{\text{Bank2}})$.

### 2.3 Adaptive MUX-Settling Discard (`v0.1.10`)
Switching the `LTD2220` input MUX from a low-voltage current shunt (`AIN2`/`AIN3`) back to the high-impedance voltage divider (`AIN1`) introduces an RC settling transient of roughly `~1.5 ms`. Without settling discards, running the `LTD2220` in Turbo mode at `660–2000 SPS` integrates the un-settled RC tail and droops `-7.5` to `-8.7 mV` relative to `40 SPS`.

`u8AdcSettleForRate()` ([app/el15_main.c](../app/el15_main.c#L1796-L1805)) discards the exact number of early post-MUX conversions needed to achieve `>= 1.50 ms` settling before reading the clean conversion:

$$f_{\text{scan}} = \frac{f_{\text{SPS}}}{(\text{discards} + 1) \times N_{\text{ch}}}$$

| `SENSe:SAMPling:RATE` (`LTD2220` Turbo) | Period / Conv | Discards after MUX Switch | Settling Time | Settled Time / Channel | Settled Scan Rate (2-ch: `V + I1`) | Settled Scan Rate (3-ch: `V + I1 + I2`) |
| --- | --- | --- | --- | --- | --- | --- |
| `40 SPS` | `25.00 ms` | `0` | `>= 25.0 ms` | `25.00 ms` | `20.0 Hz` | `13.3 Hz` |
| `90 SPS` | `11.11 ms` | `0` | `>= 11.1 ms` | `11.11 ms` | `45.0 Hz` | `30.0 Hz` |
| `180 SPS` | `5.56 ms` | `0` | `>= 5.56 ms` | `5.56 ms` | `90.0 Hz` | `60.0 Hz` |
| `350 SPS` | `2.86 ms` | `1` | `2.86 ms` | `5.71 ms` | `87.5 Hz` | `58.3 Hz` |
| `660 SPS` | `1.52 ms` | `1` | `1.52 ms` | `3.03 ms` | `165.0 Hz` | `110.0 Hz` |
| **`1200 SPS` (default)** | `0.83 ms` | **`2`** | **`1.67 ms`** | **`2.50 ms`** | **`200.0 Hz`** | **`133.3 Hz`** |
| `2000 SPS` | `0.50 ms` | `3` | `1.50 ms` | `2.00 ms` | `250.0 Hz` | `166.7 Hz` |

The default `1200 SPS` (`2` discards) matches the `200 Hz` 2-channel control/history-ring tick while keeping `AIN1` voltage accuracy within `<= 0.4 mV` of `40 SPS`.

---

## 3. Composite ~16-Bit DAC & Closed-Loop Vernier Control (Sector `502`)

### 3.1 Analog Architecture & Mandatory Hard-OFF
The EL15 combines both 12-bit MCU DAC outputs in hardware into a composite ~16-bit reference written atomically via `DAC_D12RD` (`0x40007420`):
- **`DAC_OUT1` (`PA4`, bits `[11:0]`):** Coarse reference (`200..4000` active; factory low/high calibration points at `330` and `3360`).
- **`DAC_OUT2` (`PA5`, bits `[27:16]`):** **Inverting** fine vernier (`200..4000` active, centered at `2000`, negative gain $G_{\text{fine}} \approx -18.9$ fine counts per coarse count).
- **Mandatory Hard-OFF (`el15DAC_HARD_OFF` = `0x0FFF0000`):** Sets `DAC1 = 0` and `DAC2 = 4095` (maximum inverting pull-down), `PA1 = 0`, `PA2 = 0`, and `TMR2_C2DT = 0` ([core/el15_cal.h](../core/el15_cal.h#L31), [app/el15_main.c](../app/el15_main.c#L147-L157)).

### 3.2 Composite DAC Packing & Bank-2 Handover
Given target value $T$ (`A` in `CC`/`CR`/`CP`/`BATT`/`DCR` or `V` in `CV`), factory low point $T_{\text{low}}$, slope $S$ (`counts/unit`), and fine gain $G_{\text{fine}}$ ([core/el15_cal.c](../core/el15_cal.c#L210-L252)):

$$C_{\text{real}} = 330.0 + (T - T_{\text{low}}) \cdot S, \qquad C = \operatorname{clamp}(\lfloor C_{\text{real}} \rfloor, 200, 4000)$$

$$F = \operatorname{clamp}(\lfloor 2000.0 + (C_{\text{real}} - C) \cdot G_{\text{fine}} \rfloor, 200, 4000)$$

- **CC Handover (`el15DAC_BANK2_THRESH_A = 1.2 A`):** Requests `<= 1.20 A` use single-bank coefficients (`cal[1..3]`, `PA1 = 0`); requests `> 1.20 A` enable Bank 2 (`cal[4..6]`, `PA1 = 1`).
- **CV Loop (`PA2 = 1`):** Always enables both banks (`PA1 = 1`) and selects 2-wire (`cal[7..9]`) or 4-wire (`cal[10..12]`) curves. Before toggling `PA2` between CC and CV analog loops, firmware forces `DAC_D12RD = 0x0FFF0000` for transient safety ([app/el15_main.c](../app/el15_main.c#L357-L361)).

### 3.3 `200 ms` Closed-Loop Vernier Trim & Anti-Windup
While load regulation is active, `vActiveLoadRegulateTick()` trims `DAC_OUT2` every `200 ms` ([app/el15_main.c](../app/el15_main.c#L371-L413), [core/el15_cal.c](../core/el15_cal.c#L262-L289)):
- **Open-terminal anti-windup guard:** Trims only when `V >= 0.05 V` (CC/CR/CP/BATT) or `I >= 5 mA` (CV) so an unloaded input never winds the vernier into saturation.
- **Deadband & step:** Large error (`|e| > 3 mA` CC or `> 4 mV` CV) applies a full vernier step immediately; fine error (`0.3..3 mA` CC or `0.5..4 mV` CV) integrates for 4 consecutive cycles (`800 ms`) and applies `0.6 × e`.
- **Rail re-centering:** If the vernier approaches its limits (`< 300` or `> 3900`), both `DAC_OUT1` and `DAC_OUT2` are re-centered cleanly around `2000`.

### 3.4 Safety Interlocks
- **Reverse Polarity (`PB9`):** Floating hardware sense pin reads `0` at `0 V` and `1` when forward DUT voltage `>= 1 V` is present. Any condition with `V > 1.0 V && PB9 == 0` trips latched `EL15_FLT_REV` and snaps `DAC_D12RD = 0x0FFF0000` ([app/el15_main.c](../app/el15_main.c#L2192-L2196)).
- **Latched Protection Limits:** `OVP`, `OCP`, `OPP`, `OTP` (`PA6` NTC `10 kΩ, B = 3950`), and optional `UVP` execute in the `200 Hz` control loop and immediately call `vHwGateOff()`.
- **Auxiliary Power PWM (`PB3`, `TMR2_CH2`, `100 Hz`):** Scales proportionally with dissipated power (`15 + (P / 150) * 100 %`, clamped `0..100 %`), forced to `0 %` when load is OFF ([app/el15_main.c](../app/el15_main.c#L415-L421)).

---

## 4. Bench Verification Methodology & Test Equipment

All live measurements below were recorded on a single **Alientek EL15 (HW 2.0, `LTD2220` + `JD9853`)** running `ate-alien-el15-open` (`v0.1.8` through `v0.1.10`) using its untouched factory calibration sectors (`501`, `502`, `511`).

| Role | Instrument Class | Notes |
| --- | --- | --- |
| **Voltage Reference** | 6.5-digit bench DMM (`Keysight 34465A`) | Connected directly across supply output terminals in parallel with EL15 input |
| **DC Power Source** | Programmable bench DC power supply (`EA-PS 2342-06B`, CH1, `0–42 V / 0–6 A / 100 W`) | Used for `5–40 V` metrology, `DCR` pulse check, and `93 W` sustained soak |
| **USB-C Power Meter** | Inline USB power meter (`ATORCH T3`) | Used for idle power baseline and cooling-fan PWM current step verification |
| **Control Interface** | Single USB-C cable (USB-CDC SCPI) + BLE (`FFF0`) | Verified simultaneously with `SYST:ERR?` = `0,"No error"` |

> [!NOTE]
> During early bring-up, a separate portable bench PSU (`ATK-DP100`) exhibited a `-19 %` current readback offset when cross-checked against both a calibrated USB-PD source and the `EA-PS 2342-06B`. All metrology figures below were therefore verified against the **Keysight 34465A** and **`EA-PS 2342-06B`**.

---

## 5. Live Bench Verification Results (HW 2.0 Silicon)

### 5.1 Passive Voltmeter Linearity (`5–40 V` @ `1200 SPS` Default vs Keysight 34465A)
Measured with `v0.1.10` (`1200 SPS`, `2` adaptive MUX-settle discards, 2-wire sense, Load OFF):

| Nominal Input | EL15 Error vs Keysight 34465A | Relative Error | Idle Leakage Current |
| --- | --- | --- | --- |
| `5.00 V` | `-2.05 mV` (`-2.62 mV` @ `40 SPS`) | `-0.041 %` | `0.0000 A` |
| `12.00 V` | `-1.94 mV` | `-0.016 %` | `0.0000 A` |
| `30.00 V` | `-12.80 mV` | `-0.043 %` | `0.0000 A` |
| `40.00 V` | `-11.91 mV` | `-0.030 %` | `0.0000 A` |

### 5.2 Sampling Rate Accuracy Cross-Check (`30.00 V` Across `40..2000 SPS`)
Verified at `30.00 V` against the Keysight 34465A before and after adding `u8AdcSettleForRate()` (`v0.1.10`):

| `SENSe:SAMPling:RATE` | Discards | Error vs Keysight 34465A (`v0.1.10`) | Spread vs `40 SPS` Baseline |
| --- | --- | --- | --- |
| `40 SPS` | `0` | `-12.35 mV` | `0.00 mV` (baseline) |
| `660 SPS` | `1` | `-12.09 mV` | `+0.26 mV` |
| `1200 SPS` (default) | `2` | `-12.80 mV` | `-0.45 mV` |
| `2000 SPS` | `3` | `-12.13 mV` | `+0.22 mV` |

Result: Adaptive settling discard eliminated the `-7.5..-8.7 mV` high-speed MUX droop, holding `2000 SPS` within `0.22 mV` of `40 SPS` at `12.5×` the settled scan rate.

### 5.3 Active Load Modes (`CC`, `CR`, `CP`, `CV`, `DCR`)

| Mode | Test Condition | EL15 Regulated Readback | Verification Summary |
| --- | --- | --- | --- |
| **CC (Single-Bank)** | `0.10 – 1.20 A` (`PA1 = 0`) | Matches target within `<= 0.5 mA` | Smooth vernier convergence, `0,"No error"` |
| **CC (Dual-Bank)** | `1.50 – 3.90 A` (`PA1 = 1`, `> 1.20 A`) | `1.80001 A` @ `10 V`; `3.9000 A` @ `24 V` | Seamless `PA1` handover, `<= 1.0 mA` (`0.025 %`) vs `EA-PS 2342-06B` |
| **CR** | `20.0 Ω` target | `20.026 Ω` (`+0.13 %`) | Stable across voltage steps |
| **CP** | `5.00 W` target | `4.993 W` (`-0.14 %`) | Accurate `I = P / V` tracking |
| **CV** | `6.00 V` & `8.00 V` targets | `8.0046 V` (`+0.058 %`) | `PA2 = 1` loop switch with `0x0FFF0000` pre-blanking |
| **DCR (2-Step Pulse)** | `260 ms @ I1` + `260 ms @ I2` | `43.38 mΩ` | `+0.93 mΩ` vs `42.45 mΩ` steady-state 34465A reference; auto-OFF `INP? = 0` |

### 5.4 Sustained `93 W` Dual-Bank Thermal & Cooling Fan Soak
Stepped on `EA-PS 2342-06B CH1` at `24.0 V`: `1.0 A → 2.0 A → 3.0 A → 3.90 A` (`~93.6 W`):
- **Current regulation:** `3.9000 A` (`<= 1.0 mA` / `0.025 %` delta vs PSU readback).
- **Thermal telemetry (`PA6` NTC):** Heatsink rose cleanly from `33.3 °C` to `58.3 °C`.
- **Automatic cooling fan (`PA9`, `TMR1_CH2`, `4.0 kHz`):** Stepped smoothly `0 → 1 → 2 → 3` with zero oscillation and returned to `0` after cooldown.
- **USB-C fan current envelope (measured separately on `ATORCH T3`):** `0 %` fan = `157.1 mA` (`0.827 W`) → `100 %` fan = `266.3 mA` (`1.390 W`).
- **Error queue:** `0,"No error"` throughout the entire soak.

### 5.5 Hardware Protection Trips & Peripherals Verified Live

| Safety / Peripheral Check | Trigger Condition | Verified Hardware Response |
| --- | --- | --- |
| **OVP** | `VOLT:PROT 4.0` with `> 4 V` input | Latched `EL15_FLT_OVP`, `DAC_D12RD = 0x0FFF0000`, `INP? = 0` |
| **OCP** | `CURR:PROT 0.40` | Latched `EL15_FLT_OCP`, `DAC_D12RD = 0x0FFF0000`, `INP? = 0` |
| **OPP** | `POW:PROT 4.0` | Latched `EL15_FLT_OPP`, `DAC_D12RD = 0x0FFF0000`, `INP? = 0` |
| **UVP** | `VOLT:OFF 4.0` with `< 4 V` input | Latched `EL15_FLT_UVP`, `DAC_D12RD = 0x0FFF0000`, `INP? = 0` |
| **Polarity Sense (`PB9`)** | `0 V` vs `+3.0 V` forward input | `PB9` transitions `0 → 1`; `V > 1.0 V && PB9 == 0` latches `EL15_FLT_REV` |
| **Piezo Buzzer (`PA10`)** | `4.0 kHz` `TMR1_CH3` (`DIV=599, PR=99`) | Audible `20 ms` key click, `120 ms` DCR completion beep, `200 ms` fault alarm |
| **Hands-Free SCPI OTA** | `tools/el15_ota.py build/el15_open.bin` | Stages in LittleFS, verifies CRC32 + vector table, commits from SRAM without touching `0x08000000..0x08000FFF` or `0x080AF000..0x080FFFFF` |

### 5.6 Cross-Unit Verification on Second HW 2.0 Board (`ST7789V` `0x858552`, `v0.1.16`)
To verify that the open firmware generalizes cleanly across individual production units and both LCD controllers, a second unmodified stock EL15 (HW 2.0, `LTD2220` ADC, **`ST7789V` `0x858552`** LCD) was backed up via Stage 0 double-read SHA-256 and converted to `v0.1.16` with its untouched factory calibration sectors (`501`/`502`/`511`, whose raw shunt zero-offset differed by `~35,000` ADC counts from Unit #1):

- **LCD Auto-Detect & LittleFS Safety:** `ST7789V` (`0x858552`) initialized cleanly on first boot with accurate RGB565 colors and orientation; `0x08062000..0x080ADFFF` (`304 KiB` LittleFS partition) confirmed `0` non-`0xFF` bytes prior to formatting.
- **Sampling-Rate Consistency (`30.00 V`, `40..2000 SPS`):** `30.00231 V` (`40 SPS`), `30.00268 V` (`660 SPS`), `30.00212 V` (`1200 SPS`), `30.00160 V` (`2000 SPS`) — total spread **`0.71 mV` (`0.0024 %`)** across all rates, `0.00000 A` idle leakage.
- **Active `CC` Single- & Dual-Bank Accuracy (`12.00 V` vs `EA-PS 2342-06B`):**
  - `0.250 A` → `0.24974 A` (`+1.74 mA` vs PSU)
  - `0.500 A` → `0.49987 A` (`+0.87 mA` vs PSU)
  - `1.000 A` → `0.99987 A` (`+1.87 mA` vs PSU)
  - `1.200 A` → `1.20003 A` (`+1.03 mA` vs PSU, single-bank ceiling)
  - `1.500 A` → `1.49954 A` (`+0.54 mA` / `+0.036 %`, dual-bank handover)
  - `2.000 A` → `1.99913 A` (`+0.13 mA` / `+0.007 %`, dual-bank)
  - `3.000 A` → `2.99962 A` (`+2.62 mA` / `+0.087 %`, dual-bank)
- **Active Modes (`12.00 V`):** `CR 20.0 Ω` → `20.016 Ω` (`+0.082 %`); `CP 10.0 W` → `9.9992 W` (`-0.008 %`); `CV 8.00 V` → `7.99896 V` (`-1.04 mV`); 2-step `DCR` pulse → `34.51 mΩ` with immediate auto-OFF (`INP? = 0`); `SYST:ERR?` = `0,"No error"`.

### 5.7 Attended Live Loaded Verification (`v0.3.0`): 2W vs 4W Matrix, `TRANsient:*`, `LIST:*`, `SOURce:TIMer`, `TRACe:*` & Session Logging
Verified on HW 2.0 (`JD9853` `0x985300`) powered by `EA-PS 2342-06B CH1` with physical `4W` XT30 Kelvin sense connected to the PSU output terminals (`0` SCPI errors throughout):

#### 2W (`VOLT:SENS INT`) vs 4W (`VOLT:SENS EXT`) Accuracy Matrix

| `V_set` | `I_set` | `V_psu` (V) | `I_psu` (A) | `V_2W` (`ΔV` vs PSU) | `V_4W` (`ΔV` vs PSU) | `V_4W - V_2W` | `I_el15` (`ΔI` vs PSU) |
|---:|---:|---:|---:|---:|---:|---:|---:|
| `5.0` | `0.00` | `5.001` | `0.000` | `5.0443` (`+43.3 mV`) | `4.9958` (`-5.2 mV`) | `-48.5 mV` | `0.0000` (`+0.0 mA`) |
| `5.0` | `0.50` | `5.002` | `0.497` | `5.0430` (`+41.0 mV`) | `4.9933` (`-8.7 mV`) | `-49.7 mV` | `0.4988` (`+1.8 mA`) |
| `5.0` | `1.50` | `5.004` | `1.495` | `5.0392` (`+35.2 mV`) | `4.9895` (`-14.5 mV`) | `-49.7 mV` | `1.4975` (`+2.5 mA`) |
| `5.0` | `3.00` | `5.002` | `2.993` | `5.0304` (`+28.4 mV`) | `4.9795` (`-22.5 mV`) | `-50.9 mV` | `2.9981` (`+5.1 mA`) |
| `12.0` | `0.00` | `11.995` | `0.000` | `12.1195` (`+124.5 mV`) | `12.0021` (`+7.1 mV`) | `-117.4 mV` | `0.0000` (`+0.0 mA`) |
| `12.0` | `0.50` | `11.998` | `0.498` | `12.1233` (`+125.3 mV`) | `12.0021` (`+4.1 mV`) | `-121.2 mV` | `0.4987` (`+0.7 mA`) |
| `12.0` | `1.50` | `11.998` | `1.496` | `12.1169` (`+118.9 mV`) | `11.9984` (`+0.4 mV`) | `-118.6 mV` | `1.4975` (`+1.5 mA`) |
| `12.0` | `3.00` | `11.998` | `2.994` | `12.1094` (`+111.4 mV`) | `11.9896` (`-8.4 mV`) | `-119.8 mV` | `2.9983` (`+4.2 mA`) |
| `24.0` | `0.00` | `23.988` | `0.000` | `24.2375` (`+249.5 mV`) | `24.0000` (`+12.0 mV`) | `-237.5 mV` | `0.0000` (`+0.0 mA`) |
| `24.0` | `0.50` | `23.991` | `0.499` | `24.2413` (`+250.3 mV`) | `24.0013` (`+10.3 mV`) | `-240.0 mV` | `0.4987` (`-0.3 mA`) |
| `24.0` | `1.50` | `23.994` | `1.496` | `24.2388` (`+244.8 mV`) | `23.9975` (`+3.5 mV`) | `-241.3 mV` | `1.4974` (`+1.4 mA`) |
| `24.0` | `3.00` | `23.993` | `2.994` | `24.2299` (`+236.9 mV`) | `23.9900` (`-3.0 mV`) | `-239.9 mV` | `2.9987` (`+4.7 mA`) |

- **XT30 Hardware Divider Behavior:** Physically inserting the `XT30` 4-wire sense plug shifts the front-end divider ratio by `-1.0%` relative to the open-XT30 `2W` path. Selecting `VOLT:SENS EXT` applies OEM Sector `501` Key `3` (`sV4Wire`), tracking `V_psu` to **`+0.4 mV` (`+0.003%`) at `12 V / 1.5 A`** and **`-3.0 mV` (`-0.013%`) at `24 V / 3.0 A`**; leaving `VOLT:SENS INT` selected while the XT30 plug is inserted reads `+1.0%` high.
- **Live Loaded `TRANsient:*` + `TRACe:*` (`12.00 V / 5.5 A`):** `CONT` `10 Hz` (`0.5 ↔ 2.5 A`, cross-bank `PA1` locked) captured `96` samples @ `200 Hz` via `TRAC:DATA? 1` (`I_min = 0.4991 A`, `I_max = 2.4980 A`); `100 Hz` (`I_psu = 1.487 A`) and `500 Hz` (`I_psu = 1.505 A`) matched the `1.50 A` 50% duty average; `PULS 50 ms` (`A → B → A`) and `TOGG` (`0.4979 A → 1.9990 A → 0.4980 A`) plus instant hard-OFF (`DAC_D12RD = 0x0FFF0000`) passed with zero faults.
- **Live Loaded 4-Mode `LIST:*` + `SOURce:TIMer` + Session Log Flush (`12.00 V / 4.0 A`):** Executed `CC 0.5 A` (`0.4990 A`) → `CV 11.5 V` (`11.498 V @ 4.006 A`, `PA2` hard-OFF handover) → `CR 20 Ω` (`20.03 Ω @ 0.5992 A`) → `CP 12 W` (`11.997 W @ 0.9996 A`) with clean finite auto-stop (`0x0FFF0000`), RAM-buffered LittleFS summary flush (`0x0A` flags), and `48`-bucket `TRAC:DATA? 2` capture; `TIM 3 s @ 1.0 A` (`0.9996 A`) counted down `2.88 → 0.00 s` with clean auto-stop and session log flush.

---

## 6. Pending Hardware Verification Scope
The following items are not yet verified on physical hardware (**unverified**):
1. **Full `150 W` Thermal Soak:** Verified to `93.6 W` (`EA-PS 2342-06B CH1` `100 W` channel limit); `150 W` continuous soak requires a `> 150 W` bench supply.
2. **HW 1.x (`SC1641` / AD7793-compatible ADC) Silicon:** Auto-detection and `SC1641` register programming ([core/el15_adc_drv.c](../core/el15_adc_drv.c#L92-L118)) are verified against `v1_seg1.bin` disassembly and host unit tests (`tests/host/test_el15.c`), but have not yet been run on physical HW 1.x hardware.
