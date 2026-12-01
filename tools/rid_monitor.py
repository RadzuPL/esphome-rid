#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Show the esphome-rid sniffer's UART output in a readable form.

Usage: rid_monitor.py /dev/ttyUSB0 [--baud 115200] [--raw]

Validates the CRC of every line (docs/protocol.md), drops the ROM boot log,
and prints hello/stat/drone/lost frames. Needs pyserial (pip install pyserial).
"""
import argparse
import json
import sys
import time


def crc16_ccitt_false(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def parse_frame(line: bytes):
    """Return the decoded JSON object, or None if the line is not a valid frame."""
    line = line.rstrip(b"\r\n")
    if len(line) < 7 or not line.startswith(b"{") or line[-5:-4] != b"*":
        return None
    try:
        want = int(line[-4:], 16)
    except ValueError:
        return None
    body = line[:-5]
    if crc16_ccitt_false(body) != want:
        return None
    try:
        return json.loads(body)
    except ValueError:
        return None


def describe(f: dict) -> str:
    t = f.get("t")
    if t == "drone":
        pos = f"{f['lat']:.6f},{f['lon']:.6f}" if "lat" in f else "no position"
        h = f" h={f['h']}m" if "h" in f else ""
        return (f"DRONE {f.get('id', '?'):<22} {f.get('src', '?'):<11} rssi={f.get('rssi')} "
                f"ch={f.get('ch', '-')} {pos}{h} op={f.get('op_id', '-')}")
    if t == "stat":
        rx = " ".join(f"{k}={v}" for k, v in f.get("rx", {}).items())
        return f"stat  up={f.get('up')}s drones={f.get('drones')} {rx} heap={f.get('heap')}"
    if t == "hello":
        return f"HELLO fw={f.get('fw')} chip={f.get('chip')} reset={f.get('reset')} proto={f.get('proto')}"
    if t == "lost":
        return f"lost  {f.get('key')}"
    return json.dumps(f)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("port")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--raw", action="store_true", help="print valid frames as JSON")
    args = ap.parse_args()
    try:
        import serial  # noqa: PLC0415
    except ImportError:
        print("pyserial missing: pip install pyserial", file=sys.stderr)
        return 2
    bad = 0
    with serial.Serial(args.port, args.baud, timeout=1) as port:
        while True:
            line = port.readline()
            if not line:
                continue
            frame = parse_frame(line)
            if frame is None:
                if line.startswith(b"{"):
                    bad += 1
                    print(f"[bad CRC #{bad}] {line!r}", file=sys.stderr)
                continue
            stamp = time.strftime("%H:%M:%S")
            print(stamp, json.dumps(frame) if args.raw else describe(frame), flush=True)


if __name__ == "__main__":
    sys.exit(main())
