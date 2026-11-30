"""Sends a 128 x 64 grey picture (shrink.ps1's text, 0-255) to the unit as a clip of one frame, and shows it with the
driver's demo (ADR-003): `demo <s> picture`, diffused, through the driver's tone curve.

Args: port, picture.txt, seconds. The picture's tones are stretched to the full range (the 1st to the 99th
percentile) first, as the probes did.
"""
import base64
import sys
import time

import serial

port_name, path, seconds = sys.argv[1], sys.argv[2], int(sys.argv[3])

grey = [[int(v) for v in line.split()] for line in open(path, encoding="utf-8-sig") if line.strip()]
flat = sorted(v for row in grey for v in row)
lo, hi = flat[len(flat) // 100], flat[len(flat) * 99 // 100]
pixels = bytes(min(255, max(0, round((v - lo) * 255 / max(1, hi - lo)))) for row in grey for v in row)

port = serial.Serial()
port.port = port_name
port.baudrate = 115200
port.dtr = False
port.rts = False
port.timeout = 0.1
port.open()


def command(line, limit):
    port.write((line + "\n").encode())
    end = time.monotonic() + limit
    buf = b""
    while time.monotonic() < end:
        buf += port.read(4096)
        while b"\n" in buf:
            got, buf = buf.split(b"\n", 1)
            text = got.decode("utf-8", "replace").strip()
            if text.startswith("@demo") or text.startswith("@err"):
                print(time.strftime("%H:%M:%S"), text, flush=True)
            if text.startswith("@ok") or text.startswith("@err"):
                return text.startswith("@ok")
    print("no reply to", line[:40], flush=True)
    return False


for part in range(4):
    if not command(f"clip 0 {part} {base64.b64encode(pixels[part * 2048:(part + 1) * 2048]).decode()}", 5):
        sys.exit(1)
print(time.strftime("%H:%M:%S"), f"showing for {seconds} s", flush=True)
command(f"demo {seconds} picture", seconds + 10)
