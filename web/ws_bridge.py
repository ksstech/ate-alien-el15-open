#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""
Zero-dependency RFC 6455 WebSocket <-> TCP SCPI-RAW bridge for `web/index.html`.
Connects browser WebSocket on ws://127.0.0.1:8080 to `el15_sim` on 127.0.0.1:5025.

Security hardening (D-02):
  - Validates HTTP Origin against loopback allowlist (blocks CSWSH from public sites).
  - Requires a valid Sec-WebSocket-Key header before upgrading.
  - Enforces a strict 4096-byte maximum WebSocket frame length (prevents OOM DoS).
"""
from __future__ import annotations

import argparse
import asyncio
import base64
import hashlib
import struct
import urllib.parse

GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
MAX_WS_FRAME_BYTES = 4096
ALLOWED_HOSTS = {"127.0.0.1", "localhost", "::1"}


def is_origin_allowed(origin: str, allow_null_origin: bool) -> bool:
    if not origin:
        return False
    if origin.lower() == "null":
        return allow_null_origin
    parsed = urllib.parse.urlparse(origin)
    return parsed.scheme in ("http", "https") and (parsed.hostname or "").lower() in ALLOWED_HOSTS


def ws_frame(text: str) -> bytes:
    data = text.encode("utf-8")
    n = len(data)
    if n < 126:
        hdr = struct.pack("!BB", 0x81, n)
    elif n < 65536:
        hdr = struct.pack("!BBH", 0x81, 126, n)
    else:
        hdr = struct.pack("!BBQ", 0x81, 127, n)
    return hdr + data


async def ws_read_text(reader: asyncio.StreamReader) -> str | None:
    try:
        hdr = await reader.readexactly(2)
        opcode = hdr[0] & 0x0F
        if opcode == 0x8:  # close
            return None
        masked = (hdr[1] & 0x80) != 0
        length = hdr[1] & 0x7F
        if length == 126:
            length = struct.unpack("!H", await reader.readexactly(2))[0]
        elif length == 127:
            length = struct.unpack("!Q", await reader.readexactly(8))[0]
        if length > MAX_WS_FRAME_BYTES:
            return None
        mask = await reader.readexactly(4) if masked else b"\x00\x00\x00\x00"
        payload = bytearray(await reader.readexactly(length))
    except asyncio.IncompleteReadError:
        return None
    if masked:
        for i in range(length):
            payload[i] ^= mask[i & 3]
    return payload.decode("utf-8", errors="replace")


async def handle_client(
    reader: asyncio.StreamReader,
    writer: asyncio.StreamWriter,
    tcp_host: str,
    tcp_port: int,
    allow_null_origin: bool,
):
    try:
        req = await reader.readuntil(b"\r\n\r\n")
    except (asyncio.IncompleteReadError, asyncio.LimitOverrunError):
        writer.close()
        return

    headers: dict[str, str] = {}
    for line in req.decode("latin1").split("\r\n")[1:]:
        if ":" in line:
            k, v = line.split(":", 1)
            headers[k.strip().lower()] = v.strip()

    key = headers.get("sec-websocket-key", "")
    origin = headers.get("origin", "")
    if not key or len(key) < 16 or len(key) > 64:
        writer.write(b"HTTP/1.1 400 Bad Request\r\nConnection: close\r\n\r\n")
        await writer.drain()
        writer.close()
        return
    if not is_origin_allowed(origin, allow_null_origin):
        writer.write(b"HTTP/1.1 403 Forbidden\r\nConnection: close\r\n\r\n")
        await writer.drain()
        writer.close()
        return

    accept = base64.b64encode(hashlib.sha1((key + GUID).encode()).digest()).decode()
    writer.write(
        (
            "HTTP/1.1 101 Switching Protocols\r\n"
            "Upgrade: websocket\r\n"
            "Connection: Upgrade\r\n"
            f"Sec-WebSocket-Accept: {accept}\r\n\r\n"
        ).encode()
    )
    await writer.drain()

    scpi_r, scpi_w = await asyncio.open_connection(tcp_host, tcp_port)

    async def tcp_to_ws():
        while True:
            line = await scpi_r.readline()
            if not line:
                break
            writer.write(ws_frame(line.decode("utf-8", errors="replace").strip()))
            await writer.drain()

    task = asyncio.create_task(tcp_to_ws())
    try:
        while True:
            msg = await ws_read_text(reader)
            if msg is None:
                break
            scpi_w.write((msg.strip() + "\n").encode("utf-8"))
            await scpi_w.drain()
    finally:
        task.cancel()
        scpi_w.close()
        writer.close()


async def main():
    ap = argparse.ArgumentParser(description="Localhost RFC 6455 WebSocket <-> SCPI-RAW bridge")
    ap.add_argument("ws_port", nargs="?", type=int, default=8080)
    ap.add_argument("tcp_port", nargs="?", type=int, default=5025)
    ap.add_argument(
        "--allow-null-origin",
        action="store_true",
        help="Allow Origin: null (only if opening web/index.html directly from file://)",
    )
    args = ap.parse_args()
    srv = await asyncio.start_server(
        lambda r, w: handle_client(r, w, "127.0.0.1", args.tcp_port, args.allow_null_origin),
        "127.0.0.1",
        args.ws_port,
    )
    print(f"[ws_bridge] ws://127.0.0.1:{args.ws_port} <-> tcp://127.0.0.1:{args.tcp_port}")
    async with srv:
        await srv.serve_forever()


if __name__ == "__main__":
    asyncio.run(main())
