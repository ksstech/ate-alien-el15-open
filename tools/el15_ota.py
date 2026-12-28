#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""el15_ota.py — Cross-platform SCPI OTA uploader for Alientek EL15 over USB-C CDC.

Uses zero external dependencies on macOS/Linux (POSIX termios) and falls back
to pyserial (`pip install pyserial`) on Windows.
"""

from __future__ import annotations

import argparse
import glob
import os
import struct
import sys
import time
import zlib

EL15_OTA_MAX_BYTES = 124 * 1024
EL15_OTA_HDR_OFFSET = 0x184
EL15_OTA_MIN_BYTES = EL15_OTA_HDR_OFFSET + 16
EL15_OTA_MAGIC = 0x35314C45  # "EL15"
EL15_OTA_BOARD_ID = 0x0307
EL15_OTA_IMG_APP = 0x0001

try:
    import select
    import termios

    _HAS_TERMIOS = True
except ImportError:
    _HAS_TERMIOS = False

EL15_CDC_VID = 0x1209
EL15_CDC_PID = 0xE115


class _PosixCdcPort:
    def __init__(self, port: str):
        self.fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        attrs = termios.tcgetattr(self.fd)
        attrs[0] = attrs[1] = attrs[3] = 0
        attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        attrs[4] = attrs[5] = termios.B115200
        termios.tcsetattr(self.fd, termios.TCSANOW, attrs)
        time.sleep(0.05)
        while select.select([self.fd], [], [], 0.02)[0]:
            if not os.read(self.fd, 512):
                break

    def send_cmd(self, cmd: str) -> None:
        data = (cmd + "\n").encode("ascii")
        off = 0
        while off < len(data):
            try:
                off += os.write(self.fd, data[off:])
            except BlockingIOError:
                select.select([], [self.fd], [], 0.1)

    def query(self, cmd: str, timeout: float = 2.0) -> str:
        self.send_cmd(cmd)
        buf = b""
        t0 = time.monotonic()
        while time.monotonic() - t0 < timeout:
            r, _, _ = select.select([self.fd], [], [], 0.05)
            if r:
                chunk = os.read(self.fd, 512)
                if chunk:
                    buf += chunk
                    if b"\n" in buf:
                        break
        return buf.decode(errors="replace").strip()

    def close(self) -> None:
        if self.fd >= 0:
            os.close(self.fd)
            self.fd = -1


class _PySerialCdcPort:
    def __init__(self, port: str):
        try:
            import serial  # type: ignore
        except ImportError as exc:
            raise SystemExit(
                "Windows OTA support requires pyserial. Install with: pip install pyserial"
            ) from exc
        self.ser = serial.Serial(port, baudrate=115200, timeout=0.05, write_timeout=2.0)
        time.sleep(0.05)
        self.ser.reset_input_buffer()

    def send_cmd(self, cmd: str) -> None:
        self.ser.write((cmd + "\n").encode("ascii"))
        self.ser.flush()

    def query(self, cmd: str, timeout: float = 2.0) -> str:
        self.send_cmd(cmd)
        buf = b""
        t0 = time.monotonic()
        while time.monotonic() - t0 < timeout:
            chunk = self.ser.read(512)
            if chunk:
                buf += chunk
                if b"\n" in buf:
                    break
        return buf.decode(errors="replace").strip()

    def close(self) -> None:
        if getattr(self, "ser", None) is not None and self.ser.is_open:
            self.ser.close()


def open_cdc(port: str):
    if _HAS_TERMIOS:
        return _PosixCdcPort(port)
    return _PySerialCdcPort(port)


def find_port(explicit: str | None) -> str:
    if explicit:
        return explicit
    if _HAS_TERMIOS:
        for pattern in (
            "/dev/cu.usbmodemEL15*",
            "/dev/cu.usbmodem*",
            "/dev/serial/by-id/*EL15*",
            "/dev/ttyACM*",
        ):
            ports = sorted(glob.glob(pattern))
            if ports:
                return ports[0]
        raise SystemExit("No EL15 USB-CDC port found (pass -p /dev/cu.usbmodem* or /dev/ttyACM0)")
    try:
        from serial.tools import list_ports  # type: ignore
    except ImportError as exc:
        raise SystemExit(
            "Pass -p COMx or install pyserial (`pip install pyserial`) for Windows auto-detection."
        ) from exc
    for info in list_ports.comports():
        if info.vid == EL15_CDC_VID and info.pid == EL15_CDC_PID:
            return info.device
    raise SystemExit("No EL15 USB-CDC COM port (1209:E115) found (pass -p COMx)")


def wait_for_port(port: str, timeout_s: float = 8.0):
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        if _HAS_TERMIOS:
            if os.path.exists(port):
                try:
                    return open_cdc(port)
                except OSError:
                    pass
        else:
            try:
                return open_cdc(port)
            except Exception:
                pass
        time.sleep(0.25)
    return None


def validate_local_image(img: bytes) -> None:
    """Pre-validate binary size, Cortex-M4F vectors, and 16 B EL15 app header (D-01/D-05)."""
    if len(img) < EL15_OTA_MIN_BYTES or len(img) > EL15_OTA_MAX_BYTES:
        raise SystemExit(
            f"Invalid firmware image size: {len(img)} B (expected {EL15_OTA_MIN_BYTES}..{EL15_OTA_MAX_BYTES} B)"
        )
    msp, reset = struct.unpack_from("<II", img, 0)
    if not (0x20000400 <= msp <= 0x20038000):
        raise SystemExit(f"Invalid MSP vector 0x{msp:08X} (expected AT32F403A SRAM)")
    if (reset & 1) == 0 or not (0x08001001 <= reset < 0x08001000 + EL15_OTA_MAX_BYTES):
        raise SystemExit(f"Invalid Reset vector 0x{reset:08X} (expected 124 KiB ZW slot)")
    magic, board_id, img_type, _ver, _flags, _res = struct.unpack_from("<IHHHHI", img, EL15_OTA_HDR_OFFSET)
    if magic != EL15_OTA_MAGIC or board_id != EL15_OTA_BOARD_ID or img_type != EL15_OTA_IMG_APP:
        raise SystemExit(
            f"Missing/invalid EL15 app marker at 0x{EL15_OTA_HDR_OFFSET:X} "
            f"(magic=0x{magic:08X} board=0x{board_id:04X} type=0x{img_type:04X})"
        )


def main() -> int:
    ap = argparse.ArgumentParser(description="Flash EL15 open firmware via SCPI OTA over USB-C CDC")
    ap.add_argument("bin_file", help="Path to raw firmware binary (e.g. build/el15_open.bin)")
    ap.add_argument(
        "-p",
        "--port",
        help="Serial port (auto-detects macOS /dev/cu.usbmodemEL15*, Linux /dev/ttyACM*, Windows 1209:E115 COMx)",
    )
    ap.add_argument("--chunk", type=int, default=128, help="Binary bytes per SYST:OTA:DATA command (default 128)")
    args = ap.parse_args()

    with open(args.bin_file, "rb") as fh:
        img = fh.read()
    validate_local_image(img)
    crc = zlib.crc32(img) & 0xFFFFFFFF
    port = find_port(args.port)
    print(f"Target: {port}")
    print(f"Image : {args.bin_file} ({len(img):,} B, CRC32={crc:08X})")

    cdc = open_cdc(port)
    committed = False
    try:
        idn = cdc.query("*IDN?")
        print(f"Before: {idn}")
        cdc.send_cmd("*CLS")
        cdc.send_cmd("SYST:DIAG ON")
        cdc.send_cmd(f'SYST:OTA:BEG {len(img)},"{crc:08X}"')
        err = cdc.query("SYST:ERR?")
        if not err.startswith("0,"):
            raise SystemExit(f"OTA begin failed: {err}")

        sent = 0
        t0 = time.monotonic()
        while sent < len(img):
            part = img[sent : sent + args.chunk]
            cdc.send_cmd(f'SYST:OTA:DATA "{part.hex()}"')
            sent += len(part)
            # Ack every 2 chunks (~550 B in flight < 1024 B USB RX ring) so LittleFS writes never overrun
            if (sent % (args.chunk * 2)) == 0 or sent == len(img):
                pos = cdc.query("SYST:OTA:POS?", timeout=5.0)
                if pos != str(sent):
                    err = cdc.query("SYST:ERR?")
                    raise SystemExit(f"OTA position mismatch: expected {sent}, got {pos!r} (err={err})")
                pct = 100.0 * sent / len(img)
                sys.stdout.write(f"\rStaging: {sent:,}/{len(img):,} B ({pct:5.1f}%)")
                sys.stdout.flush()
        print(f"\nStaged in {time.monotonic() - t0:.2f} s. Verifying...")

        ver = cdc.query("SYST:OTA:VER?", timeout=5.0)
        if ver != "1":
            raise SystemExit(f"OTA verify failed: {ver!r} (err={cdc.query('SYST:ERR?')})")
        print("Verified OK! Committing from SRAM and rebooting...")
        cdc.send_cmd("SYST:OTA:COMM")
        committed = True
        time.sleep(0.25)  # Allow USB-CDC TX flush before closing port
    finally:
        if not committed:
            try:
                cdc.send_cmd("SYST:OTA:ABOR")
                cdc.send_cmd("SYST:DIAG OFF")
            except Exception:
                pass
        cdc.close()

    time.sleep(2.5)
    cdc = wait_for_port(port, timeout_s=8.0)
    if cdc is None:
        print("Warning: port did not re-appear yet.")
        return 1
    try:
        print(f"After : {cdc.query('*IDN?')}")
        print(f"Err   : {cdc.query('SYST:ERR?')}")
    finally:
        cdc.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
