#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""
Alientek EL15 Stage 0 verified flash backup client (`tools/el15_backup.py`).

Talks to the minimal read-only `dumper/` image flashed at 0x08001000 to back up:
  1. Flash size register (0x1FFFF7E0)
  2. 96-bit Unique ID   (0x1FFFF7E8)
  3. Option bytes       (0x1FFFF800..0x1FFFF83F)
  4. Stock bootloader   (0x08000000..0x08000FFF, 4 KB)
  5. Upper flash        (0x08020000..end_of_flash: seg2, factory cal, NV config)

Every chunk is CRC32-verified, and a manifest.json with SHA-256 digests is written.
Supports `--mock` so the entire protocol & verification pipeline runs without hardware.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import pathlib
import struct
import sys
import time
import zlib

try:
    import select
    import termios

    _HAS_TERMIOS = True
except ImportError:
    _HAS_TERMIOS = False

DMP_MAGIC_REQ = 0x5A
DMP_MAGIC_RSP = 0xA5
DMP_CMD_INFO = 0x01
DMP_CMD_READ = 0x02
DMP_CMD_REBOOT_DFU = 0x0F
DMP_STATUS_OK = 0x00

AT32_FLASH_BASE = 0x08000000
AT32_BOOT_SIZE = 0x1000
AT32_SEG2_BASE = 0x08020000
CHUNK_SIZE = 512


def pack_req(cmd: int, addr: int = 0, length: int = 0) -> bytes:
    body = struct.pack("<BBIH", DMP_MAGIC_REQ, cmd, addr & 0xFFFFFFFF, length & 0xFFFF)
    crc = zlib.crc32(body) & 0xFFFFFFFF
    return body + struct.pack("<I", crc)


def verify_rsp(raw: bytes) -> tuple[int, int, int, bytes]:
    if len(raw) < 13:
        raise ValueError(f"Short response: {len(raw)} bytes")
    magic, cmd, status, addr, length = struct.unpack_from("<BBBIH", raw, 0)
    if magic != DMP_MAGIC_RSP:
        raise ValueError(f"Bad response magic: 0x{magic:02X}")
    expected_len = 9 + length + 4
    if len(raw) != expected_len:
        raise ValueError(f"Length mismatch: got {len(raw)}, expected {expected_len}")
    payload = raw[9 : 9 + length]
    crc_got = struct.unpack_from("<I", raw, 9 + length)[0]
    crc_exp = zlib.crc32(raw[: 9 + length]) & 0xFFFFFFFF
    if crc_got != crc_exp:
        raise ValueError(f"CRC32 mismatch at 0x{addr:08X}: got 0x{crc_got:08X}, exp 0x{crc_exp:08X}")
    return cmd, status, addr, payload


class MockDumper:
    """In-memory mock AT32F403A flash dumper for hardware-independent verification."""

    def __init__(self, flash_kb: int = 1024):
        self.flash_kb = flash_kb
        self.boot = bytes((i * 13 + 7) & 0xFF for i in range(AT32_BOOT_SIZE))
        self.upper = bytes((i * 29 + 3) & 0xFF for i in range(flash_kb * 1024 - (AT32_SEG2_BASE - AT32_FLASH_BASE)))
        self.uid = bytes.fromhex("0123456789abcdef11223344")
        self.opt = bytes([0xA5, 0x5A]) + b"\xFF" * 62

    def exchange(self, req: bytes) -> bytes:
        magic, cmd, addr, length, crc_got = struct.unpack("<BBIHI", req)
        assert magic == DMP_MAGIC_REQ
        assert (zlib.crc32(req[:-4]) & 0xFFFFFFFF) == crc_got
        if cmd == DMP_CMD_INFO:
            data = struct.pack("<HH", self.flash_kb, 224) + self.uid + self.opt
            status = DMP_STATUS_OK
        elif cmd == DMP_CMD_READ:
            if AT32_FLASH_BASE <= addr and addr + length <= AT32_FLASH_BASE + AT32_BOOT_SIZE:
                off = addr - AT32_FLASH_BASE
                data = self.boot[off : off + length]
                status = DMP_STATUS_OK
            elif AT32_SEG2_BASE <= addr and addr + length <= AT32_FLASH_BASE + self.flash_kb * 1024:
                off = addr - AT32_SEG2_BASE
                data = self.upper[off : off + length]
                status = DMP_STATUS_OK
            else:
                data = b""
                status = 0x02
        elif cmd == DMP_CMD_REBOOT_DFU:
            data = b""
            status = DMP_STATUS_OK
        else:
            data = b""
            status = 0x04
        body = struct.pack("<BBBIH", DMP_MAGIC_RSP, cmd, status, addr, len(data)) + data
        return body + struct.pack("<I", zlib.crc32(body) & 0xFFFFFFFF)


def read_region(transport, start: int, size: int) -> bytes:
    buf = bytearray()
    pos = start
    end = start + size
    while pos < end:
        n = min(CHUNK_SIZE, end - pos)
        rsp = transport.exchange(pack_req(DMP_CMD_READ, pos, n))
        cmd, status, addr, data = verify_rsp(rsp)
        if cmd != DMP_CMD_READ or status != DMP_STATUS_OK or addr != pos or len(data) != n:
            raise RuntimeError(f"Read failed at 0x{pos:08X} (status=0x{status:02X})")
        buf.extend(data)
        pos += n
    return bytes(buf)


def run_backup(transport, out_dir: pathlib.Path) -> dict:
    out_dir.mkdir(parents=True, exist_ok=True)
    cmd, status, _, info = verify_rsp(transport.exchange(pack_req(DMP_CMD_INFO)))
    if cmd != DMP_CMD_INFO or status != DMP_STATUS_OK or len(info) < 80:
        raise RuntimeError("Failed to read device info")

    flash_kb, sram_kb = struct.unpack_from("<HH", info, 0)
    uid = info[4:16]
    opt = info[16:80]

    boot = read_region(transport, AT32_FLASH_BASE, AT32_BOOT_SIZE)
    upper_len = flash_kb * 1024 - (AT32_SEG2_BASE - AT32_FLASH_BASE)
    upper = read_region(transport, AT32_SEG2_BASE, upper_len)

    (out_dir / "bootloader_4k.bin").write_bytes(boot)
    (out_dir / "option_bytes.bin").write_bytes(opt)
    (out_dir / "upper_flash.bin").write_bytes(upper)

    manifest = {
        "flash_kb": flash_kb,
        "sram_kb": sram_kb,
        "uid_hex": uid.hex(),
        "files": {
            "bootloader_4k.bin": {"base": f"0x{AT32_FLASH_BASE:08X}", "size": len(boot), "sha256": hashlib.sha256(boot).hexdigest()},
            "option_bytes.bin": {"base": "0x1FFFF800", "size": len(opt), "sha256": hashlib.sha256(opt).hexdigest()},
            "upper_flash.bin": {"base": f"0x{AT32_SEG2_BASE:08X}", "size": len(upper), "sha256": hashlib.sha256(upper).hexdigest()},
        },
    }
    (out_dir / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    return manifest


class SerialCdcTransport:
    """POSIX raw TTY transport for AT32F403A USB-CDC Stage 0 dumper (zero external deps)."""

    def __init__(self, port: str, timeout_s: float = 2.0):
        self.timeout_s = timeout_s
        self.fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        attrs = termios.tcgetattr(self.fd)
        # Raw 8N1, no echo, no flow control
        attrs[0] = 0
        attrs[1] = 0
        attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        attrs[3] = 0
        attrs[4] = termios.B115200
        attrs[5] = termios.B115200
        termios.tcsetattr(self.fd, termios.TCSANOW, attrs)
        termios.tcflush(self.fd, termios.TCIOFLUSH)

    def close(self) -> None:
        if self.fd >= 0:
            os.close(self.fd)
            self.fd = -1

    def _read_exact(self, n: int) -> bytes:
        out = bytearray()
        deadline = time.monotonic() + self.timeout_s
        while len(out) < n:
            rem = deadline - time.monotonic()
            if rem <= 0:
                raise TimeoutError(f"USB-CDC read timeout ({len(out)}/{n} bytes)")
            r, _, _ = select.select([self.fd], [], [], rem)
            if not r:
                raise TimeoutError(f"USB-CDC read timeout ({len(out)}/{n} bytes)")
            chunk = os.read(self.fd, n - len(out))
            if chunk:
                out.extend(chunk)
        return bytes(out)

    def exchange(self, req: bytes) -> bytes:
        for attempt in range(3):
            try:
                termios.tcflush(self.fd, termios.TCIFLUSH)
                mv = memoryview(req)
                sent = 0
                while sent < len(req):
                    _, w, _ = select.select([], [self.fd], [], self.timeout_s)
                    if not w:
                        raise TimeoutError("USB-CDC write timeout")
                    sent += os.write(self.fd, mv[sent:])
                # Sync on response magic 0xA5
                hdr = bytearray()
                while True:
                    b = self._read_exact(1)
                    if b[0] == DMP_MAGIC_RSP:
                        hdr.extend(b)
                        break
                hdr.extend(self._read_exact(8))
                length = struct.unpack_from("<H", hdr, 7)[0]
                if length > 1024:
                    raise ValueError(f"Implausible response length: {length}")
                tail = self._read_exact(length + 4)
                return bytes(hdr) + tail
            except (TimeoutError, ValueError):
                if attempt == 2:
                    raise
                time.sleep(0.05)
        raise RuntimeError("Unreachable")


class PySerialCdcTransport:
    """Cross-platform pyserial transport (used on Windows where POSIX termios is absent)."""

    def __init__(self, port: str, timeout_s: float = 2.0):
        try:
            import serial  # type: ignore
        except ImportError as exc:
            raise RuntimeError(
                "Windows serial support requires pyserial. Install with: pip install pyserial"
            ) from exc
        self.timeout_s = timeout_s
        self.ser = serial.Serial(port, baudrate=115200, timeout=timeout_s, write_timeout=timeout_s)
        self.ser.reset_input_buffer()
        self.ser.reset_output_buffer()

    def close(self) -> None:
        if getattr(self, "ser", None) is not None and self.ser.is_open:
            self.ser.close()

    def _read_exact(self, n: int) -> bytes:
        out = bytearray()
        deadline = time.monotonic() + self.timeout_s
        while len(out) < n:
            rem = deadline - time.monotonic()
            if rem <= 0:
                raise TimeoutError(f"USB-CDC read timeout ({len(out)}/{n} bytes)")
            self.ser.timeout = rem
            chunk = self.ser.read(n - len(out))
            if chunk:
                out.extend(chunk)
        return bytes(out)

    def exchange(self, req: bytes) -> bytes:
        for attempt in range(3):
            try:
                self.ser.reset_input_buffer()
                self.ser.write(req)
                self.ser.flush()
                hdr = bytearray()
                while True:
                    b = self._read_exact(1)
                    if b[0] == DMP_MAGIC_RSP:
                        hdr.extend(b)
                        break
                hdr.extend(self._read_exact(8))
                length = struct.unpack_from("<H", hdr, 7)[0]
                if length > 1024:
                    raise ValueError(f"Implausible response length: {length}")
                tail = self._read_exact(length + 4)
                return bytes(hdr) + tail
            except (TimeoutError, ValueError):
                if attempt == 2:
                    raise
                time.sleep(0.05)
        raise RuntimeError("Unreachable")


def open_cdc_transport(port: str, timeout_s: float = 2.0):
    if _HAS_TERMIOS:
        return SerialCdcTransport(port, timeout_s=timeout_s)
    return PySerialCdcTransport(port, timeout_s=timeout_s)


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description="Stage 0 EL15 verified flash backup client")
    p.add_argument("-o", "--out-dir", default="backup_el15", help="Output directory")
    p.add_argument(
        "-p",
        "--port",
        default=None,
        help="USB-CDC serial port (e.g. /dev/cu.usbmodemEL1500011, /dev/ttyACM0, or COM4)",
    )
    p.add_argument("--reboot-dfu", action="store_true", help="Send DMP_CMD_REBOOT_DFU after verified backup")
    p.add_argument("--mock", action="store_true", help="Run against in-memory mock dumper")
    p.add_argument("--flash-kb", type=int, default=1024, help="Mock flash size in KB (AT32F403AVGT7 = 1024)")
    args = p.parse_args(argv)

    if args.mock:
        transport = MockDumper(args.flash_kb)
    elif args.port:
        transport = open_cdc_transport(args.port)
    else:
        print("Specify --port <usb-cdc-port> for live EL15 backup, or --mock to self-test.", file=sys.stderr)
        return 2

    try:
        manifest = run_backup(transport, pathlib.Path(args.out_dir))
        if args.reboot_dfu:
            verify_rsp(transport.exchange(pack_req(DMP_CMD_REBOOT_DFU)))
    finally:
        if hasattr(transport, "close"):
            transport.close()

    label = "mock" if args.mock else "LIVE"
    print(f"Verified {label} backup saved to {args.out_dir}:")
    print(f"  Flash: {manifest['flash_kb']} KB, SRAM: {manifest['sram_kb']} KB, UID: {manifest['uid_hex']}")
    for name, meta in manifest["files"].items():
        print(f"  {name:<18} {meta['base']} ({meta['size']:>7,} B) sha256={meta['sha256'][:16]}...")
    return 0


if __name__ == "__main__":
    sys.exit(main())
