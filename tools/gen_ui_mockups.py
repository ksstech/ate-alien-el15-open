#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""
Generate pixel-accurate 320x170 full-color SVG mockups for the Alientek EL15
1.9" IPS LCD (NON-TOUCH, 9-button keypad below screen).

Style matches `ate-pdu-ext6ch/tools/gen_hmi_plot_mockups.py` and
`ate-atorch-t3-open/docs/images/ui/`.
Outputs:
  - docs/ui/*.svg       (10 exact 320x170 screens)
  - docs/ui/index.html  (interactive full-color gallery inside EL15 bezel + 9-button keypad)
"""
from __future__ import annotations

import math
from pathlib import Path

OUT = Path(__file__).resolve().parents[1] / "docs" / "ui"

# Dark instrument palette (high contrast on 1.9" IPS LCD, RGB565-friendly)
BG       = "#0b0f14"
BAR      = "#141b24"
CARD     = "#151d27"
CARD_HI  = "#1c2a3a"
BORDER   = "#263344"
SEL      = "#38bdf8"
TEXT     = "#f1f5f9"
MUTED    = "#8fa1b3"
GREEN    = "#22c55e"
GREEN_BG = "#0f2e1c"
AMBER    = "#f59e0b"
AMBER_BG = "#332208"
CYAN     = "#38bdf8"
MAGENTA  = "#f472b6"
YELLOW   = "#facc15"
RED      = "#ef4444"
RED_BG   = "#3d1214"
BLUE_BG  = "#10243d"

W, H = 320, 170
FONT = "ui-monospace, 'SF Mono', Menlo, Consolas, monospace"


def svg_wrap(body: str, title: str) -> str:
    return (
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" '
        f'width="{W}" height="{H}" role="img" aria-label="{title}">'
        f'<style>text{{font-family:{FONT};}}</style>'
        f'<rect width="{W}" height="{H}" fill="{BG}"/>'
        f'{body}</svg>'
    )


def pill(x: int, y: int, w: int, h: int, bg: str, fg: str, label: str, fs: int = 8) -> str:
    return (
        f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="3" fill="{bg}"/>'
        f'<text x="{x + w/2}" y="{y + h/2 + 2.8}" fill="{fg}" font-size="{fs}" '
        f'font-weight="700" text-anchor="middle">{label}</text>'
    )


def top_bar(mode: str, mode_col: str, load_on: bool = False, locked: bool = False,
            diag: bool = False, sense4w: bool = False, temp: str = "34.2°C", fault: bool = False) -> str:
    s = f'<rect x="0" y="0" width="{W}" height="19" fill="{BAR}"/>'
    s += f'<line x1="0" y1="19" x2="{W}" y2="19" stroke="{BORDER}" stroke-width="1"/>'
    s += pill(4, 3, 30, 13, mode_col, "#081018", mode, 8)
    s += pill(38, 3, 24, 13, "#1b314a", CYAN, "USB", 7)
    s += pill(65, 3, 24, 13, "#1b2e3d", "#7dd3fc", "BLE", 7)
    s += pill(92, 3, 20, 13, "#262f3a", MUTED if not sense4w else YELLOW, "4W" if sense4w else "2W", 7)
    if fault:
        s += pill(120, 3, 44, 13, RED, "#fff", "FAULT", 8)
    elif load_on:
        s += pill(120, 3, 38, 13, GREEN, "#051a0d", "ON", 8)
    else:
        s += pill(120, 3, 38, 13, "#252e3a", MUTED, "OFF", 8)
    if locked:
        s += pill(164, 3, 28, 13, AMBER_BG, AMBER, "LCK", 7)
    if diag:
        s += pill(195, 3, 22, 13, AMBER, "#140d00", "DG", 7)
    # Fan bars + temp
    for i in range(4):
        bh = 3 + i * 2
        col = GREEN if i < 2 else (AMBER if i == 2 else BORDER)
        s += f'<rect x="{250 + i*4}" y="{15-bh}" width="3" height="{bh}" fill="{col}"/>'
    s += f'<text x="315" y="13" fill="{TEXT}" font-size="9" font-weight="600" text-anchor="end">{temp}</text>'
    return s


def footer(text: str) -> str:
    return (
        f'<rect x="0" y="155" width="{W}" height="15" fill="{BAR}"/>'
        f'<line x1="0" y1="155" x2="{W}" y2="155" stroke="{BORDER}" stroke-width="1"/>'
        f'<text x="8" y="165.5" fill="{MUTED}" font-size="7.5">{text}</text>'
    )


def focus_box(x: int, y: int, w: int, h: int) -> str:
    return (
        f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="4" '
        f'fill="none" stroke="{SEL}" stroke-width="1.5" stroke-dasharray="3,2"/>'
    )


def screen_home_cc() -> str:
    b = top_bar("CC", GREEN, load_on=True, sense4w=True, temp="36.4°C")
    # Left hero readouts (V / I / W)
    rows = [
        (25, "V", "11.997", "6", YELLOW, "VOLT"),
        (68, "A", " 2.000", "0", CYAN,   "CURR"),
        (111,"W", "23.995", "2", MAGENTA,"POW"),
    ]
    for y, unit, main_v, sub_v, col, lbl in rows:
        b += f'<rect x="4" y="{y}" width="194" height="39" rx="5" fill="{CARD}" stroke="{BORDER}"/>'
        b += f'<text x="10" y="{y+11}" fill="{MUTED}" font-size="7">{lbl}</text>'
        b += f'<text x="164" y="{y+32}" fill="{col}" font-size="25" font-weight="700" text-anchor="end">{main_v}</text>'
        b += f'<text x="165" y="{y+32}" fill="{col}" font-size="14" font-weight="600" opacity="0.75">{sub_v}</text>'
        b += f'<text x="192" y="{y+32}" fill="{col}" font-size="12" font-weight="700" text-anchor="end">{unit}</text>'

    # Right column cards
    # Setpoint (with cursor highlight on '0' digit for Left/Right + Up/Down)
    b += f'<rect x="204" y="25" width="112" height="42" rx="5" fill="{CARD_HI}" stroke="{SEL}" stroke-width="1.2"/>'
    b += f'<text x="210" y="36" fill="{SEL}" font-size="7.5" font-weight="700">SETPOINT (CC)</text>'
    b += f'<text x="310" y="58" fill="{TEXT}" font-size="18" font-weight="700" text-anchor="end">2.000 A</text>'
    b += f'<rect x="260" y="60" width="11" height="2" fill="{SEL}"/>'

    # Timer & energy
    b += f'<rect x="204" y="71" width="112" height="38" rx="5" fill="{CARD}" stroke="{BORDER}"/>'
    b += f'<text x="210" y="82" fill="{MUTED}" font-size="7">TIME</text>'
    b += f'<text x="310" y="82" fill="{TEXT}" font-size="9" font-weight="700" text-anchor="end">00:12:34</text>'
    b += f'<text x="210" y="95" fill="{MUTED}" font-size="7">Ah / Wh</text>'
    b += f'<text x="310" y="95" fill="{GREEN}" font-size="8.5" font-weight="600" text-anchor="end">0.412 / 4.94</text>'
    b += f'<text x="210" y="105" fill="{MUTED}" font-size="7">RES</text>'
    b += f'<text x="310" y="105" fill="{TEXT}" font-size="8.5" text-anchor="end">5.999 Ω</text>'

    # Protection summary
    b += f'<rect x="204" y="113" width="112" height="37" rx="5" fill="{CARD}" stroke="{BORDER}"/>'
    b += f'<text x="210" y="124" fill="{MUTED}" font-size="7">OVP</text><text x="255" y="124" fill="{YELLOW}" font-size="8" text-anchor="end">62.0V</text>'
    b += f'<text x="264" y="124" fill="{MUTED}" font-size="7">OCP</text><text x="310" y="124" fill="{CYAN}" font-size="8" text-anchor="end">12.5A</text>'
    b += f'<text x="210" y="138" fill="{MUTED}" font-size="7">OPP</text><text x="255" y="138" fill="{MAGENTA}" font-size="8" text-anchor="end">153W</text>'
    b += f'<text x="264" y="138" fill="{MUTED}" font-size="7">OTP</text><text x="310" y="138" fill="{AMBER}" font-size="8" text-anchor="end">85°C</text>'

    b += footer("◀▶ Digit   ▲▼ Value   OK Menu   ⏻ Load/Hold:Lock   ⚙ Settings")
    return svg_wrap(b, "EL15 Home CC")


def screen_home_batt() -> str:
    b = top_bar("BATT", AMBER, load_on=True, temp="38.1°C")
    b += f'<rect x="4" y="25" width="154" height="58" rx="5" fill="{CARD}" stroke="{BORDER}"/>'
    b += f'<text x="12" y="37" fill="{MUTED}" font-size="7.5">BATTERY VOLTAGE</text>'
    b += f'<text x="148" y="68" fill="{YELLOW}" font-size="26" font-weight="700" text-anchor="end">3.642 V</text>'

    b += f'<rect x="162" y="25" width="154" height="58" rx="5" fill="{CARD}" stroke="{BORDER}"/>'
    b += f'<text x="170" y="37" fill="{MUTED}" font-size="7.5">DISCHARGE CURRENT</text>'
    b += f'<text x="306" y="68" fill="{CYAN}" font-size="26" font-weight="700" text-anchor="end">1.800 A</text>'

    b += f'<rect x="4" y="88" width="102" height="44" rx="5" fill="{CARD_HI}" stroke="{BORDER}"/>'
    b += f'<text x="12" y="100" fill="{MUTED}" font-size="7">CAPACITY</text>'
    b += f'<text x="98" y="122" fill="{GREEN}" font-size="16" font-weight="700" text-anchor="end">2.418Ah</text>'

    b += f'<rect x="110" y="88" width="102" height="44" rx="5" fill="{CARD_HI}" stroke="{BORDER}"/>'
    b += f'<text x="118" y="100" fill="{MUTED}" font-size="7">ENERGY</text>'
    b += f'<text x="204" y="122" fill="{MAGENTA}" font-size="16" font-weight="700" text-anchor="end">8.91 Wh</text>'

    b += f'<rect x="216" y="88" width="100" height="44" rx="5" fill="{CARD}" stroke="{BORDER}"/>'
    b += f'<text x="224" y="100" fill="{MUTED}" font-size="7">CUTOFF V</text>'
    b += f'<text x="308" y="122" fill="{AMBER}" font-size="16" font-weight="700" text-anchor="end">3.00 V</text>'

    # Progress bar toward cutoff (4.2V -> 3.0V)
    b += f'<rect x="4" y="137" width="312" height="12" rx="3" fill="{CARD}" stroke="{BORDER}"/>'
    b += f'<rect x="6" y="139" width="166" height="8" rx="2" fill="{GREEN}"/>'
    b += f'<text x="312" y="146" fill="{TEXT}" font-size="7.5" text-anchor="end">01:20:36  ·  54%</text>'
    b += footer("▲▼ Disch I   ◀▶ Cutoff   OK Reset Ah/Wh   ⏻ Start/Stop")
    return svg_wrap(b, "EL15 Battery Test")


def screen_home_dcr() -> str:
    b = top_bar("DCR", CYAN, load_on=False, temp="29.0°C")
    b += f'<rect x="8" y="27" width="304" height="68" rx="6" fill="{CARD_HI}" stroke="{CYAN}" stroke-width="1.2"/>'
    b += f'<text x="18" y="42" fill="{CYAN}" font-size="8.5" font-weight="700">DC INTERNAL RESISTANCE</text>'
    b += f'<text x="294" y="80" fill="{TEXT}" font-size="36" font-weight="700" text-anchor="end">42.8 mΩ</text>'
    cards = [
        (8,   "V_OPEN", "4.112 V", YELLOW),
        (112, "I1 PULSE", "0.500 A", CYAN),
        (216, "I2 PULSE", "2.000 A", GREEN),
    ]
    for x, lbl, val, col in cards:
        b += f'<rect x="{x}" y="102" width="96" height="44" rx="5" fill="{CARD}" stroke="{BORDER}"/>'
        b += f'<text x="{x+8}" y="116" fill="{MUTED}" font-size="7.5">{lbl}</text>'
        b += f'<text x="{x+88}" y="136" fill="{col}" font-size="14" font-weight="700" text-anchor="end">{val}</text>'
    b += footer("OK Measure Pulse   ◀▶ Edit I1/I2   ↩ Back   ⌂ Home")
    return svg_wrap(b, "EL15 DCR Test")


def screen_menu_grid() -> str:
    b = top_bar("MENU", CYAN, load_on=False, temp="29.5°C")
    tiles = [
        ("MODE",    "CC/CV/CR/CP", GREEN),
        ("PROTECT", "OVP/OCP/OTP", RED),
        ("BATTERY", "CAP / CUTOFF", AMBER),
        ("GRAPHS",  "V / I / P TREND", CYAN),
        ("SENSE",   "2W / 4W XT30", YELLOW),
        ("COMM",    "USB / BLE / SPP", "#60a5fa"),
        ("SYSTEM",  "BKL / *SAV/*RCL", "#a78bfa"),
        ("DIAG",    "IDN / TST / DFU", "#fb7185"),
    ]
    for idx, (title, sub, col) in enumerate(tiles):
        r, c = divmod(idx, 4)
        x = 6 + c * 78
        y = 26 + r * 62
        sel = (idx == 0)
        bg = CARD_HI if sel else CARD
        stroke = SEL if sel else BORDER
        sw = "2" if sel else "1"
        b += f'<rect x="{x}" y="{y}" width="74" height="56" rx="6" fill="{bg}" stroke="{stroke}" stroke-width="{sw}"/>'
        b += f'<rect x="{x+24}" y="{y+8}" width="26" height="18" rx="4" fill="{col}" opacity="0.22"/>'
        b += f'<circle cx="{x+37}" cy="{y+17}" r="4.5" fill="{col}"/>'
        b += f'<text x="{x+37}" y="{y+39}" fill="{TEXT}" font-size="9" font-weight="700" text-anchor="middle">{title}</text>'
        b += f'<text x="{x+37}" y="{y+49}" fill="{MUTED}" font-size="6.2" text-anchor="middle">{sub}</text>'
    b += footer("▲▼◀▶ Move   OK Open   ↩ Home   ⚙ Exit")
    return svg_wrap(b, "EL15 Menu Grid")


def screen_mode_select() -> str:
    b = top_bar("MODE", GREEN, load_on=False, temp="29.5°C")
    # Last-used / default persisted NVS profile banner
    b += f'<rect x="6" y="23" width="308" height="20" rx="3" fill="{BLUE_BG}" stroke="{CYAN}" stroke-width="1"/>'
    b += pill(10, 26, 46, 13, CYAN, "#071018", "PROFILE", 7)
    b += f'<text x="62" y="36" fill="{TEXT}" font-size="8.5" font-weight="700">LI-ION 1S 1A (Last Used)</text>'
    b += f'<text x="308" y="36" fill="{AMBER}" font-size="7.5" text-anchor="end">P1 · 3.0V cut</text>'
    modes = [
        ("CC",   "Constant Current",  "0 – 12.000 A",   GREEN,   True),
        ("CV",   "Constant Voltage",  "0.1 – 60.000 V", YELLOW,  False),
        ("CR",   "Constant Resist.",  "0.1 – 7500 Ω",   CYAN,    False),
        ("CP",   "Constant Power",    "0 – 150.00 W",   MAGENTA, False),
        ("BATT", "Battery Capacity",  "Ah / Wh / CutV", AMBER,   False),
        ("DCR",  "Internal Resist.",  "2-Step Pulse",   "#7dd3fc", False),
    ]
    for i, (code, name, rng, col, act) in enumerate(modes):
        y = 46 + i * 18
        bg = CARD_HI if act else CARD
        st = SEL if act else BORDER
        b += f'<rect x="6" y="{y}" width="308" height="16" rx="3" fill="{bg}" stroke="{st}"/>'
        b += pill(10, y+2, 30, 12, col, "#071018", code, 7)
        b += f'<text x="46" y="{y+11}" fill="{TEXT}" font-size="8.5" font-weight="600">{name}</text>'
        b += f'<text x="306" y="{y+11}" fill="{MUTED}" font-size="7.5" text-anchor="end">{rng}</text>'
    b += footer("▲▼ Mode   ◀▶ Switch NVS Profile   OK Activate   ↩ Back")
    return svg_wrap(b, "EL15 Mode Select")


def screen_protect() -> str:
    b = top_bar("PROT", RED, load_on=False, temp="29.5°C")
    rows = [
        ("OVP  Over-Voltage",  "62.0 V",  YELLOW,  True),
        ("OCP  Over-Current",  "12.5 A",  CYAN,    False),
        ("OPP  Over-Power",    "153.0 W", MAGENTA, False),
        ("OTP  Over-Temp",     "85 °C",   AMBER,   False),
        ("UVP  Under-Voltage", "OFF",     MUTED,   False),
        ("Clear Latched Fault","READY",   GREEN,   False),
    ]
    for i, (lbl, val, col, sel) in enumerate(rows):
        y = 24 + i * 21
        b += f'<rect x="6" y="{y}" width="308" height="19" rx="3" fill="{CARD_HI if sel else CARD}" stroke="{SEL if sel else BORDER}"/>'
        b += f'<text x="14" y="{y+12.5}" fill="{TEXT}" font-size="8.5" font-weight="600">{lbl}</text>'
        b += f'<text x="306" y="{y+12.5}" fill="{col}" font-size="9.5" font-weight="700" text-anchor="end">{val}</text>'
    b += footer("▲▼ Select   ◀▶ Adjust   OK Apply/Clear   ↩ Back")
    return svg_wrap(b, "EL15 Protection Settings")


def screen_graphs() -> str:
    b = top_bar("PLOT", CYAN, load_on=True, temp="37.2°C")
    px, py, pw, ph = 26, 25, 286, 114
    b += f'<rect x="{px}" y="{py}" width="{pw}" height="{ph}" rx="3" fill="#0d131b" stroke="{BORDER}"/>'
    for i in range(1, 5):
        gy = py + i * ph / 5
        b += f'<line x1="{px}" y1="{gy:.1f}" x2="{px+pw}" y2="{gy:.1f}" stroke="#1d2836" stroke-width="0.8"/>'
    for i in range(1, 6):
        gx = px + i * pw / 6
        b += f'<line x1="{gx:.1f}" y1="{py}" x2="{gx:.1f}" y2="{py+ph}" stroke="#1d2836" stroke-width="0.8"/>'

    def poly(fn, col, w=1.6):
        pts = " ".join(f"{px + i*pw/80:.1f},{fn(i/80):.1f}" for i in range(81))
        return f'<polyline fill="none" stroke="{col}" stroke-width="{w}" stroke-linejoin="round" points="{pts}"/>'

    b += poly(lambda t: py + 34 + 6*math.sin(t*14) + 2*math.cos(t*31), YELLOW)
    b += poly(lambda t: py + 76 - 20*(1 if t > 0.35 else 0) + 2*math.sin(t*19), CYAN)
    b += poly(lambda t: py + 94 - 30*(1 if t > 0.35 else 0) + 3*math.sin(t*12), MAGENTA, 1.3)

    b += f'<text x="23" y="34" fill="{YELLOW}" font-size="7" text-anchor="end">15V</text>'
    b += f'<text x="23" y="84" fill="{CYAN}" font-size="7" text-anchor="end">3A</text>'
    b += f'<text x="23" y="136" fill="{MUTED}" font-size="7" text-anchor="end">0</text>'
    b += f'<text x="28" y="150" fill="{YELLOW}" font-size="7.5">V:12.00V</text>'
    b += f'<text x="98" y="150" fill="{CYAN}" font-size="7.5">I:2.00A</text>'
    b += f'<text x="164" y="150" fill="{MAGENTA}" font-size="7.5">P:24.0W</text>'
    b += f'<text x="312" y="150" fill="{TEXT}" font-size="7.5" text-anchor="end">Window: 60s</text>'
    b += footer("◀▶ Window (5/15/60/300s)   ▲▼ Pause   ↩ Back   ⌂ Home")
    return svg_wrap(b, "EL15 Live Graph")


def screen_comm() -> str:
    b = top_bar("COMM", "#60a5fa", load_on=False, sense4w=True, temp="29.1°C")
    rows = [
        ("USB-C SCPI-CDC",       "ALWAYS ON", GREEN,   False),
        ("Bluetooth Radio",      "ENABLED",   GREEN,   True),
        ("BT Profile",           "BLE + SPP", CYAN,    False),
        ("BT Name (≤9 chars)",   "EL15PRO",   TEXT,    False),
        ("BT Disconnect Action", "LOAD OFF",  AMBER,   False),
        ("Remote Sense (XT30)",  "4-WIRE",    YELLOW,  False),
    ]
    for i, (lbl, val, col, sel) in enumerate(rows):
        y = 24 + i * 21
        b += f'<rect x="6" y="{y}" width="308" height="19" rx="3" fill="{CARD_HI if sel else CARD}" stroke="{SEL if sel else BORDER}"/>'
        b += f'<text x="14" y="{y+12.5}" fill="{TEXT}" font-size="8.5" font-weight="600">{lbl}</text>'
        b += f'<text x="306" y="{y+12.5}" fill="{col}" font-size="8.5" font-weight="700" text-anchor="end">{val}</text>'
    b += footer("▲▼ Select   OK Toggle/Edit   ↩ Back   ⌂ Home")
    return svg_wrap(b, "EL15 Comm Settings")


def screen_diag() -> str:
    b = top_bar("DIAG", "#fb7185", load_on=False, diag=True, temp="29.0°C")
    b += f'<rect x="6" y="24" width="308" height="58" rx="4" fill="{CARD}" stroke="{BORDER}"/>'
    b += f'<text x="14" y="38" fill="{TEXT}" font-size="8.5" font-weight="700">ALIENTEK,EL15-OPEN,HW0001,v0.1.7</text>'
    b += f'<text x="14" y="51" fill="{MUTED}" font-size="7.5">MCU: AT32F403A @ 240MHz   FPU: ON   RAM: 224KB</text>'
    b += f'<text x="14" y="63" fill="{MUTED}" font-size="7.5">FLASH: 1024KB  (LFS 304KB · BL @ 0x080C8000 safe)</text>'
    b += f'<text x="14" y="75" fill="{GREEN}" font-size="7.5">SELF-TEST (*TST?): PASS   ERRQ: 0,"No error"</text>'

    b += f'<rect x="6" y="88" width="150" height="58" rx="4" fill="{AMBER_BG}" stroke="{AMBER}" stroke-width="1.2"/>'
    b += f'<text x="81" y="108" fill="{AMBER}" font-size="9" font-weight="700" text-anchor="middle">SYST:DIAG</text>'
    b += f'<text x="81" y="124" fill="{TEXT}" font-size="11" font-weight="700" text-anchor="middle">UNLOCKED</text>'
    b += f'<text x="81" y="138" fill="{MUTED}" font-size="6.8" text-anchor="middle">Volatile · Clears on *RST</text>'

    b += f'<rect x="164" y="88" width="150" height="58" rx="4" fill="{RED_BG}" stroke="{RED}" stroke-width="1.2"/>'
    b += f'<text x="239" y="108" fill="#fca5a5" font-size="9" font-weight="700" text-anchor="middle">ENTER DFU</text>'
    b += f'<text x="239" y="124" fill="{TEXT}" font-size="10.5" font-weight="700" text-anchor="middle">2E3C:5745</text>'
    b += f'<text x="239" y="138" fill="{MUTED}" font-size="6.8" text-anchor="middle">OK to Reboot Bootloader</text>'
    b += footer("◀▶ Select   OK Execute   ↩ Back   ⌂ Home")
    return svg_wrap(b, "EL15 Diagnostics and DFU")


def screen_fault_ovp() -> str:
    b = top_bar("CC", GREEN, load_on=False, fault=True, temp="36.4°C")
    b += f'<rect x="10" y="28" width="300" height="118" rx="7" fill="{RED_BG}" stroke="{RED}" stroke-width="2.2"/>'
    b += f'<rect x="10" y="28" width="300" height="26" rx="6" fill="{RED}"/>'
    b += f'<text x="160" y="45" fill="#fff" font-size="11.5" font-weight="700" text-anchor="middle">⚠ PROTECTION TRIPPED — LOAD OFF</text>'
    b += f'<text x="160" y="76" fill="#fecaca" font-size="18" font-weight="700" text-anchor="middle">OVP  OVER-VOLTAGE</text>'
    b += f'<text x="160" y="99" fill="{TEXT}" font-size="13" font-weight="700" text-anchor="middle">65.12 V  &gt;  62.00 V limit</text>'
    b += f'<text x="160" y="119" fill="#fca5a5" font-size="8.5" text-anchor="middle">Gate latched OFF · QUES bit 0 set</text>'
    b += f'<text x="160" y="136" fill="{TEXT}" font-size="8.5" font-weight="700" text-anchor="middle">Press OK to Clear (once V &lt; 62.0 V)</text>'
    b += footer("OK / INP:PROT:CLE Acknowledge   ·   LOAD ON Blocked Until Safe")
    return svg_wrap(b, "EL15 OVP Fault Overlay")


SCREENS = [
    ("home_cc",      "HOME · CC (Active)",     screen_home_cc),
    ("home_batt",    "HOME · Battery Test",    screen_home_batt),
    ("home_dcr",     "HOME · DCR Test",        screen_home_dcr),
    ("menu_grid",    "MENU · 2×4 Icon Grid",   screen_menu_grid),
    ("mode_select",  "MODE · Selector",        screen_mode_select),
    ("protect_cfg",  "PROTECT · Limits",       screen_protect),
    ("graphs_vip",   "GRAPHS · Live V/I/P",    screen_graphs),
    ("comm_cfg",     "COMM · USB/BLE/SPP",     screen_comm),
    ("diag_info",    "DIAG · Info & DFU",      screen_diag),
    ("fault_ovp",    "FAULT · OVP Overlay",    screen_fault_ovp),
]


def build_gallery() -> str:
    cards = []
    for name, label, _ in SCREENS:
        cards.append(
            f'<div class="device" data-screen="{name}">'
            f'  <div class="dev-title">{label}</div>'
            f'  <div class="bezel">'
            f'    <div class="lcd"><img src="{name}.svg" alt="{label}" width="320" height="170"></div>'
            f'    <div class="keypad" title="Actual EL15 9-button physical keypad (NON-TOUCH LCD)">'
            f'      <div class="k">⚙</div><div class="k up">▲</div><div class="k">⌂</div>'
            f'      <div class="k">◀</div><div class="k ok">OK</div><div class="k">▶</div>'
            f'      <div class="k">↩</div><div class="k dn">▼</div><div class="k pwr">⏻</div>'
            f'    </div>'
            f'  </div>'
            f'</div>'
        )
    return f"""<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Alientek EL15 — Full-Color 320×170 UI Mockups</title>
<style>
  * {{ box-sizing: border-box; font-family: -apple-system, BlinkMacSystemFont, 'Segoe UI', sans-serif; }}
  body {{ margin: 0; background: #0a0d12; color: #e6edf3; padding: 20px; }}
  header {{ max-width: 1180px; margin: 0 auto 18px; display: flex; flex-wrap: wrap; justify-content: space-between; align-items: center; gap: 12px; }}
  h1 {{ margin: 0; font-size: 18px; }}
  .sub {{ color: #8b949e; font-size: 12.5px; margin-top: 4px; }}
  .controls button {{ background: #1e293b; color: #e6edf3; border: 1px solid #334155; padding: 7px 12px; border-radius: 6px; cursor: pointer; font-size: 12.5px; }}
  .controls button.on {{ background: #0284c7; border-color: #38bdf8; }}
  .grid {{ max-width: 1180px; margin: 0 auto; display: grid; grid-template-columns: repeat(auto-fit, minmax(360px, 1fr)); gap: 18px; }}
  .device {{ background: #11161d; border: 1px solid #26303c; border-radius: 12px; padding: 12px; }}
  .dev-title {{ font-size: 12px; font-weight: 700; color: #94a3b8; margin-bottom: 8px; letter-spacing: .3px; }}
  .bezel {{ background: #1c2128; border: 2px solid #373e47; border-radius: 10px; padding: 10px; display: flex; flex-direction: column; align-items: center; gap: 10px; }}
  .lcd {{ width: 320px; height: 170px; border: 1px solid #000; border-radius: 3px; overflow: hidden; box-shadow: inset 0 0 8px rgba(0,0,0,.6); }}
  .lcd img {{ display: block; width: 320px; height: 170px; }}
  .keypad {{ display: grid; grid-template-columns: repeat(3, 38px); gap: 6px; background: #12161c; border: 1px solid #2d333b; padding: 8px 14px; border-radius: 10px; }}
  .k {{ height: 28px; border-radius: 14px; background: #22272e; border: 1px solid #444c56; color: #cdd9e5; display: flex; align-items: center; justify-content: center; font-size: 12px; font-weight: 700; }}
  .k.ok {{ background: #1f6feb; border-color: #58a6ff; color: #fff; }}
  .k.pwr {{ background: #238636; border-color: #3fb950; color: #fff; }}
  body.hints .keypad {{ outline: 2px dashed #38bdf8; outline-offset: 3px; }}
  body.hints .lcd {{ outline: 2px dashed #f59e0b; outline-offset: 2px; }}
  .note {{ max-width: 1180px; margin: 18px auto 0; background: #17202b; border: 1px solid #2c3e55; border-radius: 8px; padding: 10px 14px; font-size: 12px; color: #cbd5e1; }}
</style>
</head>
<body>
<header>
  <div>
    <h1>Alientek EL15 Open Firmware — Full-Color 320×170 IPS Mockups</h1>
    <div class="sub">Pixel-accurate 1.9" IPS LCD (320×170 px, <b>NON-TOUCH</b>) · Real 9-button physical keypad (⚙ ⌂ ↩ ⏻ + ▲▼◀▶ OK)</div>
  </div>
  <div class="controls">
    <button id="btnHints">Show Hardware Input Bounds</button>
    <button id="btnZoom">2× Scale</button>
  </div>
</header>
<div class="grid">
  {''.join(cards)}
</div>
<div class="note">
  <b>Hardware Fidelity Note:</b> Per <i>EL15 User Manual V1.3</i> §2.1–2.2, the EL15 uses a <b>non-touch</b> 1.9" 320×170 IPS display and <b>9 physical buttons</b> (no rotary encoder). All navigation is designed strictly for <code>▲▼◀▶</code>, <code>OK</code>, <code>↩</code>, <code>⌂</code>, <code>⚙</code>, and <code>⏻</code> (hold <code>⏻</code> to lock/unlock keys; hold <code>⚙</code> on USB plug-in for DFU).
</div>
<script>
  document.getElementById('btnHints').onclick = function() {{
    document.body.classList.toggle('hints');
    this.classList.toggle('on');
  }};
  let z = false;
  document.getElementById('btnZoom').onclick = function() {{
    z = !z;
    this.classList.toggle('on', z);
    document.querySelectorAll('.lcd, .lcd img').forEach(el => {{
      el.style.width = z ? '480px' : '320px';
      el.style.height = z ? '255px' : '170px';
    }});
  }};
</script>
</body>
</html>
"""


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    for name, _, fn in SCREENS:
        p = OUT / f"{name}.svg"
        p.write_text(fn(), encoding="utf-8")
        print(f"Wrote {p}")
    idx = OUT / "index.html"
    idx.write_text(build_gallery(), encoding="utf-8")
    print(f"Wrote {idx}")


if __name__ == "__main__":
    main()
