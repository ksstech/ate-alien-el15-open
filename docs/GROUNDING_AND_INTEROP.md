# Alientek EL15 — Grounding Architecture, Interoperability & Reverse-Polarity Noise Analysis

Detailed hardware and firmware investigation verified on `Alientek EL15` (`HW 2.0`, `SN 319000584447`, OpenFW `0.4.0`), `Alientek DP100` (`HW 1.4`, `SN 05274005`, OpenFW `0.2.0`), and `Keysight 34465A` (`S/N MY64017316`, `k34465a.maree.us:5025`) on 2027-01-01.

---

## 1. EL15 Hardware & Sensing Characteristics

1. **Non-Isolated USB-C Ground (`LOAD− == USB-C GND`):**
   - Unlike full-size isolated bench electronic loads (such as Keysight EL30000 or Rigol DL3021), the EL15 has **no galvanic isolation** between its `USB-C` port (power + USB-CDC SCPI) and its high-power `LOAD−` banana terminal.
   - `LOAD−` is tied directly to `USB-C GND`. While this does **not** corrupt EL15's own internal current measurement (verified live: `0.9994 A` accurate even on a shared USB dock), it creates a direct DC ground path from the device under test's negative terminal back to the USB host.
2. **Wideband 24-Bit Sampling While `INP OFF` (`1200/2000 SPS`):**
   - With `INP OFF` (`DAC = 0x0FFF0000`), the load MOSFET is open (high impedance) while the `LTD2220` 24-bit ADC continues sampling at `1200 SPS` (`0.83 ms` aperture, without `1 PLC` line-cycle integration).
   - High-frequency switching ripple (`123–173 kHz`, `16–34 mV RMS`) from the USB-C 5 V supply powering EL15 can couple across open `4 mm` test leads and appear as fluctuating `0.0xx V` digits on the display while unloaded.
3. **Un-Debounced Single-Sample `EL15_FLT_REV` Check ([core/el15_safety.c](../core/el15_safety.c)):**
   - In `u16El15SafetyCheck()`, reverse-polarity protection (`EL15_FLT_REV`, `Mask 0x0400`, `"PROTECTION TRIPPED - LOAD OFF / REVERSE POLARITY"`) currently latches on a **single `5 ms` (`200 Hz`) sample** below `-0.20 V`:
     ```c
     if (fVolt_V < -0.2f) {
         u16Flt |= EL15_FLT_REV;
     }
     ```
   - While `INP OFF`, any single-sample AC common-mode negative spike `< -0.20 V` on high-impedance leads immediately latches `0x0400` and blocks load operation until cleared.

---

## 2. Interoperability Hazards With Pocket / Non-Isolated Power Supplies

### Hazard A — Sinking From Low-Side-Shunt Pocket PSUs (Case Study: `Alientek DP100`)
Pocket USB-C buck supplies (including Alientek DP100, FNIRSI DPS-150, and Miniware MDP-P906) measure current through a **low-side shunt between `OUT−` and `USB GND`**.

> **CAUTION:** If EL15 `USB-C` shares **any** DC ground with a low-side-shunt PSU — including plugging both into the same USB dock, the same PC, or two ports of the **same** multi-port GaN charger (whose output grounds are internally tied) — EL15's `LOAD− == USB-C GND` connection **short-circuits the PSU's low-side shunt**:

```text
  PSU OUT+ ─────────── 4mm red ───────────► EL15 LOAD+
                                                │
  PSU OUT− ◄── 4mm blk (~55% I) ─────────── EL15 LOAD−
     │                                          │ (internal tie)
  [PSU R_shunt]                            EL15 USB-C GND
     │                                          │
  PSU USB GND ◄═══ Shared Dock / Charger GND (~45% I bypass!) ═══╝
```

**Live Proof (`EL15 COM30` + `DP100 COM23` + `34465A`, all 3 USBs on the same dock):**
- At `0.500 A` CC (`EL15 = 0.4988 A`): DP100 measured only `0.277 A` (**`44.5%`** bypassed through EL15's USB-C ground).
- At `1.000 A` CC (`EL15 = 0.9994 A`): DP100 measured only `0.546 A` (**`45.4%`** bypassed through EL15's USB-C ground).
- **EL15's own current reading remained accurate (`0.4988 A` / `0.9994 A`)**, but the upstream PSU's current display, CC limit, and OCP protection were severely degraded by the ground loop.

### Hazard B — Bridging Two Separate Class-II AC USB Hosts (`REVERSE POLARITY 0x0400`)
If EL15 is plugged into an AC-powered USB host (such as a Raspberry Pi 5 `vh-rp5`) while the connected PSU is on a separate AC host/brick (even with **two** inline 480 Mbps USB isolators), Class-II EMI Y-capacitors (`~1–2 nF`) couple AC common-mode current across the isolators' `15–50 pF` barrier capacitance onto the open `4 mm` terminals:

**Verified `Keysight 34465A` Measurements + EL15 Event Log (`DATA:LOG:EVEN?` on `COM30`):**

| Setup (`INP OFF`, `4 mm` leads connected to DP100) | `34465A` `DCV (1 PLC)` | `34465A` `0.02 PLC` p-p | `34465A` `ACV` RMS | `34465A` `FREQ` | EL15 Behavior |
|---|---:|---:|---:|---:|---|
| EL15 on `vh-rp5` (AC) + DP100 USB-A (WS + isol) | `+0.1929 V` | `484.1 mV` (`-0.002..+0.482 V`) | `188.6 mV` | `367–451 Hz` | Intermittent `0x0400` `REVERSE POLARITY` trips (`EVEN[20,23,24,25]` logged) |
| EL15 on `vh-rp5` (AC, no isol) + DP100 unpowered | `+0.0001 V` | `77.2 mV` (`-0.049..+0.028 V`) | `33.9 mV` | `123.3 kHz` | `0.0xx V` ripple on screen; no `REV` trip |
| EL15 on RPi5 USB (no hub PSU) + DP100 unpowered | `+0.0001 V` | `68.9 mV` (`-0.044..+0.025 V`) | `31.1 mV` | `126.5 kHz` | `0.0xx V` ripple on screen; no `REV` trip |
| **EL15 on Ifory battery pack** + DP100 unpowered | `+0.0002 V` | `33.9 mV` (`-0.019..+0.015 V`) | `16.5 mV` | `171.5 kHz` | Half ripple; tracks battery pack 5 V boost |
| **EL15 on Ifory battery pack** + DP100 USB-A (WS + isol) | **`-0.0158 V`** | **`108.8 mV`** (`-0.077..+0.032 V`) | **`39.3 mV`** | `2.1–2.5 kHz` | **Zero AC loop; zero DC shunt bypass; no `REV` trip** |
| EL15 + DP100 on same dock (`AP250-C2`, DP100 `5.34 V`) | `-0.0361 V` | `193.6 mV` (`-0.126..+0.067 V`) | `90.7 mV` | — | `0.000..0.059 V`, `QUES=0` — **but shorts DP100 shunt (`-45%`)** |

---

## 3. Recommended Bench Wiring for EL15

1. **With Isolated Bench PSUs (e.g. `Siglent SPD1305X`, `EEZ BB3`, `EA-PS 2342-06B`, `Rigol DP832`):**
   - EL15 can use wired `USB-C` directly to the workstation or `vh-rp5` with zero ground-loop risk, because the PSU output is galvanically isolated from earth and USB/LAN.
2. **With Non-Isolated / Low-Side-Shunt Pocket PSUs (e.g. `Alientek DP100`, `FNIRSI DPS-150`, `Miniware MDP-P906`):**
   - **Best (Zero DC loop + Zero AC common-mode loop):** Power EL15 from a **USB-C battery pack** and control EL15 over **Bluetooth (`BLE FFF0` / SPP)** with no USB cable attached.
   - **If wired USB is required on EL15:** Galvanically isolate **both** the PSU's data port (USB isolator) **and** its power input (separate battery PD pack or isolated bench DC supply — never another port of the same multi-port GaN charger).
3. **Always Use 4-Wire Kelvin Sense (`VOLT:SENS EXT`) for Accurate Voltage Under Load:**
   - Standard `4 mm` banana leads add `~40 mΩ` (`+80 mV` drop at `2.0 A`). Connect EL15's `XT30` `S+/S−` sense leads directly to the PSU output posts and enable `VOLT:SENS EXT` for `< 2 mV` agreement with a `34465A` DMM.

---

## 4. Planned EL15 Firmware Follow-Up

- **Debounce `EL15_FLT_REV` while `INP OFF` (`core/el15_safety.c`):** Tracked in [docs/TODO.md](TODO.md) — require sustained `< -0.50 V` for `>= 25 ms` (5 consecutive `200 Hz` ticks) while `INP OFF`, while keeping immediate single-tick trip for `< -1.0 V` or whenever `bLoadOn == true`. This prevents intermittent false `REVERSE POLARITY` trips from microamp AC common-mode spikes without compromising P1 reverse-polarity protection.
