#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""el15_perf_ab.py — On-target Cortex-M4 DWT->CYCCNT silicon benchmark & A/B compare tool.

Captures deterministic per-phase DWT cycle buckets via USB-CDC SCPI (`DIAG:PERF?` /
`DIAG:PERF:RES`, firmware built with `make arm-fw EL15_PERF=1`) or deterministic `--mock`
mode, and generates Markdown A/B comparison tables between two JSON captures.

Zero external dependencies on macOS/Linux (POSIX termios); uses pyserial on Windows.
"""

from __future__ import annotations

import argparse
import datetime as dt
import glob
import json
import os
import sys
import time
from pathlib import Path
from typing import Any

try:
    import select
    import termios

    _HAS_TERMIOS = True
except ImportError:
    _HAS_TERMIOS = False

EL15_CDC_VID = 0x1209
EL15_CDC_PID = 0xE115
DEFAULT_CLOCK_MHZ = 240.0
BUCKET_ORDER = ("ctrl_200hz", "sess_tick", "ui_frame", "ui_topbar", "scpi_exec", "loop_iter")


class _PosixCdcPort:
    def __init__(self, port: str):
        self.fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        attrs = termios.tcgetattr(self.fd)
        attrs[0] = attrs[1] = attrs[3] = 0
        attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        attrs[4] = attrs[5] = termios.B115200
        termios.tcsetattr(self.fd, termios.TCSANOW, attrs)
        time.sleep(0.05)
        self.drain()

    def drain(self) -> None:
        while select.select([self.fd], [], [], 0.02)[0]:
            if not os.read(self.fd, 1024):
                break

    def send_cmd(self, cmd: str) -> None:
        data = (cmd + "\n").encode("ascii")
        off = 0
        while off < len(data):
            try:
                off += os.write(self.fd, data[off:])
            except BlockingIOError:
                select.select([], [self.fd], [], 0.1)

    def query(self, cmd: str, timeout: float = 2.0, multiline: bool = False) -> str:
        self.send_cmd(cmd)
        buf = b""
        t0 = time.monotonic()
        last_rx = t0
        while time.monotonic() - t0 < timeout:
            r, _, _ = select.select([self.fd], [], [], 0.05)
            if r:
                chunk = os.read(self.fd, 4096)
                if chunk:
                    buf += chunk
                    last_rx = time.monotonic()
                    if not multiline and b"\n" in buf:
                        break
            elif multiline and buf and (time.monotonic() - last_rx) >= 0.12:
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
                "Windows USB-CDC support requires pyserial. Install with: pip install pyserial"
            ) from exc
        self.ser = serial.Serial(port, baudrate=115200, timeout=0.05, write_timeout=2.0)
        time.sleep(0.05)
        self.ser.reset_input_buffer()

    def drain(self) -> None:
        self.ser.reset_input_buffer()

    def send_cmd(self, cmd: str) -> None:
        self.ser.write((cmd + "\n").encode("ascii"))
        self.ser.flush()

    def query(self, cmd: str, timeout: float = 2.0, multiline: bool = False) -> str:
        self.send_cmd(cmd)
        buf = b""
        t0 = time.monotonic()
        last_rx = t0
        while time.monotonic() - t0 < timeout:
            chunk = self.ser.read(4096)
            if chunk:
                buf += chunk
                last_rx = time.monotonic()
                if not multiline and b"\n" in buf:
                    break
            elif multiline and buf and (time.monotonic() - last_rx) >= 0.12:
                break
        return buf.decode(errors="replace").strip()

    def close(self) -> None:
        if getattr(self, "ser", None) is not None and self.ser.is_open:
            self.ser.close()


class _MockEl15Port:
    """Deterministic offline SCPI responder matching EL15 EL15_PERF=1 wire format."""

    _PHASE_BASE: dict[str, dict[str, tuple[int, int, int, int]]] = {
        # bucket -> (count, min_cyc, avg_cyc, max_cyc) at 240 MHz
        "ui_load": {
            "ctrl_200hz": (240, 2100, 2400, 3100),
            "sess_tick": (2400, 120, 145, 220),
            "ui_frame": (12, 1850000, 1920000, 2050000),
            "ui_topbar": (0, 0, 0, 0),
            "scpi_exec": (2, 12000, 15000, 18000),
            "loop_iter": (2400, 1400, 120000, 2060000),
        },
        "ui_plot": {
            "ctrl_200hz": (240, 2150, 2450, 3150),
            "sess_tick": (2400, 120, 145, 220),
            "ui_frame": (12, 1420000, 1480000, 1560000),
            "ui_topbar": (0, 0, 0, 0),
            "scpi_exec": (2, 12000, 15000, 18000),
            "loop_iter": (2400, 1400, 120000, 1580000),
        },
        "ui_menu_help": {
            "ctrl_200hz": (240, 2100, 2380, 3050),
            "sess_tick": (2400, 120, 145, 210),
            "ui_frame": (12, 2250000, 2340000, 2480000),
            "ui_topbar": (0, 0, 0, 0),
            "scpi_exec": (3, 12000, 16000, 20000),
            "loop_iter": (2400, 1400, 120000, 2495000),
        },
        "ui_scpi_topic": {
            "ctrl_200hz": (240, 2100, 2380, 3050),
            "sess_tick": (2400, 120, 145, 210),
            "ui_frame": (1, 1750000, 1750000, 1750000),
            "ui_topbar": (11, 210000, 225000, 245000),
            "scpi_exec": (2, 12000, 15000, 18000),
            "loop_iter": (2400, 1400, 120000, 1765000),
        },
        "scpi_burst": {
            "ctrl_200hz": (60, 2100, 2420, 3200),
            "sess_tick": (600, 120, 150, 230),
            "ui_frame": (3, 1600000, 1650000, 1720000),
            "ui_topbar": (0, 0, 0, 0),
            "scpi_exec": (56, 8500, 48000, 520000),
            "loop_iter": (600, 1400, 120000, 1735000),
        },
    }

    def __init__(self, label: str, scale: float):
        self.label = label
        self.scale = scale
        self.diag_on = False
        self.screen = 0
        self.help_open = False
        self.scpi_calls = 0

    def drain(self) -> None:
        pass

    def _current_phase(self) -> str:
        if self.scpi_calls >= 10:
            return "scpi_burst"
        if self.screen == 2:
            return "ui_load"
        if self.screen == 3:
            return "ui_plot"
        if self.screen == 6 and self.help_open:
            return "ui_menu_help"
        if self.screen == 15:
            return "ui_scpi_topic"
        return "scpi_burst"

    def send_cmd(self, cmd: str) -> None:
        up = cmd.strip().upper()
        if up.startswith("SYST:DIAG ON"):
            self.diag_on = True
        elif up.startswith("SYST:DIAG OFF"):
            self.diag_on = False
        elif up.startswith("DIAG:SCR "):
            self.screen = int(up.split()[1])
            self.help_open = False
        elif up.startswith("DIAG:KEY "):
            code = int(up.split()[1])
            if code == 10:
                self.help_open = True
            elif code == 6:
                self.help_open = False
        elif up.startswith("DIAG:PERF:RES"):
            self.scpi_calls = 0
        else:
            self.scpi_calls += 1

    def query(self, cmd: str, timeout: float = 2.0, multiline: bool = False) -> str:
        _ = (timeout, multiline)
        up = cmd.strip().upper()
        if up == "*IDN?":
            return f"ALIENTEK,EL15-OPEN,MOCK00000001,0.1.16-HW2.0-MOCK-{self.label}"
        if up == "SYST:ERR?":
            return '0,"No error"'
        if up.startswith("DIAG:PERF?"):
            phase = self._current_phase()
            tbl = self._PHASE_BASE[phase]
            parts = []
            for idx, name in enumerate(BUCKET_ORDER):
                cnt, mn, avg, mx = tbl[name]
                if cnt > 0:
                    mn_s = max(1, int(round(mn * self.scale)))
                    avg_s = max(mn_s, int(round(avg * self.scale)))
                    mx_s = max(avg_s, int(round(mx * self.scale)))
                    total = avg_s * cnt
                else:
                    mn_s = mx_s = total = 0
                parts.append(f"{idx},{name},{cnt},{mn_s},{mx_s},{total:016x}")
            toks = up.split()
            if len(toks) == 2:
                return parts[int(toks[1])]
            return ";".join(parts)
        self.scpi_calls += 1
        if up == "MEAS:VOLT?":
            return "12.0000"
        if up.startswith("SYST:HELP:JSON?"):
            return '{"table":"EL15","commands":[]}'
        if up.startswith("SYST:HELP?"):
            return "prot,0,1,1|VOLT:PROT <V>"
        return "0"

    def close(self) -> None:
        pass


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
        raise SystemExit("No EL15 USB-CDC port found (pass --port /dev/cu.usbmodem* or --mock)")
    try:
        from serial.tools import list_ports  # type: ignore
    except ImportError as exc:
        raise SystemExit(
            "Pass --port COMx or install pyserial (`pip install pyserial`) for Windows auto-detection."
        ) from exc
    for info in list_ports.comports():
        if info.vid == EL15_CDC_VID and info.pid == EL15_CDC_PID:
            return info.device
    raise SystemExit("No EL15 USB-CDC COM port (1209:E115) found (pass --port COMx or --mock)")


def open_cdc(port: str):
    return _PosixCdcPort(port) if _HAS_TERMIOS else _PySerialCdcPort(port)


def parse_perf_reply(raw: str, clock_mhz: float) -> dict[str, dict[str, Any]]:
    if not raw:
        raise RuntimeError("Empty DIAG:PERF? reply (is firmware built with EL15_PERF=1?)")
    out: dict[str, dict[str, Any]] = {}
    for item in raw.split(";"):
        item = item.strip()
        if not item:
            continue
        fields = item.split(",")
        if len(fields) != 6:
            raise RuntimeError(f"Malformed DIAG:PERF? bucket: {item!r}")
        idx = int(fields[0])
        name = fields[1]
        cnt = int(fields[2])
        min_cyc = int(fields[3])
        max_cyc = int(fields[4])
        sum_cyc = int(fields[5], 16)
        avg_cyc = (sum_cyc / cnt) if cnt > 0 else 0.0
        out[name] = {
            "idx": idx,
            "count": cnt,
            "min_cyc": min_cyc,
            "avg_cyc": round(avg_cyc, 2),
            "max_cyc": max_cyc,
            "sum_cyc": sum_cyc,
            "min_us": round(min_cyc / clock_mhz, 3),
            "avg_us": round(avg_cyc / clock_mhz, 3),
            "max_us": round(max_cyc / clock_mhz, 3),
        }
    return out


def run_capture(args: argparse.Namespace) -> int:
    clock_mhz = float(args.clock_mhz)
    dwell_s = 0.0 if args.mock else float(args.dwell)

    if args.mock:
        scale = args.mock_scale
        if scale is None:
            low = args.label.lower()
            scale = 1.25 if ("pre" in low or "base" in low) else 1.0
        dev: Any = _MockEl15Port(args.label, scale)
        port_str = "mock"
    else:
        port_str = find_port(args.port)
        dev = open_cdc(port_str)

    phases: dict[str, dict[str, dict[str, Any]]] = {}
    try:
        idn = dev.query("*IDN?")
        if not idn:
            raise RuntimeError("No *IDN? reply from EL15")
        # P1 Safety: always force load OFF before automated screen/key capture
        dev.send_cmd("INP OFF")
        dev.send_cmd("*CLS")
        dev.send_cmd("SYST:DIAG ON")
        err = dev.query("SYST:ERR?")
        if not err.startswith("0,"):
            raise RuntimeError(f"SYST:DIAG ON failed: {err}")

        def _measure_screen(phase_name: str, setup_cmds: list[str], teardown_cmds: list[str]) -> None:
            for c in setup_cmds:
                dev.send_cmd(c)
            if dwell_s > 0.0:
                time.sleep(0.15)
            dev.send_cmd("DIAG:PERF:RES")
            if dwell_s > 0.0:
                time.sleep(dwell_s)
            raw = dev.query("DIAG:PERF?")
            phases[phase_name] = parse_perf_reply(raw, clock_mhz)
            for c in teardown_cmds:
                dev.send_cmd(c)

        _measure_screen("ui_load", ["DIAG:SCR 2"], [])
        _measure_screen("ui_plot", ["DIAG:SCR 3"], [])
        _measure_screen("ui_menu_help", ["DIAG:SCR 6", "DIAG:KEY 10"], ["DIAG:KEY 6"])
        _measure_screen("ui_scpi_topic", ["DIAG:SCR 15"], [])

        # Deterministic SCPI burst phase
        dev.send_cmd("DIAG:SCR 0")
        if dwell_s > 0.0:
            time.sleep(0.15)
        dev.send_cmd("DIAG:PERF:RES")
        for _ in range(20):
            dev.query("MEAS:VOLT?")
        for _ in range(20):
            dev.send_cmd("CURR 1.2345")
        for _ in range(10):
            dev.query('SYST:HELP? "prot",0')
        for _ in range(5):
            dev.query("SYST:HELP:JSON?", multiline=True)
        dev.send_cmd("CURR 0")
        raw_burst = dev.query("DIAG:PERF?")
        phases["scpi_burst"] = parse_perf_reply(raw_burst, clock_mhz)

        final_err = dev.query("SYST:ERR?")
    finally:
        try:
            dev.send_cmd("DIAG:SCR 0")
            dev.send_cmd("SYST:DIAG OFF")
            if not args.mock:
                time.sleep(0.05)
        finally:
            dev.close()

    payload = {
        "schema_version": 1,
        "label": args.label,
        "idn": idn,
        "port": port_str,
        "mock": bool(args.mock),
        "clock_mhz": clock_mhz,
        "dwell_s": dwell_s,
        "final_err": final_err,
        "timestamp_utc": dt.datetime.now(dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "phases": phases,
    }
    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")
    print(f"Captured {len(phases)} phases ({args.label}, mock={args.mock}) -> {out_path}")
    return 0


def _pct_delta(pre: float, post: float) -> str:
    if pre == 0.0:
        return "n/a" if post == 0.0 else "+inf%"
    return f"{((post - pre) / pre) * 100.0:+.1f}%"


def run_compare(args: argparse.Namespace) -> int:
    pre = json.loads(Path(args.pre).read_text(encoding="utf-8"))
    post = json.loads(Path(args.post).read_text(encoding="utf-8"))

    lines: list[str] = []
    lines.append(f"### EL15 DWT->CYCCNT A/B Comparison (`{pre['label']}` vs `{post['label']}`)")
    lines.append("")
    lines.append(
        f"- **Pre:** `{pre['label']}` (`{pre['idn']}`, `{pre['clock_mhz']} MHz`, mock=`{pre['mock']}`)"
    )
    lines.append(
        f"- **Post:** `{post['label']}` (`{post['idn']}`, `{post['clock_mhz']} MHz`, mock=`{post['mock']}`)"
    )
    lines.append("")
    lines.append(
        "| Phase | Bucket | Pre min/avg/max (cyc) | Pre avg/max (µs) | Post min/avg/max (cyc) | Post avg/max (µs) | Avg Δ% | Max Δ% |"
    )
    lines.append("| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |")

    phase_names = list(pre["phases"].keys())
    for p in post["phases"].keys():
        if p not in phase_names:
            phase_names.append(p)

    for phase in phase_names:
        pre_p = pre["phases"].get(phase, {})
        post_p = post["phases"].get(phase, {})
        for bname in BUCKET_ORDER:
            a = pre_p.get(bname)
            b = post_p.get(bname)
            if not a or not b:
                continue
            if a["count"] == 0 and b["count"] == 0:
                continue
            pre_cyc = f"{a['min_cyc']} / {a['avg_cyc']:.0f} / {a['max_cyc']}"
            pre_us = f"{a['avg_us']:.2f} / {a['max_us']:.2f}"
            post_cyc = f"{b['min_cyc']} / {b['avg_cyc']:.0f} / {b['max_cyc']}"
            post_us = f"{b['avg_us']:.2f} / {b['max_us']:.2f}"
            avg_d = _pct_delta(float(a["avg_cyc"]), float(b["avg_cyc"]))
            max_d = _pct_delta(float(a["max_cyc"]), float(b["max_cyc"]))
            lines.append(
                f"| `{phase}` | `{bname}` | {pre_cyc} | {pre_us} | {post_cyc} | {post_us} | {avg_d} | {max_d} |"
            )

    md = "\n".join(lines) + "\n"
    if args.out:
        out_path = Path(args.out)
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_text(md, encoding="utf-8")
    sys.stdout.write(md)
    return 0


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="EL15 DWT->CYCCNT silicon performance A/B tool")
    sub = ap.add_subparsers(dest="cmd", required=True)

    cap = sub.add_parser("capture", help="Capture DWT cycle buckets over USB-CDC (or --mock)")
    cap.add_argument("--port", "-p", default=None, help="USB-CDC device path (auto-detected if omitted)")
    cap.add_argument("--label", required=True, help="Build label (e.g. pre-opt-8922542 or post-opt-HEAD)")
    cap.add_argument("--out", "-o", required=True, help="Output JSON path")
    cap.add_argument("--dwell", type=float, default=1.2, help="Per-screen dwell seconds (default: 1.2)")
    cap.add_argument("--clock-mhz", type=float, default=DEFAULT_CLOCK_MHZ, help="MCU HCLK in MHz (default: 240.0)")
    cap.add_argument("--mock", action="store_true", help="Use deterministic offline mock EL15 responder")
    cap.add_argument("--mock-scale", type=float, default=None, help="Optional cycle scale factor in --mock mode")

    cmp_p = sub.add_parser("compare", help="Compare two captured JSON files as a Markdown table")
    cmp_p.add_argument("pre", help="Baseline JSON capture")
    cmp_p.add_argument("post", help="Candidate JSON capture")
    cmp_p.add_argument("--out", "-o", default=None, help="Optional Markdown report output path")

    args = ap.parse_args(argv)
    if args.cmd == "capture":
        return run_capture(args)
    return run_compare(args)


if __name__ == "__main__":
    raise SystemExit(main())
