# SCPI Command Reference — Alientek EL15 Open Firmware

**Transports:**
- **USB-C CDC-ACM** (`1209:E115`, single cable for power + SCPI, channel `0`, `1,024 B` RX ring)
- **Bluetooth Dual-Mode** (`USART1` `PB6/PB7` @ `115200` 8N1, BLE service `0xFFF0`: `0xFFF1` notify + write-without-response, `0xFFF3` write-without-response [`0xFFF2` is read/notify only] + Classic SPP, channel `1`, `1,024 B` RX ring, auto-demuxed with compile-gated `atk-xtool` binary frames when `EL15_ENABLE_ATK_PROTO=1`)
- **Host Simulator** (`build/el15_sim`, SCPI-RAW TCP port `5025`)

**Line termination & limits:** `LF` (`\n`), `CR` (`\r`), or `CR LF` (`\r\n`) terminate a line (`\n` emitted on output); empty lines are ignored and backspace (`0x08`/`0x7F`) edits the line. Max `512` characters per line (`scpiLINE_MAX`; longer lines or RX ring overflow queue `-363`). Other control characters reject the line with `-102`. Multiple commands on one line are separated by `;` (outside quotes). Every query emits exactly one reply line (empty line + queued error on failure); exceptions that stream multi-line or unbounded output are `SYSTem:HELP:HEADers?`, `SYSTem:HELP:SYNTax?`, and `SYSTem:HELP:JSON?`. Each transport channel maintains its own `16`-entry error queue and IEEE 488.2 status registers.

**Engine:** `third_party/scpi` (`ksstech/scpi`, `MIT`), registered in [proto/el15_scpi.c](../../proto/el15_scpi.c) and [third_party/scpi/scpi_ieee.c](../../third_party/scpi/scpi_ieee.c).  
**On-device browser:** Open **`Hold ⚙ >= 1.0 s` → `◀/▶` (Page 2) → `OK`** or **`MENU → DIAG → SCPI HELP`** to browse all 9 categories on the `3 × 3` matrix.

---

## 1. IEEE 488.2 Mandatory & State Memory Commands (`ieee`)

| Command | Form | Response / Action | Errors |
|---|---|---|---|
| `*IDN?` | query | `ALIENTEK,EL15-OPEN,<factory_serial>,<version>-HW<rev>` | — |
| `*RST` | set | Forces Load OFF (P1), resets mode (`CC`), setpoints (`0 A / 60 V / 7500 Ω / 0 W`), volatile `TRAN`/`LIST`/`TIMer` working state, protection defaults, `Ah/Wh/elapsed`, re-locks `SYST:DIAG` (`0`), unlocks panel; preserves error queue, ESR, ESE, SRE, and saved NVS files (`/cfg/settings.bin`, `/cfg/profiles.bin`, `/cfg/seq.bin`) | — |
| `*CLS` | set | Clears channel error queue, ESR, OPER/QUES event registers, and latched safety faults (if physical fault cleared) | — |
| `*ESE <0..255>` / `?` | set / query | Standard Event Status Enable register | `-222` |
| `*ESR?` | query | Standard Event Status Register (read & clear) | — |
| `*OPC` / `*OPC?` | set / query | Sets ESR bit 0 / returns `1` when idle | — |
| `*SRE <0..255>` / `?` | set / query | Service Request Enable register (bit 6 ignored) | `-222` |
| `*STB?` | query | Status Byte (bit 2 EAV, bit 3 QUES, bit 5 ESB, bit 6 MSS, bit 7 OPER) | — |
| `*TST?` | query | Self-test (`0` = pass, `1` = fault latched) | — |
| `*WAI` | set | Wait until idle | — |
| `*SAV <0..9>` | set | Save volatile state snapshot with CRC32 to slot `0..9` | `-222` |
| `*RCL <0..9>` | set | Recall CRC32-verified snapshot from slot `0..9` | `-221`, `-222` |
| `*TRG` | set | Trigger `TRANsient` `PULSe` or `TOGGle` transition (alias `TRIGger[:IMMediate]`; requires Load ON + `TRAN` + `PULS`/`TOGG`) | `-221` |
| `MEMory:NSTates?` | query | Returns `10` (`*SAV/*RCL` slot count) | — |

---

## 1b. SCPI-99 Status & Help Kernel (`ieee`, `syst`, `syn`)

| Command | Form | Response / Action | Errors |
|---|---|---|---|
| `STATus:OPERation[:EVENt]?` | query | OPER event register (read & clear) | — |
| `STATus:OPERation:CONDition?` | query | OPER condition register (bit 12 = Load ON, bit 14 = BATT mode) | — |
| `STATus:OPERation:ENABle <0..65535>` / `?` | set / query | OPER enable register (bit 15 dropped) | `-222` |
| `STATus:QUEStionable[:EVENt]?` | query | QUES event register (read & clear) | — |
| `STATus:QUEStionable:CONDition?` | query | QUES condition register (latched `EL15_FLT_*` protection mask) | — |
| `STATus:QUEStionable:ENABle <0..65535>` / `?` | set / query | QUES enable register (bit 15 dropped) | `-222` |
| `STATus:PRESet` | set | Resets OPER and QUES enable registers to `0` | — |
| `SYSTem:HELP:TOPics?` | query | `9,"ieee:IEEE / *","load:LOAD/MODE","prot:PROTECT","meas:MEASURE","prof:PROFILES","disp:DISPLAY","syst:SYSTEM","log:LOG/SENS","syn:SYNTAX"` | — |
| `SYSTem:HELP? ["<topic>"[,<start_line>]]` | query | With no arg: returns `9`-topic index. With `"<topic>"` (ID or title, case-insensitive) and optional `<start_line >= 0>`: returns one PyVISA-safe line (`<= 245` chars) `<id>,<start>,<ret>,<total>[\|<line0>\|...]` with live `SYST:DIAG` filtering | `-224`, `-222` |
| `SYSTem:HELP:HEADers?` | query | Streams all registered command headers (comma-separated, one line) | — |
| `SYSTem:HELP:SYNTax? ["<filter>"]` | query | Streams exact syntax, parameter types, and help descriptions matching `<filter>` (full or short SCPI form) | — |
| `SYSTem:HELP:JSON?` | query | Streams complete SCPI command tables as JSON (`xScpiDumpJson()`) | — |

---

## 2. Load Control & Modes (`load`)

| Command | Parameter / Response | Action | Errors |
|---|---|---|---|
| `INPut[:STATe] <ON\|OFF\|1\|0>` / `?` | `0 \| 1` (`OUTPut[:STATe]` alias) | Enable/disable load input. Refused (`-221`) if any fault is latched or active setpoint exceeds `OVP`/`OCP`/`OPP` (`bEl15CtrlHasLimitConflict`) | `-221`, `-224` |
| `[SOURce:]FUNCtion <CURR\|VOLT\|RES\|POW>` / `?` | `CURR \| VOLT \| RES \| POW` | Select fixed load regulation mode | `-224` |
| `[SOURce:]FUNCtion:MODE <FIX\|BATT\|DCR\|TRAN\|LIST>` / `?` | `FIX \| BATT \| DCR \| TRAN \| LIST` | Select operating mode (Fixed, Battery discharge, DCR pulse, Transient dynamic pulse, Programmable sequence list) | `-224` |
| `[SOURce:]CURRent[:LEVel][:IMMediate][:AMPLitude]` | `0.0..12.0 A` (`MIN\|MAX\|DEF` = `0\|12\|0`) | Set/query CC target current | `-222` |
| `[SOURce:]VOLTage[:LEVel][:IMMediate][:AMPLitude]` | `0.1..60.0 V` (`MIN\|MAX\|DEF` = `0.1\|60\|60`) | Set/query CV target voltage (`60 V` = least-load default) | `-222` |
| `[SOURce:]RESistance[:LEVel][:IMMediate][:AMPLitude]` | `0.1..7500.0 Ω` (`MIN\|MAX\|DEF` = `0.1\|7500\|7500`) | Set/query CR target resistance | `-222` |
| `[SOURce:]POWer[:LEVel][:IMMediate][:AMPLitude]` | `0.0..150.0 W` (`MIN\|MAX\|DEF` = `0\|150\|0`) | Set/query CP target power | `-222` |
| `[SOURce:]BATTery:LEVel` | `0.0..12.0 A` (`MIN\|MAX\|DEF`) | Set/query battery constant discharge current | `-222` |
| `[SOURce:]BATTery:CUToff` | `0.1..60.0 V` (`MIN\|MAX\|DEF` = `0.1\|60\|3.0`) | Set/query battery auto-stop cutoff voltage | `-222` |
| `[SOURce:]DCR:I1` | `0.05..12.0 A` (`MIN\|MAX\|DEF` = `0.05\|12\|0.5`) | Set/query DCR low pulse step current `I1` | `-222` |
| `[SOURce:]DCR:I2` | `0.05..12.0 A` (`MIN\|MAX\|DEF` = `0.05\|12\|0.5`) | Set/query DCR high pulse step current `I2` | `-222` |
| `[SOURce:]TRANsient:MODE <CONT\|PULS\|TOGG>` / `?` | `CONT \| PULS \| TOGG` | Set/query dynamic transient mode (Continuous square wave, Triggered one-shot Pulse, Triggered Toggle; forces Load OFF on change; auto-persists to `/cfg/seq.bin` when Load OFF) | `-224` |
| `[SOURce:]TRANsient:ALEVel` | `0.0..12.0 A` (`MIN\|MAX\|DEF` = `0\|12\|0.1`) | Set/query transient base Level A current (both A and B precompute on the same current bank so `TMR5` ISR never switches `PA1` mid-pulse; auto-persists to `/cfg/seq.bin` when Load OFF) | `-222` |
| `[SOURce:]TRANsient:BLEVel` | `0.0..12.0 A` (`MIN\|MAX\|DEF` = `0\|12\|1.0`) | Set/query transient pulse Level B current (`INP ON` rejected `-221` if `A` or `B > OCP` or `A = B = 0`; auto-persists to `/cfg/seq.bin` when Load OFF) | `-222` |
| `[SOURce:]TRANsient:FREQuency` | `0.1..500.0 Hz` (`MIN\|MAX\|DEF` = `0.1\|500\|10`) | Set/query `CONT` transient repetition frequency (`10 µs` `TMR5` resolution; auto-persists to `/cfg/seq.bin` when Load OFF) | `-222` |
| `[SOURce:]TRANsient:DCYCle` | `1.0..99.0 %` (`MIN\|MAX\|DEF` = `1\|99\|50`) | Set/query `CONT` Level B duty cycle percentage (auto-persists to `/cfg/seq.bin` when Load OFF) | `-222` |
| `[SOURce:]TRANsient:PWIDth` | `0.001..10.0 s` (`MIN\|MAX\|DEF` = `0.001\|10\|0.05`) | Set/query `PULSe` Level B pulse width (`1 ms .. 10 s`; auto-persists to `/cfg/seq.bin` when Load OFF) | `-222` |
| `[SOURce:]TRANsient:STATe?` | `OFF \| A \| B` | Query active transient output level | — |
| `TRIGger[:IMMediate]` | — | Trigger `PULSe` or `TOGGle` transition (`*TRG` alias; rejected `-221` when Load OFF, faulted, non-`TRAN`, or `CONT`) | `-221` |
| `[SOURce:]TIMer[:LEVel]` | `0..86400 s` (`MIN\|MAX\|DEF` = `0\|86400\|0`) | Set/query volatile timed auto-stop duration (`0` = OFF; not persisted across reboot; works in `FIX`, `BATT`, `TRAN`, `LIST`; rejected `-221` while Load ON; forces Load OFF, wakes LCD, and flushes session log on expiry) | `-221`, `-222` |
| `[SOURce:]TIMer:REMaining?` | seconds (`0.00` when OFF) | Query remaining countdown time in seconds | — |
| `[SOURce:]LIST:COUNt` | `1..16` (def `2`) | Set/query number of active steps in programmable sequence (auto-persists to `/cfg/seq.bin` when Load OFF; rejected `-221` while `LIST` running) | `-221`, `-222` |
| `[SOURce:]LIST:STEP <n>,<func>,<lvl>,<dwell>` / `? <n>` | `n=1..16`, `CURR\|VOLT\|RES\|POW`, `dwell=0.05..86400 s` | Configure or query sequence step `n`; validates hardware bounds per `func`, pre-flights ALL active steps against `OVP`/`OCP`/`OPP` on `INP ON`, auto-persists to `/cfg/seq.bin` when Load OFF, rejected `-221` while `LIST` running | `-221`, `-222`, `-224` |
| `[SOURce:]LIST:REPeat` | `0..9999` (def `1`, `0` = infinite) | Set/query sequence repeat count (`>= 1` auto-stops, wakes LCD, and flushes session log on completion; auto-persists to `/cfg/seq.bin` when Load OFF; rejected `-221` while `LIST` running) | `-221`, `-222` |
| `[SOURce:]LIST:STATe?` | `<run 0\|1>,<step>,<cyc>,<rem_s>` | Query running state, 1-based active step, 1-based cycle count, and remaining step dwell (s) | — |

---

## 3. Protection Limits — P1 Safety (`prot`)

> Lowering `OVP`/`OCP`/`OPP` below a setpoint never silently rewrites the setpoint; instead, `INP ON` is blocked (`-221`) and the UI highlights the conflict (`SET > OVP!`, `>OCP!`, `>OPP!`).

| Command | Parameter / Response | Action | Errors |
|---|---|---|---|
| `[SOURce:]VOLTage:PROTection[:LEVel]` | `0.5..62.0 V` (def `62.0`) | Set/query OVP threshold (keep 5–20% above CV/DUT V) | `-222` |
| `[SOURce:]CURRent:PROTection[:LEVel]` | `0.1..12.5 A` (def `12.5`) | Set/query OCP threshold (keep 10–20% above CC/BATT/DCR I) | `-222` |
| `[SOURce:]POWer:PROTection[:LEVel]` | `0.5..153.0 W` (def `153.0`) | Set/query OPP threshold (guards 150 W MOSFET stage) | `-222` |
| `SYSTem:TEMPerature:PROTection[:LEVel]` | `50.0..90.0 °C` (def `85.0`) | Set/query heatsink NTC over-temperature trip | `-222` |
| `[SOURce:]VOLTage:OFF` | `0.0..60.0 V` (def `0.0` = OFF) | Set/query UVP under-voltage trip while Load ON | `-222` |
| `INPut:PROTection:CLEar` | — | Clear latched protection fault mask (once physical fault clears) | — |
| `INPut:PROTection:TRIPped?` | `0 \| 1` | Query if any protection fault is latched | — |
| `[SOURce:]VOLTage\|CURRent\|POWer:PROTection:TRIPped?` | `0 \| 1` | Query individual OVP / OCP / OPP trip bit | — |
| `SYSTem:TEMPerature:PROTection:TRIPped?` | `0 \| 1` | Query OTP trip bit | — |

---

## 4. Measurements (`meas`)

| Command | Units | Notes |
|---|---|---|
| `MEASure[:SCALar][:VOLTage][:DC]?` / `FETCh:...` | V | Factory-calibrated 24-bit ADC voltage (2W or 4W curve) |
| `MEASure[:SCALar]:CURRent[:DC]?` / `FETCh:...` | A | Factory-calibrated 24-bit ADC current |
| `MEASure[:SCALar]:POWer[:DC]?` / `FETCh:...` | W | Computed `V × I` |
| `MEASure[:SCALar]:RESistance[:DC]?` / `FETCh:...` | Ω | Computed `V / I` (`9.91E37` NAN when `I < 0.1 mA`) |
| `MEASure:AHOur?` / `FETCh:AHOur?` | Ah | Accumulated charge |
| `MEASure:WHOur?` / `FETCh:WHOur?` | Wh | Accumulated energy |
| `MEASure:ETIMe?` / `FETCh:ETIMe?` | s | Elapsed load-ON time |
| `MEASure:DCResistance?` / `FETCh:DCResistance?` | Ω | 2-step pulse DC internal resistance (`9.91E37` before measurement) |
| `SYSTem:MEASure[:SCALar]:TEMPerature[:THERmistor][:DC]?` | °C | Heatsink NTC (`PA6` `ADC2_IN6`, `B=3950`) |
| `SYSTem:FAN:SPEed?` | `0..5` | Thermal fan speed step |

---

## 5. Persistent Test Profiles (`prof`)

Stored atomically in LittleFS `/cfg/profiles.bin` (`8` CRC32-verified slots `P0..P7`).

| Command | Parameter / Response | Action | Errors |
|---|---|---|---|
| `PROFile:LIST?` | `0:"DEFAULT CC",1:"LI-ION 1S 1A",...` | List all valid saved profiles | `-221` |
| `PROFile:ACTive?` | `<slot>,"<name>"` | Query active / last-used profile | `-221` |
| `PROFile:LOAD <0..7>` | — | Force Load OFF (P1), apply profile parameters, update last-used slot | `-221`, `-222` |
| `PROFile:SAVe <0..7>[,"<name>"]` | `name` <= 15 chars | Save current settings & optional name to LittleFS slot `0..7` | `-221`, `-222` |
| `PROFile:DELete <1..7>` | — | Delete user slot `1..7` (slot `0` default protected) | `-221`, `-222` |

---

## 6. Display & Plot (`disp`)

| Command | Parameter / Response | Action | Errors |
|---|---|---|---|
| `DISPlay:BRIGhtness <1..10>` / `?` | `1..10` (def `7`) | Active backlight PWM (`lvl * 9 + 10` = `19..100%` on `PC9` `TMR3_CH4`) | `-222` |
| `DISPlay:DIM:LEVel <0..10>` / `?` | `0..10` (def `1`) | Dimmed backlight level (`0` = OFF) | `-222` |
| `DISPlay:SAVer:TIMe <0..7200>` / `?` | seconds (`0` = never) | Screen saver idle timeout before `SLEEP` (`0%` BL) | `-222` |
| `DISPlay:STATe?` | `ACTIVE\|DIM\|SLEEP,<duty%>` | Current display power state and PWM duty | — |
| `DISPlay:PLOT:WINDow <5\|15\|30\|60\|300>` / `?` | seconds | Non-clearing plot interval (switches T1 `200 Hz` / T2 `10 Hz` read window) | `-222` |

---

## 7. System, Bluetooth, Fan & OTA (`syst`, `syn`)

| Command | Parameter / Response | Action | Errors |
|---|---|---|---|
| `SYSTem:ERRor[:NEXT]?` / `COUNt?` | `0,"No error"` / `%d` | Pop next queued error / count on this transport channel | — |
| `SYSTem:VERSion?` | `1999.0` | SCPI-99 version | — |
| `SYSTem:REMote` / `SYSTem:RWLock` / `SYSTem:LOCal` | — | Lock / unlock front-panel keypad (`LCK` pill; local unlock: hold `⏻ >= 1 s`) | — |
| `SYSTem:BOOT:MODE <MAIN\|CC\|CV\|CR\|CP\|BATT\|DCR\|TRAN\|LIST>` / `?` | screen tag | Power-up screen (Load always boots OFF; persisted to LittleFS) | `-224` |
| `SYSTem:COMMunicate:BLE:ENABle <ON\|OFF\|1\|0>` / `?` | `0 \| 1` | Enable/disable Bluetooth radio (`AT+SBSW` / `AT+SSSW`; forces Load OFF first) | `-224` |
| `SYSTem:COMMunicate:BLE:NAME "<name>"` / `?` | `1..9` `[A-Za-z0-9_-]` | Set/query Bluetooth broadcast name (programs `AT+SBN`/`AT+SSN` + `AT+RESET` for immediate broadcast update & persists in LittleFS) | `-222` |
| `SYSTem:COMMunicate:BT:FAILsafe <ON\|OFF\|1\|0>` / `?` | `0 \| 1` (def `1`) | Force remote-started load OFF on USB/BT link drop (persisted to LittleFS) | `-224` |
| `SYSTem:LOCK:REQuest?` / `RELease` / `OWNer?` | `1\|0` / — / `NONE\|USB\|BT` | Single-channel exclusive control lease (blocks non-owner mutators, `*RST`, `*CLS`, and BT binary `atk-xtool` `0x03`/`0x04`/`0x05`/`0x06`/`0x09`; P1 emergency Load OFF always overrides) | `-221` |
| `SYSTem:FAN:PWM <-1\|0..100>` / `?` | `-1` = AUTO, `0..100%` | Manual fan PWM test override (**USB + `SYST:DIAG ON`**, un-overridable thermal floor at `OTP - 10 °C` / `NTC` / `OTP`) | `-221`, `-222` |
| `SYSTem:POWer:ECO <ON\|OFF\|1\|0>` / `?` | `0 \| 1` (def `1`) | Volatile idle power optimization: guarded `__WFI()` sleep while Load OFF and all I/O idle + progressive `PA9` fan soft-start ramp (`0→25%` kick-start, `+5%`/`50 ms`; P1 thermal floor forces `100%` immediately; reset to `1` on `*RST`) | `-224` |
| `SYSTem:DIAGnostic <ON\|OFF\|1\|0>` / `?` | `0 \| 1` | Volatile **USB-only** unlock for `SYST:OTA:*`, `SYST:WEB:BEG/DATA/FIN`, `SYST:DFU`, `SYST:FAN:PWM`, and `DIAG:*` (auto-relocks on `*RST`, boot, or `5 min` idle; aborts any staged `/web/app.tmp` on `OFF` or timeout) | `-221`, `-224` |
| `SYSTem:DFU` | — | Reboot to stock DFU (`2E3C:5745`); **USB + `SYST:DIAG ON`** (hold `⚙` button during reboot) | `-221` |
| `SYSTem:OTA:BEGin <size>,"<crc32>"` | `404..126976 B`, 8 hex chars | Begin staging `/ota/stage.bin` in LittleFS; **USB + `SYST:DIAG ON`** + Load OFF | `-221`, `-222` |
| `SYSTem:OTA:DATA "<hex>"` | uppercase/lowercase hex | Append staged OTA bytes (**USB only**) | `-221` |
| `SYSTem:OTA:POSition?` / `VERify?` / `STATus?` | bytes / `0\|1` / state | Query offset, validate CRC32 + Cortex-M4 vectors + `EL15` marker (`0x184`), query status (**USB only**) | `-221` |
| `SYSTem:OTA:COMMit` / `ABORt` | — | Commit verified image from SRAM `.ramfunc` (`0x08001000..0x0801FFFF`) & reboot / abort (**USB + `SYST:DIAG ON`**) | `-221` |
| `SYSTem:WEB:INFO?` | `<size>,<crc32_hex>,<fw_ver>` | O(1) metadata for LittleFS-hosted gzipped WebBLE console `/web/app.gz` (`0,00000000,<fw_ver>` if absent; USB & BLE, Load ON/OFF) | — |
| `SYSTem:WEB:READ? <off>,<len>` | uppercase hex (`len` `1..256 B`) | Read paged chunk from `/web/app.gz` (clamped at EOF, bounded `< scpiREPLY_MAX`; USB & BLE, Load ON/OFF; rejected `-221` while OTA staging active) | `-221`, `-222` |
| `SYSTem:WEB:BEGin <size>,"<crc32>"` | `0..65536 B`, 8 hex chars (`0,"0"` clears) | Begin staging `/web/app.tmp` (or remove `/web/app.gz` when `size=0, crc=0`); **USB-only (`-200` on BLE) + `SYST:DIAG ON` + Load OFF + OTA idle** | `-200`, `-221`, `-222` |
| `SYSTem:WEB:DATA "<hex>"` | `1..192 B` (`2..384` hex chars) | Append staged web bundle bytes to `/web/app.tmp`; **USB-only + `SYST:DIAG ON` + Load OFF + OTA idle** | `-200`, `-221`, `-222` |
| `SYSTem:WEB:FINish` | — | Verify full LittleFS read-back length + IEEE CRC32 of `/web/app.tmp` and atomically rename to `/web/app.gz`; **USB-only + `SYST:DIAG ON` + Load OFF + OTA idle** | `-200`, `-221` |
| `DIAGnostic:HW?` | `lcdId,adcType,keys,lastKey,adc2,ch0,ch1,pb8,ch2,pb9,dacDual` | Hardware bring-up telemetry (**USB only**) | `-221` |
| `DIAGnostic:CALibration?` | `adc_oem,dac_oem,uid_oem,adc_type` | OEM factory calibration source flags & detected ADC type (**USB only**) | `-221` |
| `DIAGnostic:KEY <0..8\|10..18>` | `0..8` short / `10..18` 1 s hold | Inject virtual front-panel key press (**USB + `SYST:DIAG ON`**) | `-221`, `-222` |
| `DIAGnostic:SCReen <0..17>` | `el15_screen_e` index | Jump directly to UI screen `0..17` (**USB + `SYST:DIAG ON`**) | `-221`, `-222` |
| `DIAGnostic:FAULt <0..65535>` | fault bitmask (`0` = clear injected) | Force Load OFF and inject simulated fault bits (`0` clears injected bits without clobbering active faults; **USB + `SYST:DIAG ON`**) | `-221`, `-222` |
| `DIAGnostic:PERF? [<0..5>]` | `<idx>,<name>,<cnt>,<min>,<max>,<sum_hex>[;...]` | Query Cortex-M4 `DWT->CYCCNT` cycle buckets (`0=ctrl_200hz`, `1=sess_tick`, `2=ui_frame`, `3=ui_topbar`, `4=scpi_exec`, `5=loop_iter`); **USB only**, compiled in only when `EL15_PERF=1` | `-221`, `-222` |
| `DIAGnostic:PERF:RESet` | — | Zero all `DWT->CYCCNT` performance buckets (**USB + `SYST:DIAG ON`**, compiled in only when `EL15_PERF=1`) | `-221` |

---

## 8. Sense & Persistent Logs (`log`)

| Command | Parameter / Response | Action | Errors |
|---|---|---|---|
| `[SOURce:]VOLTage:SENSe[:SOURce] <INT\|EXT>` / `?` | `INT \| EXT` | `INT` = 2-wire banana, `EXT` = 4-wire XT30 Kelvin | `-224` |
| `SENSe:SAMPling:RATE <40\|90\|180\|350\|660\|1200\|2000>` / `?` | SPS | Configure 24-bit ADC sample rate (default `1200`, auto MUX-settle discard) | `-222` |
| `DATA:LOG:COUNt?` | `<sess_rec>,<evt_rec>` | Query persisted LittleFS session (`24 B` CRC-8) and fault event (`8 B`) counts | `-221` |
| `DATA:LOG:EVENt? [<idx>]` | `<ms>,<code>,0x<mask>` / `EMPTY` | Read persisted fault/event record at `<idx>` (or latest when omitted) | `-221`, `-222` |
| `DATA:LOG:SESSion? [<idx>]` | `<ms>,<V>,<I>,<Ah>,<Wh>,<T>,0x<flg>` / `EMPTY` | Read persisted session telemetry record at `<idx>` (or latest when omitted). `<ms>` is relative to boot (no RTC). Samples buffer in static RAM while Load is ON (`0` Flash writes while Load ON; abrupt power loss during an active run discards unflushed RAM samples by P1 design) and flush in one batch when Load turns OFF. `<flg>` bits: `0x01` load ON, `0x02` 4W sense, `0x04` fault, `0x08` run-end summary | `-221`, `-222` |
| `DATA:LOG:CLEar` | — | Clear `/log/session.bin` and `/log/events.bin` (**P1 safety gate:** rejected with `-221` while Load is ON, [proto/el15_scpi.c](../../proto/el15_scpi.c#L916-L923)) | `-221` |
| `TRACe:FREEze <ON\|OFF\|1\|0>` / `?` | `0 \| 1` | Freeze a tear-free `60 KiB` snapshot of live `Tier 1` + `Tier 2` history into the shared freeze buffer (`0 B` extra SRAM) while live `200 Hz` capture continues. Rejected (`-221`) if front-panel `PLOT HOLD` owns the snapshot buffer or OTA commit is pending; front-panel `PLOT HOLD` is blocked while `TRAC:FREEze` is active; cleared on `*RST` | `-221`, `-224` |
| `TRACe:POINts? [<1\|2>]` | `<t1>,<t2>,200,10` or `<cnt>` | Query available oldest-first sample counts in the active trace source (frozen snapshot if `TRAC:FREEze ON`, else live ring). No arg returns `<t1_cnt>,<t2_cnt>,<t1_hz>,<t2_hz>`; `1` returns Tier 1 count (`0..3000`); `2` returns Tier 2 count (`0..3000`) | `-221`, `-222` |
| `TRACe:DATA? [<tier>[,<start>[,<count>]]]` | `<tier>,<start>,<ret>,<total>[\|<samples>]` | Paged oldest-first waveform/history export (`0` `%f`, bounded `< scpiREPLY_MAX`). Defaults: `tier=1`, `start=0`, `count=32` (T1 max `32`) or `16` (T2 max `16`). `start == total` returns `<tier>,<start>,0,<total>` (EOF); `start > total` or invalid `tier`/`count` returns `-222`. **T1 (`200 Hz`):** `<V>,<I>;...` (4 dec, V & A). **T2 (`10 Hz`):** `<Vmin>,<Vmax>,<Vavg>,<Imin>,<Imax>,<Iavg>;...` (3 dec, V & A) | `-221`, `-222` |

---

## 9. Standard SCPI Error Codes (`syn`)

| Code | Meaning |
|---|---|
| `0` | `No error` |
| `-102` | Syntax error (control character, bad quoting, malformed header) |
| `-104` | Data type error |
| `-109` | Missing parameter |
| `-113` | Undefined header |
| `-200` | Execution error |
| `-221` | Settings conflict (fault latched, setpoint > `OxP`, `SYST:DIAG` locked, empty slot, Load ON on Flash-mutating commands e.g. `DATA:LOG:CLEar`, or `TRAC:FREEze ON` while front-panel `PLOT HOLD` is active) |
| `-222` | Data out of range |
| `-223` | Too much data (e.g. BT name > 9 chars) |
| `-224` | Illegal parameter value / unknown help topic |
| `-363` | Input buffer overrun |
