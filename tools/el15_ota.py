#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""el15_ota.py — Zero-dependency SCPI OTA uploader for Alientek EL15 over USB-C CDC."""

import argparse
import glob
import os
import select
import sys
import termios
import time
import zlib


def open_cdc(port: str) -> int:
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    attrs = termios.tcgetattr(fd)
    attrs[0] = attrs[1] = attrs[3] = 0
    attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
    attrs[4] = attrs[5] = termios.B115200
    termios.tcsetattr(fd, termios.TCSANOW, attrs)
    time.sleep(0.05)
    # Drain stale input
    while select.select([fd], [], [], 0.02)[0]:
        if not os.read(fd, 512):
            break
    return fd


def send_cmd(fd: int, cmd: str) -> None:
    data = (cmd + "\n").encode("ascii")
    off = 0
    while off < len(data):
        try:
            n = os.write(fd, data[off:])
            off += n
        except BlockingIOError:
            select.select([], [fd], [], 0.1)


def query(fd: int, cmd: str, timeout: float = 2.0) -> str:
    send_cmd(fd, cmd)
    buf = b""
    t0 = time.time()
    while time.time() - t0 < timeout:
        r, _, _ = select.select([fd], [], [], 0.05)
        if r:
            chunk = os.read(fd, 512)
            if chunk:
                buf += chunk
                if b"\n" in buf:
                    break
    return buf.decode(errors="replace").strip()


def find_port(explicit: str | None) -> str:
    if explicit:
        return explicit
    ports = sorted(glob.glob("/dev/cu.usbmodemEL15*")) or sorted(glob.glob("/dev/cu.usbmodem*"))
    if not ports:
        raise SystemExit("No /dev/cu.usbmodem* port found")
    return ports[0]


def main() -> int:
    ap = argparse.ArgumentParser(description="Flash EL15 open firmware via SCPI OTA over USB-C CDC")
    ap.add_argument("bin_file", help="Path to raw firmware binary (e.g. build/el15_open.bin)")
    ap.add_argument("-p", "--port", help="Serial port (auto-detects /dev/cu.usbmodemEL15*)")
    ap.add_argument("--chunk", type=int, default=128, help="Binary bytes per SYST:OTA:DATA command (default 128)")
    args = ap.parse_args()

    img = open(args.bin_file, "rb").read()
    crc = zlib.crc32(img) & 0xFFFFFFFF
    port = find_port(args.port)
    print(f"Target: {port}")
    print(f"Image : {args.bin_file} ({len(img):,} B, CRC32={crc:08X})")

    fd = open_cdc(port)
    try:
        idn = query(fd, "*IDN?")
        print(f"Before: {idn}")
        send_cmd(fd, "SYST:DIAG ON")
        send_cmd(fd, f'SYST:OTA:BEG {len(img)},"{crc:08X}"')
        err = query(fd, "SYST:ERR?")
        if not err.startswith("0,"):
            raise SystemExit(f"OTA begin failed: {err}")

        sent = 0
        t0 = time.time()
        while sent < len(img):
            part = img[sent : sent + args.chunk]
            send_cmd(fd, f'SYST:OTA:DATA "{part.hex()}"')
            sent += len(part)
            # Ack every 2 chunks (~550 B in flight < 1024 B USB RX ring) so LittleFS writes never overrun
            if (sent % (args.chunk * 2)) == 0 or sent == len(img):
                pos = query(fd, "SYST:OTA:POS?", timeout=5.0)
                if pos != str(sent):
                    err = query(fd, "SYST:ERR?")
                    raise SystemExit(f"OTA position mismatch: expected {sent}, got {pos!r} (err={err})")
                pct = 100.0 * sent / len(img)
                sys.stdout.write(f"\rStaging: {sent:,}/{len(img):,} B ({pct:5.1f}%)")
                sys.stdout.flush()
        print(f"\nStaged in {time.time() - t0:.2f} s. Verifying...")

        ver = query(fd, "SYST:OTA:VER?", timeout=5.0)
        if ver != "1":
            raise SystemExit(f"OTA verify failed: {ver!r} (err={query(fd, 'SYST:ERR?')})")
        print("Verified OK! Committing from SRAM and rebooting...")
        send_cmd(fd, "SYST:OTA:COMM")
        time.sleep(0.25)  # Allow VirtualHere/USB-CDC TX flush before closing fd
    finally:
        os.close(fd)

    time.sleep(2.5)
    for _ in range(30):
        if os.path.exists(port):
            break
        time.sleep(0.2)
    if not os.path.exists(port):
        print("Warning: port did not re-appear yet.")
        return 1
    fd = open_cdc(port)
    try:
        print(f"After : {query(fd, '*IDN?')}")
        print(f"Err   : {query(fd, 'SYST:ERR?')}")
    finally:
        os.close(fd)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
