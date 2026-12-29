# Contributing to `ate-alien-el15-open`

Thank you for contributing to the open-source firmware for the Alientek EL15 DC electronic load. Because this firmware directly controls a `60 V / 12 A / 150 W` power stage, all changes must follow the priorities and verification gates below.

---

## 1. Engineering Priorities (Strict Order)

1. **Safety** — Fail-safe default-OFF power stage (`DAC_D12RD = 0x0FFF0000`), independent latched protections (`OVP`/`OCP`/`OPP`/`OTP`/`UVP`/`PB9`), setpoint-vs-limit conflict guards, health-gated watchdog, and strict read-only preservation of stock DFU (`0x08000000`, `0x080C8000`) and factory calibration (`0x080AF000..0x080FFFFF`).
2. **Reliability & Consistency** — Zero dynamic memory allocation (`0 B` heap), lock-free SPSC transport rings with exact overrun framing, CRC32-verified LittleFS persistence, and consistent front-panel / SCPI interaction patterns.
3. **Performance** — Full `240 MHz` Cortex-M4F utilization, hardware FP32 (`fpv4-sp-d16`), phase-locked `200 Hz` control/sampling, and non-blocking strip-sliced LCD rendering.
4. **Efficiency** — Static, accurately sized SRAM and Zero-Wait Flash (`<= 124 KiB` slot), `0 B` soft-FP64 (`double` avoided in firmware hot paths), minimal `libgcc.a` footprint, and zero RWX ELF `LOAD` segments.
5. **Documentation Sync** — Keep `docs/` and `CHANGELOG.md` accurate and synchronized with every code, SCPI, or UI change.

---

## 2. Coding & UI Standards

- **Language:** C11 bare-metal core (`app/`, `core/`, `proto/`, `ui/`, `bsp/`, `dumper/`, `sim/`).
- **Naming Convention:** Systems Hungarian prefixes (`vModFunc`, `xModFunc`, `bModFunc`, `u32Var`, `i32Var`, `fVar`, `pcStr`, `psStruct`) with explicit physical unit suffixes (`_mV`, `_mA`, `_uA`, `_mW`, `_mOhm`, `_Wh`, `_Ah`, `_degC`, `_ms`, `_us`, `_V`, `_A`, `_W`, `_Ohm`, `_Hz`, `_pct`, `_s`).
- **Comments:** Short, factual, and to the point.
- **On-Device UI Accessibility:** Maintain high foreground/background contrast, clear legibility at normal bench distance (no tiny sub-`10×16` fonts), and non-overlapping layouts across all `320×170` screens.
- **Privacy:** Never commit personal device labels, unit factory serial numbers, Bluetooth MAC addresses, or Flash dumps (`backup_el15/` and `core/credentials.h` are gitignored).

---

## 3. Required Verification Before Opening a PR

```bash
make clean
make test                  # ASan/UBSan host C tests + Stage 0 mock + Web E2E tests
make test EL15_PERF=1      # Verify optional DWT cycle telemetry build
make arm-all               # Verify zero-warning ARM Cortex-M4F build & ZW Flash budget
make arm-fw ATK_PROTO=0    # Verify SCPI-only build variant
```

- All GitHub Actions CI jobs (`ARM Firmware Build`, `Host Tests`, `SPDX & Markdown Link Check`, `Windows Tools Check`) must pass.
- Update [CHANGELOG.md](CHANGELOG.md) (Keep a Changelog format) and affected docs under `docs/`.
- Use short, factual commit messages.
