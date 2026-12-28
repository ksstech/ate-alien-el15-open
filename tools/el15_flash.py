#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""
Alientek EL15 USB-HID DFU flasher (standalone CLI).

Protocol (wire-verified in rssdev10/el15/el15-app/src/hid_flash.rs):
  - Enter DFU: Settings -> Others -> DFU, or hold Gear button while plugging USB-C
  - USB HID: VID=0x2E3C, PID=0x5745 ("ALIENTEK ATK-PTEL15"), 64-byte reports
  - Frame format:
      Host -> Dev: AF <cmd> <sub> <len> [<data[len]>] <csum> [0x00...]
      Dev  -> Host: DF <cmd> <sub> <len> [<data[len]>] <csum>
      Checksum: (-sum(bytes[0..4+len])) & 0xFF
  - Commands:
      0x10 Query device info (reply[4:8] must match fw header[0:4])
      0x11 Send 13-byte segment header
      0x12 Erase flash segment (wait up to 15 s)
      0x13 Write 56-byte XOR-encoded chunk (sub = chunk_idx & 0xFF)
      0x14 Commit segment (wait up to 10 s)
      0x15 Verify / reboot (payload = 1-byte verify tag, e.g. 0xA0)
"""

from __future__ import annotations

import argparse
import ctypes
import ctypes.util
import pathlib
import sys
import time

# Allow running from repo root or tools/
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import atk_tool  # noqa: E402

EL15_VID = 0x2E3C
EL15_PID = 0x5745
REPORT_SIZE = 64
CHUNK_SIZE = 56


def make_packet(cmd: int, sub: int, payload: bytes = b"") -> bytes:
    if len(payload) > REPORT_SIZE - 5:
        raise ValueError(f"Payload too large: {len(payload)} > {REPORT_SIZE - 5}")
    pkt = bytearray(REPORT_SIZE)
    pkt[0] = 0xAF
    pkt[1] = cmd & 0xFF
    pkt[2] = sub & 0xFF
    pkt[3] = len(payload)
    pkt[4 : 4 + len(payload)] = payload
    pkt[4 + len(payload)] = (-sum(pkt[: 4 + len(payload)])) & 0xFF
    return bytes(pkt)


def select_segments(segs: list[atk_tool.AtkSegment], pair: str) -> list[atk_tool.AtkSegment]:
    """Select segment pair from an `.atk` file.

    Official `atk_el15_v1.8.atk` contains 4 segments: two (0xA0, 0xA1) pairs.
    Custom single- or dual-segment `.atk` files contain 1 or 2 segments.
    """
    if len(segs) <= 2:
        return segs
    if pair == "first":
        return segs[0:2]
    if pair == "second":
        return segs[2:4]
    # Default "last": matches rssdev10/el15 behaviour on official 4-seg files
    return segs[-2:]


class _HidDeviceInfo(ctypes.Structure):
    pass


_HidDeviceInfo._fields_ = [
    ("path", ctypes.c_char_p),
    ("vendor_id", ctypes.c_ushort),
    ("product_id", ctypes.c_ushort),
    ("serial_number", ctypes.c_wchar_p),
    ("release_number", ctypes.c_ushort),
    ("manufacturer_string", ctypes.c_wchar_p),
    ("product_string", ctypes.c_wchar_p),
    ("usage_page", ctypes.c_ushort),
    ("usage", ctypes.c_ushort),
    ("interface_number", ctypes.c_int),
    ("next", ctypes.POINTER(_HidDeviceInfo)),
]


class _CtypesHidDevice:
    """Zero-pip ctypes wrapper around system libhidapi (macOS/Linux)."""

    def __init__(self, vid: int, pid: int):
        lib = None
        for cand in (
            "/opt/homebrew/lib/libhidapi.dylib",
            "/usr/local/lib/libhidapi.dylib",
            "hidapi.dll",
            ctypes.util.find_library("hidapi"),
            ctypes.util.find_library("hidapi-hidraw"),
        ):
            if not cand:
                continue
            try:
                lib = ctypes.CDLL(cand)
                break
            except OSError:
                continue
        if lib is None:
            raise RuntimeError(
                "Missing 'hidapi'. Install via 'brew install hidapi' (macOS), "
                "'sudo apt install libhidapi-hidraw0' (Linux), or 'pip install hidapi' (Windows)."
            )
        self._lib = lib
        lib.hid_init.restype = ctypes.c_int
        lib.hid_enumerate.argtypes = [ctypes.c_ushort, ctypes.c_ushort]
        lib.hid_enumerate.restype = ctypes.POINTER(_HidDeviceInfo)
        lib.hid_free_enumeration.argtypes = [ctypes.POINTER(_HidDeviceInfo)]
        lib.hid_free_enumeration.restype = None
        lib.hid_open_path.argtypes = [ctypes.c_char_p]
        lib.hid_open_path.restype = ctypes.c_void_p
        lib.hid_write.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
        lib.hid_write.restype = ctypes.c_int
        lib.hid_read_timeout.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t, ctypes.c_int]
        lib.hid_read_timeout.restype = ctypes.c_int
        lib.hid_close.argtypes = [ctypes.c_void_p]
        lib.hid_close.restype = None

        lib.hid_init()
        head = lib.hid_enumerate(0, 0)
        path = None
        cur = head
        while cur:
            d = cur.contents
            if d.vendor_id == vid and d.product_id == pid:
                path = d.path
                break
            cur = d.next
        if head:
            lib.hid_free_enumeration(head)
        if not path:
            raise RuntimeError(f"EL15 DFU HID device {vid:04X}:{pid:04X} not found. Enter DFU mode on USB-C.")
        self._dev = lib.hid_open_path(path)
        if not self._dev:
            raise RuntimeError(f"Failed to open EL15 DFU HID path {path!r}.")

    def write(self, data: bytes) -> int:
        n = self._lib.hid_write(self._dev, data, len(data))
        if n < 0:
            raise OSError("hid_write failed")
        return n

    def read(self, length: int, timeout_ms: int = 3000) -> bytes:
        buf = ctypes.create_string_buffer(length)
        n = self._lib.hid_read_timeout(self._dev, buf, length, timeout_ms)
        if n < 0:
            raise OSError("hid_read_timeout failed")
        return buf.raw[:n]

    def close(self) -> None:
        if self._dev:
            self._lib.hid_close(self._dev)
            self._dev = None


def open_hid():
    try:
        import hid  # type: ignore
        dev = hid.device()
        dev.open(EL15_VID, EL15_PID)
        dev.set_nonblocking(False)
        return dev
    except ImportError:
        return _CtypesHidDevice(EL15_VID, EL15_PID)


def xfer(dev, pkt: bytes, timeout_ms: int = 3000) -> bytes:
    # hidapi expects leading report-id byte 0x00 on Windows/macOS/Linux
    dev.write(b"\x00" + pkt)
    resp = dev.read(REPORT_SIZE, timeout_ms=timeout_ms)
    return bytes(resp)


def verify_resp(resp: bytes, expected_cmd: int) -> bool:
    """Validate DFU reply header, payload length, and 8-bit additive checksum (D-06)."""
    if len(resp) < 5 or resp[0] != 0xDF or resp[1] != (expected_cmd & 0xFF):
        return False
    plen = resp[3]
    if 5 + plen > len(resp):
        return False
    return (sum(resp[: 5 + plen]) & 0xFF) == 0


def cmd_probe(args: argparse.Namespace) -> int:
    if args.dry_run:
        print(f"[dry-run] Would open HID {EL15_VID:04X}:{EL15_PID:04X} and send AF 10")
        print(f"          Frame: {make_packet(0x10, 0x00)[:5].hex(' ')}")
        return 0
    dev = open_hid()
    try:
        pkt = make_packet(0x10, 0x00)
        resp = xfer(dev, pkt, timeout_ms=3000)
        if not verify_resp(resp, 0x10):
            print("No valid DF 10 response (or bad checksum). Is EL15 in DFU mode?", file=sys.stderr)
            return 1
        plen = resp[3]
        print(f"DF 10 response ({plen} bytes payload): {resp[: 5 + plen].hex(' ')}")
        if plen >= 4:
            print(f"Device ID: {resp[4:8].hex(' ')}")
        return 0
    finally:
        dev.close()


def cmd_flash(args: argparse.Namespace) -> int:
    raw = pathlib.Path(args.file).read_bytes()
    all_segs = atk_tool.parse_atk(raw)
    segs = select_segments(all_segs, args.pair)
    verify_byte = segs[0].tag
    total_bytes = sum(len(s.payload_enc) for s in segs)
    total_chunks = sum((len(s.payload_enc) + CHUNK_SIZE - 1) // CHUNK_SIZE for s in segs)

    print(
        f"Image: {args.file} ({len(all_segs)} total segs, flashing {len(segs)} "
        f"[{args.pair}], {total_bytes:,} bytes, {total_chunks} chunks, verify=0x{verify_byte:02X})"
    )
    for i, s in enumerate(segs):
        print(
            f"  seg{i + 1}: hdr={s.header.hex(' ')} size={len(s.payload_enc):,} "
            f"({s.msp_reset_hint()})"
        )

    if args.dry_run:
        # Validate every packet builds cleanly and checksum sums to 0 mod 256
        for i, s in enumerate(segs):
            assert sum(make_packet(0x11, 0x00, s.header)) % 256 == 0
            assert sum(make_packet(0x12, 0x00)) % 256 == 0
            for ci in range(0, len(s.payload_enc), CHUNK_SIZE):
                chunk = s.payload_enc[ci : ci + CHUNK_SIZE]
                addr = (ci // CHUNK_SIZE) & 0xFF
                assert sum(make_packet(0x13, addr, chunk)) % 256 == 0
            assert sum(make_packet(0x14, 0x00)) % 256 == 0
        assert sum(make_packet(0x15, 0x00, bytes([verify_byte]))) % 256 == 0
        print("[dry-run] All DFU frames built and checksum-verified successfully.")
        return 0

    dev = open_hid()
    try:
        # Step 1: Query device info (AF 10), up to 4 retries
        resp = b""
        for attempt in range(4):
            resp = xfer(dev, make_packet(0x10, 0x00), timeout_ms=3000)
            if verify_resp(resp, 0x10):
                break
            print(f"AF 10 attempt {attempt + 1} failed, retrying...")
        if not verify_resp(resp, 0x10):
            raise RuntimeError("EL15 not responding in DFU mode (AF 10)")

        plen = resp[3]
        dev_id = resp[4:8] if plen >= 4 else segs[0].dev_id
        if plen >= 4 and not args.force:
            fw_id = segs[0].dev_id
            if dev_id[:2] != fw_id[:2]:
                raise RuntimeError(
                    f"Device ID mismatch: device={dev_id.hex(' ')} fw={fw_id.hex(' ')}"
                )
            if dev_id != fw_id:
                print(
                    f"Note: adapting segment header DevID {fw_id.hex(' ')} -> {dev_id.hex(' ')} "
                    f"(EL15 HW {dev_id[2]/10:.1f})"
                )

        # Step 2: Flash each segment
        done = 0
        for sidx, seg in enumerate(segs, start=1):
            hdr = (dev_id + seg.header[4:]) if (plen >= 4 and dev_id[:2] == seg.dev_id[:2]) else seg.header
            print(f"[seg {sidx}/{len(segs)}] Sending header (AF 11): {hdr.hex(' ')}...")
            r = xfer(dev, make_packet(0x11, 0x00, hdr), timeout_ms=3000)
            if not verify_resp(r, 0x11) or (r[3] >= 1 and r[4] != 0x00):
                raise RuntimeError(f"seg{sidx} header rejected: {r[:8].hex(' ')}")

            print(f"[seg {sidx}/{len(segs)}] Erasing flash (AF 12)...")
            r = xfer(dev, make_packet(0x12, 0x00), timeout_ms=15000)
            if not verify_resp(r, 0x12) or (r[3] >= 1 and r[4] != 0x00):
                raise RuntimeError(f"seg{sidx} erase failed: {r[:8].hex(' ')}")

            data = seg.payload_enc
            nchunks = (len(data) + CHUNK_SIZE - 1) // CHUNK_SIZE
            for ci in range(nchunks):
                off = ci * CHUNK_SIZE
                chunk = data[off : off + CHUNK_SIZE]
                addr = ci & 0xFF
                r = xfer(dev, make_packet(0x13, addr, chunk), timeout_ms=3000)
                if not verify_resp(r, 0x13):
                    raise RuntimeError(f"Invalid/bad-checksum response on seg{sidx} chunk {ci}/{nchunks}")
                if r[3] >= 1 and r[4] != 0x00:
                    raise RuntimeError(
                        f"Write error on seg{sidx} chunk {ci}: {r[:8].hex(' ')}"
                    )
                done += len(chunk)
                if ci % 256 == 0 or ci == nchunks - 1:
                    pct = 100.0 * done / max(1, total_bytes)
                    print(f"\r[seg {sidx}/{len(segs)}] {ci + 1}/{nchunks} chunks ({pct:5.1f}%)", end="", flush=True)
            print()

            print(f"[seg {sidx}/{len(segs)}] Committing (AF 14)...")
            r = xfer(dev, make_packet(0x14, 0x00), timeout_ms=10000)
            if not verify_resp(r, 0x14) or (r[3] >= 1 and r[4] != 0x00):
                raise RuntimeError(f"seg{sidx} commit failed: {r[:8].hex(' ') if r else 'timeout'}")

        # Step 3: Verify & reboot (AF 15)
        time.sleep(0.5)
        print(f"Verifying and rebooting (AF 15, tag=0x{verify_byte:02X})...")
        r = xfer(dev, make_packet(0x15, 0x00, bytes([verify_byte])), timeout_ms=10000)
        if verify_resp(r, 0x15) and r[3] >= 1:
            print(f"Verify status: 0x{r[4]:02X} (0x00/0x90 = OK)")
        else:
            print("No DF 15 reply (device may have already rebooted).")
        print("Done.")
        return 0
    finally:
        dev.close()


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description="Alientek EL15 USB-HID DFU flasher")
    sub = p.add_subparsers(dest="cmd", required=True)

    pp = sub.add_parser("probe", help="Query DFU device info (AF 10)")
    pp.add_argument("--dry-run", action="store_true", help="Do not open USB device")
    pp.set_defaults(func=cmd_probe)

    pf = sub.add_parser("flash", help="Flash an .atk image to EL15 over USB-HID DFU")
    pf.add_argument("file", help="Path to .atk firmware file")
    pf.add_argument("--pair", choices=["auto", "first", "second"], default="auto")
    pf.add_argument("--dry-run", action="store_true", help="Validate all DFU frames without hardware")
    pf.add_argument("--force", action="store_true", help="Ignore AF 10 device ID mismatch")
    pf.set_defaults(func=cmd_flash)

    args = p.parse_args(argv)
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
