#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""
Alientek EL15 `.atk` firmware container tool (inspect / unpack / pack).

Format discovered from official `atk_el15_v1.8.atk` (2026-08-13):
  - Repeating 4-byte XOR key: A0 63 D0 3C (0x3CD063A0 LE)
  - Concatenated segments, each with a 13-byte plaintext header:
      [0..2]   Device ID (07 03 => 0x0307, EL15)
      [2]      Format/HW byte (0x0A)
      [3]      Sub-byte (0x01)
      [4]      Segment tag / verify byte (0xA0 = seg1, 0xA1 = seg2, ...)
      [5]      Flag byte (0x20)
      [6..9]   Payload length (uint24 LE)
      [9]      Reserved high byte of uint32 LE length (0x00)
      [10..13] Build date: YY MM DD (e.g. 1A 08 0D => 2026-08-13)
  - The on-chip EL15 DFU bootloader accepts the XOR-encoded payload verbatim
    from the `.atk` file and decodes it while programming Flash.
"""

from __future__ import annotations

import argparse
import dataclasses
import datetime as _dt
import pathlib
import struct
import sys

ATK_HDR_SIZE = 13
ATK_XOR_KEY = bytes([0xA0, 0x63, 0xD0, 0x3C])
DEFAULT_DEV_ID = bytes([0x07, 0x03, 0x0A, 0x01])
DEFAULT_FLAG = 0x20


def xor_crypt(data: bytes, key: bytes = ATK_XOR_KEY) -> bytes:
    """Apply repeating 4-byte XOR cipher (symmetric)."""
    klen = len(key)
    if klen == 4:
        # Fast path using bytearray slicing
        out = bytearray(data)
        for i in range(4):
            kb = key[i]
            slice_ = out[i::4]
            out[i::4] = bytes(b ^ kb for b in slice_)
        return bytes(out)
    return bytes(b ^ key[i % klen] for i, b in enumerate(data))


@dataclasses.dataclass
class AtkSegment:
    index: int
    offset: int
    header: bytes
    payload_enc: bytes

    @property
    def dev_id(self) -> bytes:
        return self.header[0:4]

    @property
    def tag(self) -> int:
        return self.header[4]

    @property
    def flag(self) -> int:
        return self.header[5]

    @property
    def declared_size(self) -> int:
        return int.from_bytes(self.header[6:9], "little") | (self.header[9] << 24)

    @property
    def date_str(self) -> str:
        yy, mm, dd = self.header[10], self.header[11], self.header[12]
        return f"20{yy:02d}-{mm:02d}-{dd:02d}"

    def payload_dec(self) -> bytes:
        return xor_crypt(self.payload_enc)

    def msp_reset_hint(self) -> str:
        dec = self.payload_dec()
        if len(dec) >= 8:
            msp, reset = struct.unpack_from("<II", dec, 0)
            if (0x20000000 <= msp <= 0x20080000) and (0x08000000 <= reset <= 0x08200000):
                return f"MSP=0x{msp:08X} Reset=0x{reset:08X}"
        return "-"


def parse_atk(data: bytes) -> list[AtkSegment]:
    """Walk all sequential segments in an `.atk` container."""
    segs: list[AtkSegment] = []
    pos = 0
    idx = 0
    while pos + ATK_HDR_SIZE <= len(data):
        hdr = data[pos : pos + ATK_HDR_SIZE]
        size = int.from_bytes(hdr[6:9], "little") | (hdr[9] << 24)
        end = pos + ATK_HDR_SIZE + size
        if end > len(data):
            raise ValueError(
                f"Segment {idx} at 0x{pos:X} declares {size} bytes, "
                f"exceeding file size {len(data)}"
            )
        segs.append(
            AtkSegment(
                index=idx,
                offset=pos,
                header=hdr,
                payload_enc=data[pos + ATK_HDR_SIZE : end],
            )
        )
        pos = end
        idx += 1
    if pos != len(data):
        raise ValueError(f"Trailing {len(data) - pos} unparsed bytes at offset 0x{pos:X}")
    return segs


def build_header(
    payload_len: int,
    tag: int,
    dev_id: bytes = DEFAULT_DEV_ID,
    flag: int = DEFAULT_FLAG,
    date: _dt.date | None = None,
) -> bytes:
    if len(dev_id) != 4:
        raise ValueError("dev_id must be exactly 4 bytes")
    if not (0 <= payload_len <= 0xFFFFFF):
        raise ValueError(f"payload_len {payload_len} exceeds 24-bit header field")
    if date is None:
        date = _dt.date.today()
    return (
        dev_id
        + bytes([tag & 0xFF, flag & 0xFF])
        + payload_len.to_bytes(4, "little")
        + bytes([date.year % 100, date.month, date.day])
    )


def cmd_inspect(args: argparse.Namespace) -> int:
    data = pathlib.Path(args.file).read_bytes()
    segs = parse_atk(data)
    print(f"File: {args.file} ({len(data):,} bytes, {len(segs)} segments)")
    print(
        f"{'#':>2}  {'Offset':>8}  {'DevID':<11}  {'Tag':>4}  {'Flag':>4}  "
        f"{'Size':>9}  {'Date':<10}  Vector Hint"
    )
    print("-" * 88)
    for s in segs:
        print(
            f"{s.index:2d}  0x{s.offset:06X}  {s.dev_id.hex(' ')}  "
            f"0x{s.tag:02X}  0x{s.flag:02X}  {s.declared_size:9,}  "
            f"{s.date_str:<10}  {s.msp_reset_hint()}"
        )
    return 0


def cmd_unpack(args: argparse.Namespace) -> int:
    src = pathlib.Path(args.file)
    out = pathlib.Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    segs = parse_atk(src.read_bytes())
    for s in segs:
        name = f"seg{s.index}_tag{s.tag:02x}.bin"
        hdr_name = f"seg{s.index}_tag{s.tag:02x}.hdr"
        payload = s.payload_enc if args.raw else s.payload_dec()
        (out / name).write_bytes(payload)
        (out / hdr_name).write_bytes(s.header)
        print(f"Wrote {out / name} ({len(payload):,} bytes) [{s.msp_reset_hint()}]")
    return 0


def cmd_pack(args: argparse.Namespace) -> int:
    dev_id = bytes.fromhex(args.dev_id.replace(" ", "").replace(":", ""))
    if args.date:
        date = _dt.date.fromisoformat(args.date)
    else:
        date = _dt.date.today()

    out_buf = bytearray()
    for i, bin_path in enumerate(args.inputs):
        raw = pathlib.Path(bin_path).read_bytes()
        tag = (args.base_tag + i) & 0xFF
        hdr = build_header(len(raw), tag=tag, dev_id=dev_id, flag=args.flag, date=date)
        enc = xor_crypt(raw)
        out_buf.extend(hdr)
        out_buf.extend(enc)
        print(
            f"Packed seg{i}: {bin_path} ({len(raw):,} bytes, tag=0x{tag:02X}, "
            f"hdr={hdr.hex(' ')})"
        )

    dst = pathlib.Path(args.output)
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(out_buf)
    print(f"Wrote {dst} ({len(out_buf):,} bytes total)")
    return 0


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description="Inspect, unpack, and pack Alientek EL15 .atk files")
    sub = p.add_subparsers(dest="cmd", required=True)

    pi = sub.add_parser("inspect", help="Show segments and headers inside an .atk file")
    pi.add_argument("file", help="Path to .atk file")
    pi.set_defaults(func=cmd_inspect)

    pu = sub.add_parser("unpack", help="Extract (and XOR-decode) segments from an .atk file")
    pu.add_argument("file", help="Path to .atk file")
    pu.add_argument("-o", "--out-dir", default="unpacked", help="Output directory")
    pu.add_argument("--raw", action="store_true", help="Do not XOR-decode payloads")
    pu.set_defaults(func=cmd_unpack)

    pp = sub.add_parser("pack", help="Pack raw ARM .bin segment(s) into an .atk image")
    pp.add_argument("inputs", nargs="+", help="Raw .bin segment(s) in order (seg1, [seg2])")
    pp.add_argument("-o", "--output", required=True, help="Output .atk path")
    pp.add_argument("--dev-id", default="07030a01", help="4-byte hex device ID (default: 07030a01)")
    pp.add_argument("--base-tag", type=lambda s: int(s, 0), default=0xA0, help="Tag for seg1 (default: 0xA0)")
    pp.add_argument("--flag", type=lambda s: int(s, 0), default=DEFAULT_FLAG, help="Header flag byte (default: 0x20)")
    pp.add_argument("--date", default="", help="Build date YYYY-MM-DD (default: today)")
    pp.set_defaults(func=cmd_pack)

    args = p.parse_args(argv)
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
