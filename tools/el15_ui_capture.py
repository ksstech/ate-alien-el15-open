#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Automated hands-free EL15 microscope / camera UI capture tool.

Drives the EL15 through all 16 UI screens, modal popovers, overlays, and states
via boot-locked SCPI commands (SYST:DIAG ON -> DIAG:KEY / DIAG:FAUL) so the unit
never moves under the microscope, capturing lossless PNG photos via ffmpeg
(AVFoundation/V4L2) or prompting for manual shutter capture.
"""
import argparse
import glob
import os
import subprocess
import sys
import termios
import time


KEY_GEAR  = 0
KEY_UP    = 1
KEY_HOME  = 2
KEY_LEFT  = 3
KEY_OK    = 4
KEY_RIGHT = 5
KEY_BACK  = 6
KEY_DOWN  = 7
KEY_POWER = 8

HOLD_GEAR  = 10
HOLD_HOME  = 12
HOLD_POWER = 18


class El15Serial:
    def __init__(self, port: str, timeout_s: float = 1.5):
        self.port = port
        self.timeout_s = timeout_s
        self.fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        attrs = termios.tcgetattr(self.fd)
        attrs[0] = 0  # iflag
        attrs[1] = 0  # oflag
        attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        attrs[3] = 0  # lflag (raw)
        attrs[4] = termios.B115200
        attrs[5] = termios.B115200
        termios.tcsetattr(self.fd, termios.TCSANOW, attrs)
        time.sleep(0.05)
        self._drain()

    def _drain(self) -> None:
        while True:
            try:
                data = os.read(self.fd, 4096)
                if not data:
                    break
            except BlockingIOError:
                break

    def write(self, cmd: str) -> None:
        os.write(self.fd, (cmd.strip() + "\n").encode("ascii"))

    def query(self, cmd: str) -> str:
        self._drain()
        self.write(cmd)
        buf = bytearray()
        deadline = time.monotonic() + self.timeout_s
        while time.monotonic() < deadline:
            try:
                chunk = os.read(self.fd, 1024)
                if chunk:
                    buf.extend(chunk)
                    if b"\n" in buf:
                        break
            except BlockingIOError:
                time.sleep(0.01)
        return buf.decode("utf-8", errors="replace").strip()

    def key(self, code: int, settle_s: float = 0.14) -> None:
        self.write(f"DIAG:KEY {code}")
        time.sleep(settle_s)

    def keys(self, codes, settle_s: float = 0.14) -> None:
        for c in codes:
            self.key(c, settle_s=settle_s)

    def close(self) -> None:
        os.close(self.fd)


def detect_port() -> str:
    for pattern in ("/dev/cu.usbmodemEL15*", "/dev/cu.usbmodem*", "/dev/ttyACM*"):
        hits = sorted(glob.glob(pattern))
        if hits:
            return hits[0]
    raise RuntimeError("No EL15 USB-CDC port found (pass --port)")


def capture_frame(out_path: str, camera: str, size: str, fps: int,
                  hflip: bool, vflip: bool, crop: str) -> None:
    if camera == "manual":
        input(f"  -> Capture photo for {os.path.basename(out_path)}, then press [Enter]...")
        return

    filters = []
    if hflip:
        filters.append("hflip")
    if vflip:
        filters.append("vflip")
    if crop:
        filters.append(f"crop={crop}")
    filters.append("select=eq(n\\,4)")

    cmd = [
        "ffmpeg", "-y", "-hide_banner", "-loglevel", "error",
        "-f", "avfoundation",
        "-pixel_format", "uyvy422",
        "-framerate", str(fps),
        "-video_size", size,
        "-i", camera,
        "-vf", ",".join(filters),
        "-fps_mode", "vfr",
        "-frames:v", "1",
        "-update", "1",
        out_path,
    ]
    subprocess.run(cmd, check=True)


def run_sequence(dev: El15Serial, out_dir: str, args) -> None:
    os.makedirs(out_dir, exist_ok=True)
    idn = dev.query("*IDN?")
    print(f"Connected: {idn}")
    dev.write("*CLS")
    dev.write("INP OFF")
    dev.write("SYST:DIAG ON")
    time.sleep(0.1)
    orig_brig = dev.query("DISP:BRIG?")
    if args.brig > 0:
        dev.write(f"DISP:BRIG {args.brig}")
        time.sleep(0.15)

    def snap(tag: str, desc: str, extra_wait: float = 0.22) -> None:
        time.sleep(extra_wait)
        path = os.path.join(out_dir, f"{tag}.png")
        print(f"[{tag}] {desc}")
        capture_frame(path, args.camera, args.size, args.fps, args.hflip, args.vflip, args.crop)

    def scr(scr_id: int, settle_s: float = 0.16) -> None:
        dev.write(f"DIAG:SCR {scr_id}")
        time.sleep(settle_s)

    try:
        # 01 & 02: MAIN (Standby passive voltmeter) Focus 0 & Focus 1
        scr(0)
        snap("01_main_focus0", "MAIN standby — Passive voltmeter + Focus 0 (PROF)")
        dev.key(KEY_DOWN)
        snap("02_main_focus1", "MAIN standby — Focus 1 (OxP summary)")

        # 03: MENU 2x4 icon tile grid
        scr(6)
        snap("03_menu", "MENU — 2x4 icon tile grid (Focus 0: MODE)")

        # 04: MODE selector
        scr(1)
        snap("04_mode", "MODE selector — Persisted profile banner + 6 mode rows")

        # 05: LOAD (CC)
        dev.write("FUNC CURR")
        scr(2)
        snap("05_load_cc", "LOAD (CC) — 3 hero cards + Focus 0 SET (CC) + PLOT + OxP")

        # 06: LOAD (CV) with explicit red/amber OxP conflict warning
        dev.write("VOLT:PROT 25.0")
        dev.write("VOLT 60.0")
        dev.write("FUNC VOLT")
        scr(2)
        snap("06_load_cv_conflict", "LOAD (CV) — Active red/amber SET > OVP! conflict state")
        dev.write("VOLT:PROT 62.0")

        # 07: LOAD (CR)
        dev.write("FUNC RES")
        scr(2)
        snap("07_load_cr", "LOAD (CR) — Constant resistance mode & Ohm glyph")

        # 08: LOAD (CP)
        dev.write("FUNC POW")
        scr(2)
        snap("08_load_cp", "LOAD (CP) — Constant power mode")
        dev.write("FUNC CURR")

        # 09: BATT
        scr(4)
        snap("09_batt", "BATT — Dual hero cards + Ah/Wh/Time bar + 4 focusable cards")

        # 10: DCR
        scr(7)
        snap("10_dcr", "DCR — DC internal resistance hero + I1/I2/RUN cards")

        # 11 & 12: PLOT (LIVE and HOLD with crosshair & exact-value popup)
        scr(3)
        snap("11_plot_live", "PLOT (LIVE) — Grid, axis labels, V/I traces, live footer", extra_wait=0.35)
        dev.keys([KEY_OK, KEY_LEFT, KEY_LEFT, KEY_LEFT])
        snap("12_plot_hold", "PLOT (HOLD) — Frozen trace + crosshair + exact-value popup")
        dev.key(KEY_BACK)  # Return to LIVE

        # 13: PROT
        scr(8)
        snap("13_prot", "PROTECT — 6 rows (OVP, OCP, OPP, OTP, UVP, Clear)")

        # 14 & 15: PROFILES (LOAD and EDIT)
        scr(11)
        snap("14_profiles_load", "PROFILES (LOAD) — 8-slot list with LOAD pill active")
        dev.key(KEY_RIGHT)
        snap("15_profiles_edit", "PROFILES (EDIT) — 8-slot list with EDIT pill active")

        # 16: PROF_EDIT
        scr(13)
        snap("16_prof_edit", "PROF_EDIT — Direct 9-field profile editor")

        # 17: COMM
        scr(9)
        snap("17_comm", "COMM — USB-C, BLE Radio, BT Profile, BT Name, Failsafe, Sense")

        # 18: SYSTEM
        scr(12)
        snap("18_system", "SYSTEM — Brightness, Dim, Saver, Buzzer, Boot, *RST")

        # 19: DIAG
        scr(10)
        snap("19_diag", "DIAG — HW2.0 + serial info card + 3 action cards")

        # 20: SCPI_HELP 3x3 matrix
        scr(14)
        snap("20_scpi_help", "SCPI_HELP — 3x3 categorized SCPI topic matrix")

        # 21: SCPI_TOPIC scrollable viewer
        scr(15)
        snap("21_scpi_topic", "SCPI_TOPIC — Color-styled scrollable topic viewer")

        # 22: Digit-Edit Popover (on LOAD CC Focus 0)
        scr(2)
        dev.key(KEY_OK)
        snap("22_popover_num", "Digit-Edit Popover — Numeric setpoint editor")
        dev.key(KEY_BACK)

        # 23: Text-Edit Popover (on PROF_EDIT field 0 Name)
        scr(13)
        dev.key(KEY_OK)
        snap("23_popover_text", "Text-Edit Popover — 14-char profile name editor")
        dev.key(KEY_BACK)

        # 24a & 24b: Context Help Page 1 (focus-linked on MENU) and Page 2 (global keys)
        scr(6)
        dev.key(HOLD_GEAR)
        snap("24a_help_page1", "Context Help Page 1 — ISO 9241-13 focus-linked card")
        dev.key(KEY_RIGHT)
        snap("24b_help_page2", "Context Help Page 2 — Global hard keys & SCPI ref")
        dev.key(KEY_BACK)

        # 25a: Latched FAULT modal (safe simulated OVP via DIAG:FAUL 1)
        dev.write("DIAG:FAUL 1")
        snap("25a_fault_ovp", "FAULT modal — Latched OVP red overlay (simulated safe)")
        dev.write("DIAG:FAUL 0")
        time.sleep(0.15)

        # 25b: Keypad Lock (LCK) + amber footer toast
        scr(2)
        dev.key(HOLD_POWER)
        snap("25b_lck_toast", "Keypad Lock — Top-bar LCK badge + amber footer toast")
        dev.key(HOLD_POWER)

        scr(2)
        err = dev.query("SYST:ERR?")
        print(f"Capture complete! SYST:ERR? -> {err}")
    finally:
        dev.write("DIAG:FAUL 0")
        if orig_brig.isdigit():
            dev.write(f"DISP:BRIG {orig_brig}")
        dev.write("SYST:DIAG OFF")


def main() -> int:
    ap = argparse.ArgumentParser(description="Capture all EL15 UI screens via SCPI + camera.")
    ap.add_argument("--port", default="", help="EL15 USB-CDC serial port (auto-detected if omitted)")
    ap.add_argument("--out", default="ui_capture", help="Output PNG directory")
    ap.add_argument("--camera", default="VMS800S:none", help="AVFoundation camera name/index (e.g. 'VMS800S:none') or 'manual'")
    ap.add_argument("--size", default="1920x1080", help="Capture resolution (default 1920x1080)")
    ap.add_argument("--fps", type=int, default=30, help="Camera frame rate (default 30)")
    ap.add_argument("--hflip", action="store_true", help="Horizontally un-mirror camera image")
    ap.add_argument("--vflip", action="store_true", help="Vertically flip camera image")
    ap.add_argument("--crop", default="", help="Optional ffmpeg crop filter W:H:X:Y")
    ap.add_argument("--brig", type=int, default=6, help="EL15 DISP:BRIG during shoot (1..10, 0=keep current)")
    args = ap.parse_args()

    port = args.port or detect_port()
    dev = El15Serial(port)
    try:
        run_sequence(dev, args.out, args)
    finally:
        dev.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
