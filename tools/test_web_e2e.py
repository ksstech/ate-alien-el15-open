#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""End-to-end automated verification for Stage W1 + Stage W2 WebBLE console & LittleFS loader."""

from __future__ import annotations

import asyncio
import base64
import gzip
import os
import re
import socket
import struct
import subprocess
import sys
import time
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def free_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def static_web_checks() -> tuple[bytes, int]:
    console_path = os.path.join(ROOT, "web", "console.html")
    index_path = os.path.join(ROOT, "web", "index.html")
    console_raw = open(console_path, "rb").read()
    console_txt = console_raw.decode("utf-8")
    index_txt = open(index_path, "r", encoding="utf-8").read()

    gz = gzip.compress(console_raw, compresslevel=9, mtime=0)
    crc = zlib.crc32(gz) & 0xFFFFFFFF
    assert len(gz) <= 16384, f"console.html.gz too large: {len(gz)} B > 16384 B"

    # Verify required Stage W1.2 / W2.3 / W-P1 invariants
    sw_txt = open(os.path.join(ROOT, "web", "sw.js"), "r", encoding="utf-8").read()
    assert "el15-pwa-v2" in sw_txt and "fetch(ev.request)" in sw_txt, "sw.js: expected v2 network-first SW"
    for name, txt in (("console.html", console_txt), ("index.html", index_txt)):
        assert "navigator.bluetooth.requestDevice" in txt, f"{name}: missing requestDevice"
        assert "https://beacio.com/setup" in txt, f"{name}: missing beacio link"
        assert "0000fff0-0000-1000-8000-00805f9b34fb" in txt, f"{name}: missing canonical 128-bit FFF0"
        assert "0000fff1-0000-1000-8000-00805f9b34fb" in txt, f"{name}: missing FFF1"
        assert "0000fff3-0000-1000-8000-00805f9b34fb" in txt, f"{name}: missing FFF3"
        assert "WebBLE (Bluetooth LE)" in txt and "WebBLE (All BLE devices)" in txt, f"{name}: missing W-P1 BLE labels"
        assert "acceptAllDevices: true" in txt, f"{name}: missing acceptAllDevices fallback"
        assert "EL15_BLE" not in txt, f"{name}: hardcoded EL15_BLE label still present"
        assert "not enabled Web Bluetooth" in txt, f"{name}: missing beacio enable hint"
        assert "addEventListener('characteristicvaluechanged'" in txt and ".startNotifications()" in txt
        assert txt.index("addEventListener('characteristicvaluechanged'") < txt.index(".startNotifications()"), (
            f"{name}: notify listener must be attached before startNotifications()"
        )

    # P1: console.html must NOT expose OTA/DFU/WEB write buttons/commands
    for forbidden in ("SYST:OTA", "SYST:DFU", "SYST:WEB:BEG", "SYST:WEB:DATA", "SYST:WEB:FIN"):
        assert forbidden not in console_txt, f"console.html must not contain {forbidden}"

    # W-F1: Verify console.html FLTS bitmask matches core/el15_safety.h verbatim
    safety_txt = open(os.path.join(ROOT, "core", "el15_safety.h"), "r", encoding="utf-8").read()
    hdr_flts = [
        (1 << int(bit), name)
        for name, bit in re.findall(r"EL15_FLT_([A-Z0-9_]+)\s*=\s*\(1U\s*<<\s*(\d+)\)", safety_txt)
    ]
    assert len(hdr_flts) == 10, f"Expected 10 EL15_FLT_* bits, found {len(hdr_flts)}"
    m_flts = re.search(r"const\s+FLTS\s*=\s*\[([^\n]+)\];", console_txt)
    assert m_flts, "console.html: FLTS table not found"
    js_flts = [(int(b), n) for b, n in re.findall(r"\[(\d+),\s*'([A-Z0-9_]+)'\]", m_flts.group(1))]
    assert js_flts == hdr_flts, f"FLTS mismatch: console={js_flts} vs safety.h={hdr_flts}"

    # W-F4: Verify BLE_BLOCK regex blocks direct, semicolon-smuggled, and relative-chain commands
    assert "BLE_BLOCK" in index_txt and "split(';')" in index_txt
    m_blk = re.search(r"const\s+BLE_BLOCK\s*=\s*/(.+)/i;", index_txt)
    assert m_blk, "index.html: BLE_BLOCK regex not found"
    ble_re = re.compile(m_blk.group(1), re.IGNORECASE)
    is_blocked = lambda cmd: any(ble_re.search(seg) for seg in cmd.split(";"))
    for bad_cmd in (
        "SYST:DIAG ON",
        "SYST:OTA:BEG 1024,\"0\"",
        "SYST:DFU",
        "SYST:WEB:BEG 16,\"12345678\"",
        "MEAS:VOLT?;SYST:DFU",
        "SYST:ERR?;WEB:BEG 16,\"12345678\"",
        "SYST:ERR?;OTA:BEG 1024,\"0\"",
        "SYST:ERR?;DFU",
        "SYST:ERR?;DIAG ON",
        "DIAG:HW?",
    ):
        assert is_blocked(bad_cmd), f"BLE_BLOCK failed to block {bad_cmd!r}"
    for ok_cmd in (
        "*IDN?",
        "INP OFF",
        "SYST:WEB:INFO?",
        "SYST:WEB:READ? 0,256",
        "SYST:COMM:BT:FAIL?",
        "SYST:ERR?;WEB:INFO?",
        "DATA:LOG:COUN?",
    ):
        assert not is_blocked(ok_cmd), f"BLE_BLOCK falsely blocked {ok_cmd!r}"

    # W-F5: Verify loader hex/overrun validation and profile name sanitization
    assert "Bad hex" in index_txt and "Chunk overrun" in index_txt
    assert "replace(/[\"\\r\\n;]/g" in console_txt

    assert 'sandbox="allow-scripts' in index_txt
    assert "DecompressionStream" in index_txt
    assert "serviceWorker" in index_txt
    return gz, crc


async def ws_handshake(port: int, origin: str) -> tuple[asyncio.StreamReader, asyncio.StreamWriter, str]:
    r, w = await asyncio.open_connection("127.0.0.1", port)
    key = base64.b64encode(os.urandom(16)).decode("ascii")
    req = (
        f"GET / HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nUpgrade: websocket\r\n"
        f"Connection: Upgrade\r\nSec-WebSocket-Key: {key}\r\n"
        f"Sec-WebSocket-Version: 13\r\nOrigin: {origin}\r\n\r\n"
    )
    w.write(req.encode("latin1"))
    await w.drain()
    hdr = (await r.readuntil(b"\r\n\r\n")).decode("latin1")
    return r, w, hdr.split("\r\n", 1)[0]


def ws_send_masked(w: asyncio.StreamWriter, text: str) -> None:
    data = text.encode("utf-8")
    mask = os.urandom(4)
    n = len(data)
    if n < 126:
        hdr = struct.pack("!BB", 0x81, 0x80 | n)
    else:
        hdr = struct.pack("!BBH", 0x81, 0x80 | 126, n)
    masked = bytes(b ^ mask[i & 3] for i, b in enumerate(data))
    w.write(hdr + mask + masked)


async def ws_recv_text(r: asyncio.StreamReader) -> str:
    hdr = await r.readexactly(2)
    length = hdr[1] & 0x7F
    if length == 126:
        length = struct.unpack("!H", await r.readexactly(2))[0]
    elif length == 127:
        length = struct.unpack("!Q", await r.readexactly(8))[0]
    return (await r.readexactly(length)).decode("utf-8")


async def run_sim_e2e(gz_expected: bytes, crc_expected: int) -> None:
    sim_bin = os.path.join(ROOT, "build", "el15_sim")
    assert os.path.exists(sim_bin), "build/el15_sim missing — run make all first"
    tcp_port = free_port()
    ws_port = free_port()

    sim = subprocess.Popen([sim_bin, str(tcp_port)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    br = subprocess.Popen(
        [sys.executable, os.path.join(ROOT, "web", "ws_bridge.py"), str(ws_port), str(tcp_port)],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    try:
        # Wait for servers to bind
        for p in (tcp_port, ws_port):
            for _ in range(40):
                try:
                    with socket.create_connection(("127.0.0.1", p), timeout=0.2):
                        break
                except OSError:
                    await asyncio.sleep(0.05)

        # 1. CSWSH security check: evil origin must be rejected 403
        r0, w0, st0 = await ws_handshake(ws_port, "https://evil.example")
        assert "403" in st0, f"Expected 403 for foreign origin, got {st0!r}"
        w0.close()

        # 2. Empty bundle fallback check via WebSocket
        r, w, st = await ws_handshake(ws_port, "http://127.0.0.1:8000")
        assert "101" in st, f"Expected 101 Switching Protocols, got {st!r}"

        async def ws_query(cmd: str) -> str:
            ws_send_masked(w, cmd)
            await w.drain()
            return await asyncio.wait_for(ws_recv_text(r), timeout=2.0)

        info0 = await ws_query("SYST:WEB:INFO?")
        assert info0.startswith("0,00000000,"), f"Expected empty web info, got {info0!r}"
        w.close()
        await asyncio.sleep(0.1)

        # 3. Upload web/console.html into el15_sim via tools/el15_web_upload.py --tcp
        subprocess.check_call(
            [
                sys.executable,
                os.path.join(ROOT, "tools", "el15_web_upload.py"),
                "--tcp",
                f"127.0.0.1:{tcp_port}",
                os.path.join(ROOT, "web", "console.html"),
            ],
            stdout=subprocess.DEVNULL,
        )

        # 4. Simulate exact web/index.html loader fetch over WebSocket:
        #    SYST:WEB:INFO? -> paged SYST:WEB:READ? -> CRC32 -> gunzip -> exact HTML match -> SCPI round-trip
        r, w, st = await ws_handshake(ws_port, "http://127.0.0.1:8000")
        assert "101" in st
        info1 = await ws_query("SYST:WEB:INFO?")
        parts = info1.split(",")
        sz, crc_hex = int(parts[0]), parts[1].upper()
        assert sz == len(gz_expected) and crc_hex == f"{crc_expected:08X}", f"INFO mismatch: {info1!r}"

        got = bytearray()
        off = 0
        while off < sz:
            want = min(256, sz - off)
            hx = await ws_query(f"SYST:WEB:READ? {off},{want}")
            chunk = bytes.fromhex(hx)
            assert len(chunk) == want
            got.extend(chunk)
            off += len(chunk)
        assert (zlib.crc32(got) & 0xFFFFFFFF) == crc_expected
        html_out = gzip.decompress(bytes(got))
        assert html_out == open(os.path.join(ROOT, "web", "console.html"), "rb").read()

        # Verify SCPI round-trip after bundle fetch
        idn = await ws_query("*IDN?")
        assert idn.startswith("ALIENTEK,EL15-OPEN,SIM0001,"), f"Bad IDN: {idn!r}"
        assert float(await ws_query("MEAS:VOLT?")) == 12.0
        ws_send_masked(w, "INP OFF")
        await w.drain()
        assert (await ws_query("INP?")) == "0"
        assert (await ws_query("SYST:ERR?")) == '0,"No error"'
        w.close()
    finally:
        br.terminate()
        sim.terminate()
        br.wait(timeout=3)
        sim.wait(timeout=3)


def main() -> int:
    gz, crc = static_web_checks()
    asyncio.run(run_sim_e2e(gz, crc))
    print(f"[PASS] test_web_e2e (console.html.gz={len(gz)} B, CRC32={crc:08X}, WS+sim+CRC+gzip+CSWSH verified)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
