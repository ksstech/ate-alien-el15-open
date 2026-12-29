#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Deterministic lossless BPE compressor for EL15 on-device help text (A3 / B-06).

Generates core/el15_help_data.h containing:
  - 120-entry shared BPE dictionary (0x80..0xF7) + 8 UTF-8 keycap tokens (0xF8..0xFF)
  - Compressed 9-category SCPI help topics (128 lines, with original style/DIAG tags)
  - Compressed 54 focus-linked context help cards + global Page 2 card
  - Deterministic FNV-1a 32-bit golden digests for host unit-test verification
"""
from __future__ import annotations

import argparse
from collections import Counter
from pathlib import Path
import sys

UTF8_SYMS = ["▲", "▼", "◀", "▶", "↩", "⚙", "⌂", "⏻"]
BPE_FIRST = 0x80
BPE_MAX_RULES = 120  # 0x80..0xF7 (0xF8..0xFF reserved for UTF8_SYMS)

# Canonical 9 SCPI help topics: (id, title, sub, [(tag, text), ...])
SCPI_TOPICS = [
    ("ieee", "IEEE / *", "*IDN *RST", [
        ("H", "IEEE 488.2 & STATUS"),
        ("C", "*IDN?"),
        ("B", "  ALIENTEK,EL15-OPEN,<ser>,<ver>"),
        ("C", "*RST  /  *CLS"),
        ("B", "  Reset state / Clear err & regs"),
        ("C", "*ESE <0..255> / ?   *ESR?"),
        ("C", "*SRE <0..255> / ?   *STB?"),
        ("C", "*OPC  *OPC?  *TST?  *WAI"),
        ("C", "*SAV <0..9>  *RCL <0..9>"),
        ("B", "  CRC32 state slots (MEM:NST? -> 10)"),
        ("C", "STAT:OPER[:EVEN]? / COND? / ENAB"),
        ("C", "STAT:QUES[:EVEN]? / COND? / ENAB"),
        ("C", "STAT:PRES"),
        ("B", "  Zero OPER and QUES enable regs"),
    ]),
    ("load", "LOAD/MODE", "INP CC/CV", [
        ("H", "LOAD CONTROL & MODES"),
        ("C", "INP[:STAT] ON/OFF/1/0  /  INP?"),
        ("B", "  OUTP[:STAT] alias; blocked on fault"),
        ("C", "FUNC CURR/VOLT/RES/POW  /  FUNC?"),
        ("C", "FUNC:MODE FIX/BATT/DCR/TRAN/LIST"),
        ("C", "CURR <0..12A/MIN/MAX/DEF>  /  ?"),
        ("C", "VOLT <0.1..60V/MIN/MAX/DEF> / ?"),
        ("C", "RES <0.1..7500/MIN/MAX/DEF> / ?"),
        ("C", "POW <0..150W/MIN/MAX/DEF>  /  ?"),
        ("C", "BATT:LEV <0..12A>  /  ?"),
        ("B", "  Battery constant discharge current"),
        ("C", "BATT:CUT <0.1..60V>  /  ?"),
        ("B", "  Auto-stop cutoff voltage"),
        ("C", "DCR:I1 / DCR:I2 <0.05..12A> / ?"),
        ("B", "  DCR 2-step pulse currents"),
        ("C", "TRAN:MODE CONT/PULS/TOGG / ?"),
        ("C", "TRAN:ALEV / BLEV <0..12A> / ?"),
        ("C", "TRAN:FREQ <0.1..500Hz> / ?"),
        ("C", "TRAN:DCYC <1..99%> PWID <1m..10s>"),
        ("C", "TRAN:STAT?  /  *TRG  /  TRIG"),
        ("C", "TIM <0..86400s> / ?  TIM:REM?"),
        ("C", "LIST:COUN <1..16> / REP <0..9999>"),
        ("C", "LIST:STEP <n>,<fn>,<lvl>,<s_dw>"),
        ("C", "LIST:STAT?  (run,step,cyc,rem_s)"),
    ]),
    ("prot", "PROTECT", "OVP OCP OPP", [
        ("H", "PROTECTION LIMITS (P1)"),
        ("C", "VOLT:PROT <0.5..62V>  /  ?"),
        ("B", "  Over-Voltage trip (5-20% > CV/DUT)"),
        ("C", "CURR:PROT <0.1..12.5A>  /  ?"),
        ("B", "  Over-Current trip (10-20% > CC)"),
        ("C", "POW:PROT <0.5..153W>  /  ?"),
        ("B", "  Over-Power trip (150W MOSFET max)"),
        ("C", "SYST:TEMP:PROT <50..90C>  /  ?"),
        ("B", "  Heatsink NTC over-temp trip"),
        ("C", "VOLT:OFF <0..60V>  /  ?"),
        ("B", "  Under-Voltage cutoff (0 = OFF)"),
        ("C", "INP:PROT:CLE  /  INP:PROT:TRIP?"),
        ("C", "VOLT/CURR/POW:PROT:TRIP?"),
        ("C", "SYST:TEMP:PROT:TRIP?"),
    ]),
    ("meas", "MEASURE", "MEAS FETCh", [
        ("H", "MEASURE & FETCH"),
        ("C", "MEAS:VOLT?  /  MEAS:CURR?"),
        ("B", "  Live calibrated V (V) and I (A)"),
        ("C", "MEAS:POW?   /  MEAS:RES?"),
        ("B", "  Power (W) and load resistance (ohm)"),
        ("C", "MEAS:AHO?   /  MEAS:WHO?"),
        ("B", "  Integrated Ah and Wh counters"),
        ("C", "MEAS:ETIM?  /  MEAS:DCR?"),
        ("B", "  Elapsed load time (s) & DCR (ohm)"),
        ("C", "FETC:VOLT/CURR/POW/RES?"),
        ("C", "FETC:AHO/WHO/ETIM/DCR?"),
        ("B", "  Cached readouts (same units)"),
        ("C", "SYST:MEAS:TEMP?  /  SYST:FAN:SPE?"),
        ("B", "  Heatsink temp (C) & fan step 0..5"),
    ]),
    ("prof", "PROFILES", "P0..P7 NVS", [
        ("H", "NVS TEST PROFILES (P0..P7)"),
        ("C", "PROF:LIST?"),
        ("B", "  List all valid saved slots & names"),
        ("C", "PROF:ACT?"),
        ("B", "  Active/last-used slot & name"),
        ("C", "PROF:LOAD <0..7>"),
        ("B", "  Load slot (forces Load OFF first)"),
        ("C", "PROF:SAV <0..7>[,\"<name>\"]"),
        ("B", "  Save current cfg to LittleFS slot"),
        ("C", "PROF:DEL <1..7>"),
        ("B", "  Delete user profile (P0 protected)"),
        ("B", "UI: MENU > PROFILES > EDIT edits all"),
        ("B", "fields directly with auto-save."),
    ]),
    ("disp", "DISPLAY", "BL Saver", [
        ("H", "DISPLAY & GRAPHS"),
        ("C", "DISP:BRIG <1..10>  /  ?"),
        ("B", "  Active LCD backlight (19-100% PWM)"),
        ("C", "DISP:DIM:LEV <0..10>  /  ?"),
        ("B", "  Dimmed backlight level (0 = OFF)"),
        ("C", "DISP:SAV:TIM <0..7200s>  /  ?"),
        ("B", "  Screen saver timeout (0 = never)"),
        ("C", "DISP:STAT?"),
        ("B", "  Returns ACTIVE/DIM/SLEEP,<duty%>"),
        ("C", "DISP:PLOT:WIND <5/15/30/60/300>"),
        ("B", "  Non-clearing plot interval (s)"),
        ("B", "Hold Home 1s for immediate LCD sleep."),
    ]),
    ("syst", "SYSTEM", "BLE Fan", [
        ("H", "SYSTEM, BT & OTA"),
        ("C", "SYST:ERR?  /  SYST:ERR:COUN?"),
        ("C", "SYST:VERS?"),
        ("B", "  Returns 1999.0 (SCPI-99)"),
        ("C", "SYST:REM / RWL / LOC"),
        ("B", "  Lock / unlock front-panel keypad"),
        ("C", "SYST:BOOT:MODE <MAIN/CC/CV/..>"),
        ("C", "SYST:COMM:BLE:ENAB ON/OFF / ?"),
        ("C", "SYST:COMM:BLE:NAME \"<name>\" / ?"),
        ("C", "SYST:COMM:BT:FAIL ON/OFF / ?"),
        ("C", "SYST:LOCK:REQ? / REL / OWN?"),
        ("C", "SYST:FAN:PWM <-1/0..100> / ?"),
        ("B", "  -1 = AUTO, 0..100% (USB+DIAG)"),
        ("C", "SYST:HELP:TOP?  /  SYST:HELP?"),
        ("C", "SYST:HELP:HEAD? / SYNT? / JSON?"),
        ("C", "SYST:DIAG ON/OFF / ?"),
    ]),
    ("log", "LOG/SENS", "4W SPS Logs", [
        ("H", "SENSE & LITTLEFS LOGS"),
        ("C", "VOLT:SENS INT/EXT  /  ?"),
        ("B", "  INT = 2-Wire banana, EXT = 4W XT30"),
        ("C", "SENS:SAMP:RATE <40..2000>  /  ?"),
        ("B", "  24-bit ADC SPS (40/90/180/350/660/"),
        ("B", "  1200/2000). Default 1200 SPS."),
        ("C", "DATA:LOG:COUN?"),
        ("B", "  Returns <session_rec>,<event_rec>"),
        ("C", "DATA:LOG:EVEN? [i] / SESS? [i]"),
        ("C", "DATA:LOG:CLE"),
        ("B", "  Clears /log/session.bin & events.bin"),
        ("C", "TRAC:FREE ON/OFF / ?"),
        ("B", "  Freeze 60KiB snapshot (0 B extra)"),
        ("C", "TRAC:POIN? [1|2]"),
        ("B", "  T1 (200Hz) / T2 (10Hz) counts"),
        ("C", "TRAC:DATA? [tier[,start[,cnt]]]"),
        ("B", "  Paged export (T1<=32, T2<=16)"),
        ("B", "LittleFS partition: 304 KiB NZW"),
        ("B", "0x08062000..0x080ADFFF (BL safe)."),
    ]),
    ("syn", "SYNTAX", "Err & DIAG", [
        ("H", "SCPI SYNTAX & ERRORS"),
        ("B", "End lines LF/CR; max 512 B; ; sep."),
        ("B", "MIN/MAX/DEF accepted on setpoints."),
        ("C", "-102 Syntax    -104 Data type"),
        ("C", "-109 Missing   -113 Bad header"),
        ("C", "-200 Exec err  -221 Conflict/Lock"),
        ("C", "-222 Range     -223 Too much data"),
        ("C", "-224 Bad val   -363 Input overrun"),
        ("1", "DIAG UNLOCKED (USB ONLY, 5m TMO)"),
        ("2", "DIAG:HW?  /  DIAG:CAL?"),
        ("2", "DIAG:KEY <0..8/10..18>  DIAG:FAUL"),
        ("2", "SYST:OTA:BEG <sz>,\"<crc32>\""),
        ("2", "SYST:OTA:DATA \"<hex>\" / POS?"),
        ("2", "SYST:OTA:VER? / STAT? / COMM / ABOR"),
        ("2", "SYST:DFU  (Hold Gear on reboot)"),
        ("3", "DIAG LOCKED (SYST:DIAG OFF)"),
        ("4", "Send SYST:DIAG ON over USB."),
    ]),
]

# Canonical 54 focus-linked context help cards + global Page 2 (exact order matching core/el15_help.c)
FOCUS_CARDS = [
    # 0..7: MENU
    ("MENU > MODE",
     "Select CC, CV, CR, CP, BATT, or DCR.\nSwitching mode forces Load OFF (P1).\nOK: Open mode list   ↩: Return\n\nSCPI: FUNC <mode> ; FUNC:MODE <op>"),
    ("MENU > PROTECT",
     "Latched safety trip limits:\nOVP, OCP, OPP, OTP, UVP & Clear.\nKeep limits 5-20% above setpoint.\nOK: Open limits      ↩: Return\nSCPI: VOLT/CURR/POW:PROT"),
    ("MENU > GRAPHS",
     "Live & frozen V/I/P trend plot.\n5/15/30/60/300s never clears history.\nT1: 200Hz (15s)  T2: 10Hz min/max.\nOK: Open plot        ↩: Return\nSCPI: DISP:PLOT:WIND <sec>"),
    ("MENU > PROFILES",
     "8 named NVS test profiles (P0..P7).\n◀▶ switches LOAD vs EDIT mode.\nEDIT sets Name, Mode, Setpoint, OxP.\nOK: Open profiles    ↩: Return\nSCPI: PROF:LOAD / SAV / LIST?"),
    ("MENU > SENSE",
     "Toggle 2-Wire (banana) vs 4-Wire\n(XT30 Kelvin remote voltage sense).\nCompensates lead drop; OVP at input.\nOK toggles & saves to Flash.\nSCPI: VOLT:SENS INT | EXT"),
    ("MENU > COMM",
     "USB-C CDC is always active for SCPI.\nToggle BLE+SPP radio & failsafe.\nBT auto-demuxes SCPI and atk-xtool.\nOK: Open comm cfg    ↩: Return\nSCPI: SYST:COMM:BLE:ENAB / NAME"),
    ("MENU > SYSTEM",
     "LCD Brightness, Dim, Screen Saver,\nBuzzer, Boot Screen, or *RST.\nAll changes persist to LittleFS.\nOK: Open system cfg  ↩: Return\nSCPI: DISP:BRIG / SAV:TIM / BOOT"),
    ("MENU > DIAG",
     "Firmware version, MCU/Flash health,\nvolatile SYST:DIAG unlock (USB),\nand bootloader DFU entry.\nSYST:DIAG auto-relocks in 5 min.\nSCPI: *IDN? / DIAG:HW? / CAL?"),
    # 8..13: MODE
    ("MODE > CC",
     "Constant Current (0.000 - 12.000 A).\nSinks fixed current regardless of V.\nSetpoint capped at OCP limit.\nOK: Enter CC (Load OFF first).\nSCPI: FUNC CURR ; CURR <amps>"),
    ("MODE > CV",
     "Constant Voltage (0.10 - 60.00 V).\nSinks current to hold DUT at V.\nLower CV = higher load! Cap <= OVP.\nOK: Enter CV (Load OFF first).\nSCPI: FUNC VOLT ; VOLT <volts>"),
    ("MODE > CR",
     "Constant Resistance (0.1 - 7500 Ohm).\nSinks I = V / R like power resistor.\nDefault 7500 Ohm = minimum load.\nOK: Enter CR (Load OFF first).\nSCPI: FUNC RES ; RES <ohms>"),
    ("MODE > CP",
     "Constant Power (0.00 - 150.00 W).\nSinks I = P / V up to 150 W max.\nSetpoint capped at OPP limit.\nOK: Enter CP (Load OFF first).\nSCPI: FUNC POW ; POW <watts>"),
    ("MODE > BATT",
     "Battery Capacity Discharge Test.\nIntegrates Ah/Wh at fixed Disch I\nand stops Load at Cutoff V.\nOK: Enter BATT (Load OFF first).\nSCPI: FUNC:MODE BATT ; BATT:LEV"),
    ("MODE > DCR",
     "DC Internal Resistance (mOhm).\nApplies 2-step I1/I2 pulse: R=dV/dI.\nUse 4-Wire XT30 sense for accuracy.\nOK: Enter DCR (Load OFF first).\nSCPI: DCR:I1/I2 ; MEAS:DCR?"),
    # 14..19: PROTECT
    ("PROTECT > OVP",
     "Over-Voltage Protection (0.5-62.0 V).\nLatches Load OFF if DUT V > OVP.\nSet 5-20% above CV / DUT voltage.\nOK: Edit & save to Flash.\nSCPI: VOLT:PROT <volts>"),
    ("PROTECT > OCP",
     "Over-Current Protection (0.1-12.5 A).\nLatches Load OFF if I > OCP.\nSet 10-20% above CC/BATT/DCR I.\nOK: Edit & save to Flash.\nSCPI: CURR:PROT <amps>"),
    ("PROTECT > OPP",
     "Over-Power Protection (0.5-153.0 W).\nProtects 150 W MOSFET stage from\nexcess power dissipation.\nOK: Edit & save to Flash.\nSCPI: POW:PROT <watts>"),
    ("PROTECT > OTP",
     "Over-Temperature Trip (50 - 90 C).\nMonitored on heatsink NTC (PA6).\nLatches Load OFF & forces 100% fan.\nOK: Edit & save to Flash.\nSCPI: SYST:TEMP:PROT <degC>"),
    ("PROTECT > UVP",
     "Under-Voltage Protection (0 = OFF).\nWhen > 0 V and Load ON, trips if\ninput drops below UVP threshold.\nOK: Edit (0.00 disables) & save.\nSCPI: VOLT:OFF <volts>"),
    ("PROTECT > CLEAR",
     "Clears latched fault register once\nthe physical fault is gone.\nLoad ON stays blocked while tripped.\nOK: Clear latched faults now.\nSCPI: INP:PROT:CLE ; TRIP?"),
    # 20..22: LOAD
    ("LOAD > SETPOINT",
     "Edit target value for active mode.\nPopover caps max at active OxP.\nRed SET > OxP! blocks Load ON.\nOK: Open Digit Popover & save.\nSCPI: CURR / VOLT / RES / POW"),
    ("LOAD > PLOT & TIME",
     "Shows elapsed timer, Ah/Wh & load R.\nOK opens live V/I/P waveform\nwithout clearing recorded history.\n↩ from PLOT returns here.\nSCPI: MEAS:AHO? / WHO? / ETIM?"),
    ("LOAD > OxP LIMITS",
     "Displays active OVP/OCP/OPP/OTP.\nOK jumps directly to PROTECT\nto edit safety thresholds.\n↩ from PROTECT returns here.\nSCPI: VOLT:PROT? ; CURR:PROT?"),
    # 23..26: BATT
    ("BATT > DISCH I",
     "Constant battery discharge current\n(0.05 - 12.00 A, capped at OCP).\nRed >OCP! warns if current > OCP.\nOK: Open Digit Popover & save.\nSCPI: BATT:LEV <amps>"),
    ("BATT > CUTOFF V",
     "End-of-discharge voltage (0.1-60 V).\nAuto-stops Load & wakes LCD when\nbattery drops to/below Cutoff V.\nOK: Open Digit Popover & save.\nSCPI: BATT:CUT <volts>"),
    ("BATT > RESET Ah/Wh",
     "Clears accumulated Ah, Wh, and\nelapsed discharge timer to zero.\nKeeps Disch I and Cutoff V intact.\nOK: Zero battery counters now.\nSCPI: MEAS:AHO? ; MEAS:WHO?"),
    ("BATT > GRAPHS",
     "Opens live 5-300 s discharge curve.\nHold trace with OK to inspect sag\nwith exact cursor popup.\nOK: Open PLOT       ↩: Return.\nSCPI: DISP:PLOT:WIND <sec>"),
    # 27..29: DCR
    ("DCR > I1 PULSE",
     "Low current step for 2-pulse DCR.\nRange 0.05 - 12.00 A (capped OCP).\nKeep I1 < I2 (e.g. 0.50 / 2.00 A).\nOK: Open Digit Popover & save.\nSCPI: DCR:I1 <amps>"),
    ("DCR > I2 PULSE",
     "High current step for 2-pulse DCR.\nR_int = (V1 - V2) / (I2 - I1).\nUse 4W XT30 leads for mOhm accuracy.\nOK: Open Digit Popover & save.\nSCPI: DCR:I2 <amps> ; MEAS:DCR?"),
    ("DCR > RUN PULSE",
     "Runs a brief 2-step load pulse to\ncalculate DC internal resistance.\nAuto-switches Load OFF when done.\nOK: Trigger measurement.\nSCPI: MEAS:DCR?"),
    # 30..31: MAIN / IDLE
    ("IDLE > PROFILE",
     "Quick-launch saved NVS profiles.\n◀▶ steps across valid slots P0..P7.\nOK loads profile & opens its mode.\nEdit slots in MENU > PROFILES.\nSCPI: PROF:LOAD <0..7> ; LIST?"),
    ("IDLE > OxP LIMITS",
     "Active OVP / OCP / OPP / OTP.\nPassive voltmeter runs Load OFF.\nOK jumps directly to PROTECT.\n↩ from PROTECT returns to IDLE.\nSCPI: VOLT:PROT? ; CURR:PROT?"),
    # 32..37: SYSTEM
    ("SYS > BRIGHTNESS",
     "Active LCD backlight level (1-10).\nMaps linearly to 1 kHz PWM.\nLower levels save USB-C current.\nOK: Open Digit Popover & save.\nSCPI: DISP:BRIG <1..10>"),
    ("SYS > DIM LEVEL",
     "Backlight level while dimmed (0-10).\n0 = backlight OFF during dim.\nAny key or fault wakes immediately.\nOK: Open Digit Popover & save.\nSCPI: DISP:DIM:LEV <0..10>"),
    ("SYS > SCREEN SAVER",
     "Idle time before LCD sleep (0% BL).\nCycles: OFF / 1 / 5 / 10 / 30 min.\nTip: Hold ⌂ 1s to sleep now.\nOK: Cycle delay & save to Flash.\nSCPI: DISP:SAV:TIM <sec>"),
    ("SYS > BUZZER",
     "Audible feedback volume (OFF, 1..4).\nDrives 4 kHz piezo buzzer on PA10.\nPersists across reboots in LittleFS.\nOK: Cycle level & save to Flash.\nSCPI: SYST:ERR?"),
    ("SYS > BOOT SCREEN",
     "Screen displayed after power-up:\nMAIN or CC/CV/CR/CP/BATT/DCR.\nLoad ALWAYS powers up OFF (P1 safe).\nOK: Cycle boot screen & save.\nSCPI: SYST:BOOT:MODE <screen>"),
    ("SYS > FACTORY *RST",
     "Restores default setpoints, OxP,\nbrightness, and locks SYST:DIAG.\nDoes NOT erase saved NVS profiles.\nOK: Reset defaults now & save.\nSCPI: *RST"),
    # 38..43: COMM
    ("COMM > USB-CDC",
     "Single-cable USB-C power + SCPI.\nAlways active at 1209:E115 CDC-ACM.\nSupports hands-free SRAM SCPI OTA.\nRead-only status row.\nSCPI: *IDN? ; SYST:HELP:HEAD?"),
    ("COMM > BLUETOOTH",
     "Enables/disables onboard BT module.\nAdvertises BLE FFF0 + Classic SPP.\nTurning OFF saves ~15-20 mA.\nOK: Toggle radio & save to Flash.\nSCPI: SYST:COMM:BLE:ENAB ON|OFF"),
    ("COMM > BT PROFILE",
     "Dual-mode BLE + SPP serial bridge.\nAuto-demuxes ASCII SCPI and binary\natk-xtool frames simultaneously.\nRead-only status row.\nSCPI: SYST:COMM:BLE:ENAB?"),
    ("COMM > BT NAME",
     "Bluetooth broadcast name (1..9 ch).\nAllowed: A-Z a-z 0-9 _ -.\nPrograms BT radio & saves to Flash.\nDefault: EL15.\nSCPI: SYST:COMM:BLE:NAME \"NAME\""),
    ("COMM > FAILSAFE",
     "Action if USB/BT link drops while\nremote load is running:\nLOAD OFF (P1 default) or HOLD.\nOK: Toggle policy & save to Flash.\nSCPI: SYST:COMM:BT:FAIL ON|OFF"),
    ("COMM > KELVIN SENSE",
     "Switches 2-Wire banana vs 4-Wire\nXT30 Kelvin voltage sensing.\nEliminates high-current lead drop.\nOK: Toggle 2W/4W & save to Flash.\nSCPI: VOLT:SENS INT | EXT"),
    # 44..46: DIAG
    ("DIAG > SYST:DIAG",
     "Volatile USB-only gate required for\nDFU, OTA, fan PWM & fault inject.\nAuto-relocks on *RST or 5m idle.\nOK: Toggle LOCK / OPEN.\nSCPI: SYST:DIAG ON|OFF (USB)"),
    ("DIAG > SCPI HELP",
     "Opens 3x3 categorized SCPI Command\n& Syntax Reference (9 topics),\nmatching ate-atorch-t3-open.\nOK: Open 9-topic SCPI matrix.\nSCPI: SYST:HELP:TOP? ; HELP?"),
    ("DIAG > ENTER DFU",
     "Reboots into stock USB-HID DFU.\nHold Gear key while pressing OK.\nRequires SYST:DIAG OPEN first.\nHands-free SCPI OTA needs no hold.\nSCPI: SYST:DFU (USB + DIAG ON)"),
    # 47..53: Single-screen / dynamic / global cards
    ("PROFILES (LOAD)",
     "▲▼ : Select slot P0..P7.\n◀▶ : Switch LOAD vs EDIT mode.\nOK : Load slot & open its mode.\nEmpty slots created in EDIT.\nSCPI: PROF:LOAD / SAV / LIST?"),
    ("PROFILES (EDIT)",
     "▲▼ : Select slot P0..P7.\n◀▶ : Switch LOAD vs EDIT mode.\nOK : Open direct field editor.\nEmpty slots created in EDIT.\nSCPI: PROF:LOAD / SAV / LIST?"),
    ("EDIT PROFILE",
     "Edit Name, Mode, Setpoint, Cutoff,\nOVP, OCP, OPP, OTP & 2W/4W.\nEach OK saves to Flash without\ndisturbing the live load.\n↩ : Return to PROFILES list."),
    ("PLOT (LIVE)",
     "▲▼ : Window 5/15/30/60/300s\nOK : Toggle LIVE <-> HOLD snapshot\n◀▶ : Pan cursor (T1 -> T2)\n↩  : HOLD -> LIVE -> Back\nSCPI: DISP:PLOT:WIND <sec>"),
    ("PLOT (HOLD)",
     "▲▼ : Window 5/15/30/60/300s\nOK : Toggle LIVE <-> HOLD snapshot\n◀▶ : Pan cursor (T1 -> T2)\n↩  : HOLD -> LIVE -> Back\nSCPI: DISP:PLOT:WIND <sec>"),
    ("INSTRUMENT KEYS",
     "▲▼◀▶ : Move cyan Focus Ring\nOK   : Open / Edit / Save Flash\n↩    : Abort or step 1 level up\nHold ⚙: Context Help anytime\nSCPI : SYST:HELP:TOP? / SYNT?"),
    # 53..54: TRANSIENT mode cards
    ("MODE > TRAN",
     "Dynamic / Transient CC Load.\nCONT (0.1-500Hz), PULS (1ms-10s),\nor TOGG (A<->B on *TRG/OK).\nOK: Enter TRAN (Load OFF first).\nSCPI: FUNC:MODE TRAN ; TRAN:MODE"),
    ("TRANSIENT PULSE",
     "MODE: CONT/PULS/TOGG (Load OFF).\nLVL A/B: 0-12A same-bank locked.\nCONT: Freq/Duty. PULS: Width/TRIG.\nTOGG: TRIG flips A <-> B.\nSCPI: TRAN:ALEV/BLEV/FREQ ; *TRG"),
    # 55..56: LIST & TIMER mode cards
    ("MODE > LIST",
     "Programmable 1..16-step sequence.\nMixed CC/CV/CR/CP + dwell & repeat.\nPre-checks all steps vs OxP on ON.\nOK: Enter LIST (Load OFF first).\nSCPI: FUNC:MODE LIST ; LIST:STEP"),
    ("LIST & TIMER",
     "STEPS 1..16, REPEAT (0=inf), TIMER.\nSTEP # selects step to edit LVL/DW.\nAuto-stops & wakes LCD on finish.\nStop Load before editing steps.\nSCPI: LIST:COUN/STEP/REP/STAT?"),
    # 57: Global Page 2 (always last card)
    ("GLOBAL KEYS & SCPI",
     "⚙: MENU      Hold 1s: HELP\n⌂: Active    Hold 1s: LCD Sleep\n⏻: Load OFF  Hold 1s: Key Lock\n↩: 1 lvl up  Popover: Abort\nSCPI: SYST:HELP:TOP? / SYNT?"),
]


def pre_encode(s: str) -> list[int]:
    """Encode string to 0x01..0x7F ASCII + 0xF8..0xFF UTF-8 keycap tokens."""
    out: list[int] = []
    for ch in s:
        if ch in UTF8_SYMS:
            out.append(0xF8 + UTF8_SYMS.index(ch))
        else:
            b = ch.encode("utf-8")
            assert len(b) == 1 and 1 <= b[0] < 0x80, f"Unsupported char {ch!r}"
            out.append(b[0])
    return out


def decode_tokens(seq: list[int], rules: list[tuple[int, int]]) -> tuple[str, int]:
    """Decode token list back to UTF-8 string and report max stack depth."""
    out_bytes = bytearray()
    max_depth = 0
    for tok in seq:
        stk = [tok]
        while stk:
            if len(stk) > max_depth:
                max_depth = len(stk)
            b = stk.pop()
            if b < 0x80:
                out_bytes.append(b)
            elif b >= 0xF8:
                out_bytes.extend(UTF8_SYMS[b - 0xF8].encode("utf-8"))
            else:
                left, right = rules[b - BPE_FIRST]
                stk.append(right)
                stk.append(left)
    return out_bytes.decode("utf-8"), max_depth


def fnv1a_32(data: bytes) -> int:
    h = 0x811C9DC5
    for b in data:
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h


def train_bpe(corpus: list[list[int]], max_rules: int) -> tuple[list[list[int]], list[tuple[int, int]]]:
    """Greedy deterministic BPE training (stops when best pair count < 4 -> net gain <= 0)."""
    seqs = [list(s) for s in corpus]
    rules: list[tuple[int, int]] = []
    for r in range(max_rules):
        counts: Counter[tuple[int, int]] = Counter()
        for seq in seqs:
            for i in range(len(seq) - 1):
                counts[(seq[i], seq[i + 1])] += 1
        if not counts:
            break
        # Deterministic tie-breaking: highest count, then lexicographically smallest pair
        best_pair, best_cnt = max(counts.items(), key=lambda kv: (kv[1], -kv[0][0], -kv[0][1]))
        if best_cnt < 4:
            break  # 2-byte rule cost needs >= 3 replacements to save >= 1 byte
        tok = BPE_FIRST + r
        rules.append(best_pair)
        a, b = best_pair
        new_seqs: list[list[int]] = []
        for seq in seqs:
            out: list[int] = []
            i = 0
            n = len(seq)
            while i < n:
                if i + 1 < n and seq[i] == a and seq[i + 1] == b:
                    out.append(tok)
                    i += 2
                else:
                    out.append(seq[i])
                    i += 1
            new_seqs.append(out)
        seqs = new_seqs
    return seqs, rules


def format_u8_array(data: list[int], indent: str = "    ") -> str:
    lines = []
    for i in range(0, len(data), 16):
        chunk = ", ".join(f"0x{b:02X}U" for b in data[i:i + 16])
        lines.append(f"{indent}{chunk},")
    return "\n".join(lines)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("-o", "--out", default="core/el15_help_data.h")
    args = ap.parse_args()

    # Build corpus: first all SCPI topic lines (without tag byte), then all focus cards ("title\tbody")
    raw_items: list[str] = []
    topic_meta: list[tuple[str, str, str, list[str]]] = []
    for tid, title, sub, lines in SCPI_TOPICS:
        tags = []
        for tag, txt in lines:
            tags.append(tag)
            raw_items.append(txt)
        topic_meta.append((tid, title, sub, tags))

    focus_start_idx = len(raw_items)
    for title, body in FOCUS_CARDS:
        raw_items.append(f"{title}\t{body}")

    raw_bytes_total = sum(len(s.encode("utf-8")) + 1 for s in raw_items)
    pre_seqs = [pre_encode(s) for s in raw_items]
    comp_seqs, rules = train_bpe(pre_seqs, BPE_MAX_RULES)

    # Strict 100% round-trip verification & stack-depth bound
    max_depth = 0
    for idx, (orig, cseq) in enumerate(zip(raw_items, comp_seqs)):
        dec, depth = decode_tokens(cseq, rules)
        if dec != orig:
            print(f"ERROR: BPE mismatch on item {idx}: {dec!r} != {orig!r}", file=sys.stderr)
            return 1
        if depth > max_depth:
            max_depth = depth
    assert max_depth <= 48, f"BPE decode stack depth {max_depth} too deep!"

    # Pack SCPI topic blobs: [tag_byte, compressed_bytes..., 0x00] per line
    topic_blob: list[int] = []
    topic_offsets: list[int] = []
    item_i = 0
    for tid, title, sub, tags in topic_meta:
        topic_offsets.append(len(topic_blob))
        for tag in tags:
            topic_blob.append(ord(tag))
            topic_blob.extend(comp_seqs[item_i])
            topic_blob.append(0x00)
            item_i += 1

    # Pack Focus cards blob: [compressed("title\tbody")..., 0x00] per card
    focus_blob: list[int] = []
    focus_offsets: list[int] = []
    for c_idx in range(len(FOCUS_CARDS)):
        focus_offsets.append(len(focus_blob))
        focus_blob.extend(comp_seqs[focus_start_idx + c_idx])
        focus_blob.append(0x00)
    focus_offsets.append(len(focus_blob))  # Sentinel end offset for O(1) length calculation

    # Golden FNV-1a hashes matching exact runtime xEl15HelpVisibleLine / xEl15HelpFocusCard output
    sty_map = {"H": 0, "1": 0, "3": 0, "C": 1, "2": 1, "B": 2, "4": 2}
    scpi_golden = bytearray()
    for diag in (False, True):
        for tid, _, _, lines in SCPI_TOPICS:
            for tag, txt in lines:
                vis = (tag in ("H", "C", "B")) or (tag in ("1", "2") and diag) or (tag in ("3", "4") and not diag)
                if vis:
                    scpi_golden.extend(f"{tid}:{sty_map[tag]}:{txt}\n".encode("utf-8"))
    focus_golden = bytearray()
    for title, body in FOCUS_CARDS:
        focus_golden.extend(f"{title}\t{body}\n".encode("utf-8"))

    h_scpi = fnv1a_32(bytes(scpi_golden))
    h_focus = fnv1a_32(bytes(focus_golden))

    comp_total = len(rules) * 2 + len(topic_blob) + len(focus_blob) + len(focus_offsets) * 2
    saved = raw_bytes_total - comp_total
    print(
        f"BPE compressed {len(raw_items)} items: raw={raw_bytes_total} B -> "
        f"dict={len(rules)*2} B + scpi={len(topic_blob)} B + focus={len(focus_blob)} B "
        f"+ off={len(focus_offsets)*2} B = {comp_total} B "
        f"(saved {saved} B / {100.0*saved/raw_bytes_total:.1f}%, rules={len(rules)}, max_depth={max_depth})"
    )
    print(f"Golden FNV-1a: SCPI=0x{h_scpi:08X} ({len(scpi_golden)} B), FOCUS=0x{h_focus:08X} ({len(focus_golden)} B)")

    left_arr = [a for a, _ in rules]
    right_arr = [b for _, b in rules]

    max_line_len = max(len(txt.encode("utf-8")) for _, _, _, lines in SCPI_TOPICS for _, txt in lines)
    max_card_len = max(len(f"{title}\t{body}".encode("utf-8")) for title, body in FOCUS_CARDS)
    max_body_line_len = max(len(ln.encode("utf-8")) for _, body in FOCUS_CARDS for ln in body.split("\n"))

    hdr = f"""// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_help_data.h — Generated by tools/gen_help_bpe.py (DO NOT EDIT BY HAND)
// Lossless BPE-compressed SCPI help topics & ISO 9241-13 focus help cards ({len(rules)} rules, max depth {max_depth}).
#ifndef EL15_HELP_DATA_H
#define EL15_HELP_DATA_H

#include <stdint.h>

#define el15BPE_RULE_COUNT         {len(rules)}U
#define el15HELP_FOCUS_COUNT       {len(FOCUS_CARDS)}U
#define el15HELP_MAX_LINE_LEN      {max_line_len}U
#define el15HELP_MAX_CARD_LEN      {max_card_len}U
#define el15HELP_MAX_BODY_LINE_LEN {max_body_line_len}U
#define el15HELP_SCPI_FNV1A        0x{h_scpi:08X}UL
#define el15HELP_FOCUS_FNV1A       0x{h_focus:08X}UL

#ifdef EL15_HELP_DEFINE_TABLES
static const uint8_t k_au8BpeLeft[el15BPE_RULE_COUNT] = {{
{format_u8_array(left_arr)}
}};

static const uint8_t k_au8BpeRight[el15BPE_RULE_COUNT] = {{
{format_u8_array(right_arr)}
}};

static const uint8_t k_au8ScpiHelpBlob[{len(topic_blob)}] = {{
{format_u8_array(topic_blob)}
}};

static const uint16_t k_au16ScpiTopicOff[{len(topic_offsets)}] = {{
    {", ".join(f"{o}U" for o in topic_offsets)}
}};

static const uint8_t k_au8FocusHelpBlob[{len(focus_blob)}] = {{
{format_u8_array(focus_blob)}
}};

static const uint16_t k_au16FocusCardOff[{len(focus_offsets)}] = {{
    {", ".join(f"{o}U" for o in focus_offsets)}
}};
#endif // EL15_HELP_DEFINE_TABLES

#endif // EL15_HELP_DATA_H
"""
    Path(args.out).write_text(hdr, encoding="utf-8")
    print(f"Wrote {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
