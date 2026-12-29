#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""el15_web_upload.py — Pack and upload gzipped WebBLE console to EL15 LittleFS (SYST:WEB:*).

Supports macOS/Linux USB-CDC (POSIX termios), Windows USB-CDC (pyserial),
local simulator TCP (--tcp host:port), and offline build packing (--pack-only).
"""

from __future__ import annotations

import argparse
import gzip
import os
import socket
import sys
import time
import zlib

# Reuse cross-platform CDC transport & auto-discovery from el15_ota.py
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from el15_ota import find_port, open_cdc  # noqa: E402

EL15_WEB_MAX_BYTES = 65536
EL15_WEB_CHUNK_BYTES = 160  # 320 hex chars, safely below scpiLINE_MAX = 512


class _TcpScpiPort:
    def __init__(self, host: str, port: int):
        self.sock = socket.create_connection((host, port), timeout=3.0)
        self.sock.settimeout(2.5)
        self._buf = b""

    def send_cmd(self, cmd: str) -> None:
        self.sock.sendall((cmd + "\n").encode("ascii"))

    def query(self, cmd: str, timeout: float = 2.0) -> str:
        self.sock.settimeout(timeout)
        self.send_cmd(cmd)
        while b"\n" not in self._buf:
            chunk = self.sock.recv(1024)
            if not chunk:
                break
            self._buf += chunk
        line, _, rest = self._buf.partition(b"\n")
        self._buf = rest
        return line.decode("ascii", errors="replace").strip()

    def close(self) -> None:
        self.sock.close()


def pack_console(html_path: str, out_gz: str | None = None) -> tuple[bytes, int]:
    raw = open(html_path, "rb").read()
    gz = gzip.compress(raw, compresslevel=9, mtime=0)
    if len(gz) == 0 or len(gz) > EL15_WEB_MAX_BYTES:
        raise SystemExit(f"ERROR: gzipped bundle {len(gz)} B exceeds {EL15_WEB_MAX_BYTES} B limit")
    crc = zlib.crc32(gz) & 0xFFFFFFFF
    if out_gz:
        os.makedirs(os.path.dirname(os.path.abspath(out_gz)), exist_ok=True)
        with open(out_gz, "wb") as f:
            f.write(gz)
    return gz, crc


def open_transport(args: argparse.Namespace):
    if args.tcp:
        host, port_s = args.tcp.rsplit(":", 1)
        return _TcpScpiPort(host, int(port_s)), f"tcp://{host}:{port_s}"
    port = find_port(args.port)
    return open_cdc(port), port


def main() -> int:
    ap = argparse.ArgumentParser(description="Pack & upload WebBLE console bundle to EL15 LittleFS")
    ap.add_argument("html_file", nargs="?", default="web/console.html", help="Path to standalone console HTML")
    ap.add_argument("-p", "--port", help="Explicit USB-CDC serial port")
    ap.add_argument("--tcp", help="Connect to host SCPI-RAW simulator (host:port) instead of USB-CDC")
    ap.add_argument("--pack-only", metavar="OUT_GZ", help="Only compress HTML to OUT_GZ and print size/CRC32")
    ap.add_argument("--clear", action="store_true", help="Remove /web/app.gz from EL15 LittleFS")
    ap.add_argument("--chunk", type=int, default=EL15_WEB_CHUNK_BYTES, help="Bytes per SYST:WEB:DATA chunk (max 192)")
    args = ap.parse_args()

    if args.pack_only:
        gz, crc = pack_console(args.html_file, args.pack_only)
        print(f"Packed {args.html_file} -> {args.pack_only}: {len(gz):,} B ({len(gz)/1024:.2f} KiB), CRC32={crc:08X}")
        return 0

    if args.chunk < 16 or args.chunk > 192:
        raise SystemExit("ERROR: --chunk must be 16..192")

    link, desc = open_transport(args)
    try:
        idn = link.query("*IDN?")
        print(f"Port  : {desc}")
        print(f"Target: {idn}")
        if not idn.startswith("ALIENTEK,EL15-OPEN"):
            raise SystemExit(f"ERROR: unexpected *IDN? reply: {idn!r}")

        link.send_cmd("INP OFF")
        link.send_cmd("*CLS")
        link.send_cmd("SYST:DIAG ON")
        if link.query("SYST:DIAG?") != "1":
            raise SystemExit("ERROR: failed to unlock SYST:DIAG ON (must use USB-CDC)")

        if args.clear:
            link.send_cmd('SYST:WEB:BEG 0,"0"')
            err = link.query("SYST:ERR?")
            info = link.query("SYST:WEB:INFO?")
            print(f"Cleared -> INFO={info} | ERR={err}")
            if not err.startswith("0,"):
                return 1
            return 0

        gz, crc = pack_console(args.html_file)
        print(f"Bundle: {args.html_file} -> {len(gz):,} B gzip ({len(gz)/1024:.2f} KiB), CRC32={crc:08X}")

        t0 = time.monotonic()
        link.send_cmd(f'SYST:WEB:BEG {len(gz)},"{crc:08X}"')
        err = link.query("SYST:ERR?")
        if not err.startswith("0,"):
            raise SystemExit(f"ERROR: SYST:WEB:BEG failed: {err}")

        off = 0
        chunks = 0
        while off < len(gz):
            blk = gz[off : off + args.chunk]
            link.send_cmd(f'SYST:WEB:DATA "{blk.hex().upper()}"')
            off += len(blk)
            chunks += 1
            if chunks % 8 == 0 or off == len(gz):
                e = link.query("SYST:ERR?")
                if not e.startswith("0,"):
                    raise SystemExit(f"ERROR: SYST:WEB:DATA failed at {off}/{len(gz)}: {e}")

        link.send_cmd("SYST:WEB:FIN")
        err = link.query("SYST:ERR?", timeout=4.0)
        if not err.startswith("0,"):
            raise SystemExit(f"ERROR: SYST:WEB:FIN failed: {err}")
        dt = time.monotonic() - t0

        info = link.query("SYST:WEB:INFO?")
        print(f"Commit: OK in {dt:.2f} s ({len(gz)/dt:,.0f} B/s) | INFO={info}")
        parts = info.split(",")
        if len(parts) < 2 or int(parts[0]) != len(gz) or parts[1].upper() != f"{crc:08X}":
            raise SystemExit(f"ERROR: INFO mismatch: {info!r}")

        # Verify sample head + tail read-back
        head_len = min(64, len(gz))
        got_head = bytes.fromhex(link.query(f"SYST:WEB:READ? 0,{head_len}"))
        tail_off = max(0, len(gz) - 64)
        got_tail = bytes.fromhex(link.query(f"SYST:WEB:READ? {tail_off},64"))
        if got_head != gz[:head_len] or got_tail != gz[tail_off:]:
            raise SystemExit("ERROR: head/tail SYST:WEB:READ? verification mismatch")

        err = link.query("SYST:ERR?")
        print(f"Verify: head/tail read-back OK | ERR={err}")
        if not err.startswith("0,"):
            return 1
        return 0
    finally:
        try:
            link.send_cmd("SYST:DIAG OFF")
            time.sleep(0.05)
        except Exception:
            pass
        link.close()


if __name__ == "__main__":
    raise SystemExit(main())
