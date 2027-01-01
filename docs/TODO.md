# Roadmap & Open Backlog — Alientek EL15 Open Firmware

For detailed release history and verified benchmarks (`v0.1.0` through `v0.4.0`), see [CHANGELOG.md](../CHANGELOG.md).

---

## Open Hardware Verification Gates

- [ ] **Full `150 W` thermal soak test:** Verify continuous `150 W` dissipation and full fan step curve on a `> 150 W` bench supply (currently verified to `93.6 W` on a `100 W` supply channel).
- [ ] **Physical HW 1.x (`SC1641` ADC) silicon test:** Auto-detection and `SPI4` Mode 3 driver are verified against stock `v1_seg1.bin` disassembly and host unit tests, but require validation on a physical HW 1.x board.
- [ ] **Physical Windows 10/11 host test:** Verify `tools/el15_flash.py`, `tools/el15_backup.py`, `tools/el15_ota.py`, and `tools/el15_web_upload.py` on native Windows (`pyserial` + `hidapi`, currently CI-checked only).

---

## Planned Firmware & Tooling Backlog

- [ ] **Debounce `EL15_FLT_REV` while `INP OFF` (`core/el15_safety.c`):** Require sustained `fVolt_V < -0.50 V` for `>= 25 ms` (5 consecutive `200 Hz` ticks) while `INP OFF` (keeping immediate single-tick trip for `< -1.0 V` or whenever `bLoadOn == true`) to prevent intermittent false `0x0400` reverse-polarity trips from microamp AC common-mode spikes across open leads (see [docs/GROUNDING_AND_INTEROP.md](GROUNDING_AND_INTEROP.md)).

- [ ] **Shared Graphing Engine Integration (`ksstech/graphing`):** Vendor pinned `third_party/graphing/` to replace duplicated on-device history/plot math and `web/console.html` canvas plotting while maintaining `<= 0 B` net Flash regression and exact `200.0 Hz` control timing.
- [ ] **Optimise History/Plot Buffer Sizing (`core/el15_hist.h`, `ui/el15_ui.c`, `ui/el15_plot_ctrl.h`) *(owner: André)*:** EL15 was the first `ksstech/graphing` source device and its buffers are not yet optimised (review 2026-12-30, ATORCH T3 graphing audit):
  1. **Single foundation buffer:** Investigate one raw Tier-1 buffer at the highest usable sample rate as the shared foundation for display, `TRACe:DATA?` export, `TRACe:FREEze`, and WebBLE backfill, instead of separate export and display buffers. Current: T1 raw `200 Hz × 15 s × 2 ch × 4 B = 24,000 B` + T2 `10 Hz × 300 s × 2 ch × 6 B = 36,000 B` (`core/el15_hist.h:13-16`).
  2. **Export vs display:** T2 holds `3,000` buckets for `300 s`, but the `280`-column plot needs `280` buckets (`1.07 s`/column), i.e. `10.7×` more than the display needs. Decide if `TRACe:DATA? 2` at `10 Hz` is a hard export requirement; if not, size T2 from plot width and window ladder.
  3. **Highest sample rate:** The ADC runs at `1200/2000 SPS` (multiplexed), but history is fed at `200 Hz`. Verify the per-channel V/I rate and decide the T1 rate.
  4. **Default plot columns mismatch:** `el15PLOT_DEFAULT_COLS = 300U` (`ui/el15_plot_ctrl.h:15`) but `PLOT_W = 280` (`ui/el15_ui.c:795`).
  5. **Freeze cost:** Measure the `TRACe:FREEze` copy size and evaluate freezing the rendered column cache instead of a full ring copy.
- [ ] **Refresh Live Hardware Screenshot Gallery (`docs/screenshots/`):** Capture updated `v0.4.0` screenshots covering `TRAN`, `LIST` (with `OxP` badge & inline `STEP #` stepper), `MODE` scrollbar, `SYSTEM` `Auto Timer`, and inline `◀ ... ▶` steppers.
- [ ] **Dual-Region Flash Expansion (Trigger-Gated):** Move bulky read-only assets (help tables / fonts) into NZW Flash (`0x08020000..0x08061FFF`) only if Zero-Wait Flash headroom becomes exhausted (`2,052 B` free with `ATK_PROTO=1`, `3,848 B` free with `ATK_PROTO=0` in `v0.4.0`; see [GROUP_B_FEASIBILITY.md](GROUP_B_FEASIBILITY.md)).
- [ ] **Optional Signed OTA (`EL15_OTA_SIGN=1`):** Add compile-gated Ed25519 signature verification over OTA image headers and payloads for environments requiring cryptographic update signing.
- [ ] **Dedicated `TRAN/LIST` SCPI Help Topic:** Evaluate splitting `TRAN`/`LIST` into its own topic in the `3 × 3` on-device SCPI Help matrix if two existing topics (`DISPLAY` + `SYSTEM`) are consolidated.

---

## Completed Major Milestones (Through `v0.4.0`)

- [x] **Stage 0 Backup & DFU Tooling:** Cross-platform `.atk` tool, USB-HID DFU flasher, and `3.5 KiB` read-only USB-CDC Flash dumper (`1,024 KiB` double-read SHA-256 verified on two HW 2.0 units).
- [x] **Core Bring-Up & Metrology:** `240 MHz` AT32F403A BSP, USB-CDC + BLE/SPP SCPI-99 engine, optional `atk-xtool` auto-demux, read-only OEM Sector `501`/`502`/`511` calibration & ID, adaptive `1200/2000 SPS` MUX-settling discard, `2W`/`4W` Kelvin sense, composite ~16-bit DAC (`CC/CV/CR/CP/BATT/DCR`), latched protections, NTC/fan/buzzer, and `93 W` thermal soak.
- [x] **Persistent Storage, OTA & Automation:** `304 KiB` zero-heap LittleFS (`settings`, `8` profiles, `TRAN`/`LIST` sequences, RAM-buffered session & fault logs, SRAM-commit USB-CDC OTA), `TRACe:*` waveform export, `TMR5` `10 µs` `TRANsient:*` pulse mode, `1..16`-step mixed `LIST:*` sequences, `0..86400 s` `Auto Timer`, and `SYST:POW:ECO` idle sleep + fan soft-start.
- [x] **On-Device UI & WebBLE Console:** 18-screen direct-XMC strip-sliced phase-locked `200 Hz` UI (auto-detecting `JD9853` and `ST7789V`), lossless BPE Context & SCPI Help, and zero-install WebBLE / Web Serial / LittleFS-hosted console (`https://ksstech.github.io/ate-alien-el15-open/`).
