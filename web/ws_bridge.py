#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""
Zero-dependency RFC 6455 WebSocket <-> TCP SCPI-RAW bridge for `web/index.html`.
Connects browser WebSocket on ws://127.0.0.1:8080 to `el15_sim` on 127.0.0.1:5025.
"""
from __future__ import annotations

import asyncio
import base64
import hashlib
import struct
import sys

GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"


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
    except asyncio.IncompleteReadError:
        return None
    opcode = hdr[0] & 0x0F
    if opcode == 0x8:  # close
        return None
    masked = (hdr[1] & 0x80) != 0
    length = hdr[1] & 0x7F
    if length == 126:
        length = struct.unpack("!H", await reader.readexactly(2))[0]
    elif length == 127:
        length = struct.unpack("!Q", await reader.readexactly(8))[0]
    mask = await reader.readexactly(4) if masked else b"\x00\x00\x00\x00"
    payload = bytearray(await reader.readexactly(length))
    if masked:
        for i in range(length):
            payload[i] ^= mask[i & 3]
    return payload.decode("utf-8", errors="replace")


async def handle_client(reader: asyncio.StreamReader, writer: asyncio.StreamWriter, tcp_host: str, tcp_port: int):
    try:
        req = await reader.readuntil(b"\r\n\r\n")
    except asyncio.IncompleteReadError:
        writer.close()
        return
    key = ""
    for line in req.decode("latin1").split("\r\n"):
        if line.lower().startswith("sec-websocket-key:"):
            key = line.split(":", 1)[1].strip()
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
    ws_port = int(sys.argv[1]) if len(sys.argv) > 1 else 8080
    tcp_port = int(sys.argv[2]) if len(sys.argv) > 2 else 5025
    srv = await asyncio.start_server(
        lambda r, w: handle_client(r, w, "127.0.0.1", tcp_port),
        "127.0.0.1",
        ws_port,
    )
    print(f"[ws_bridge] ws://127.0.0.1:{ws_port} <-> tcp://127.0.0.1:{tcp_port}")
    async with srv:
        await srv.serve_forever()


if __name__ == "__main__":
    asyncio.run(main())
