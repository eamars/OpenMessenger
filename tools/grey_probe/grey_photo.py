"""Sends a 128 x 64 grey picture (shrink.ps1's text, 0-255) to the grey probe and shows it.

Args: port, picture.txt, seconds, hz, steps, dither (0|1), [gamma]. The picture's tones are stretched to the full
range (the 1st to the 99th percentile), then mapped to steps + 1 levels, by rounding or by Floyd-Steinberg error
diffusion; the panel shows a lit pixel as ink (dark), so bright is level 0.
"""
import sys
import time

import serial

port_name, path, seconds, hz = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
steps, dither = int(sys.argv[5]), sys.argv[6] == "1"
gamma = float(sys.argv[7]) if len(sys.argv) > 7 else 1.0

grey = [[int(v) for v in line.split()] for line in open(path, encoding="utf-8-sig") if line.strip()]
flat = sorted(v for row in grey for v in row)
lo, hi = flat[len(flat) // 100], flat[len(flat) * 99 // 100]
ink = [[(1.0 - min(1.0, max(0.0, (v - lo) / max(1, hi - lo))) ** gamma) * steps for v in row] for row in grey]
levels = [[0] * 128 for _ in range(64)]
for y in range(64):
    for x in range(128):
        want = ink[y][x]
        got = min(steps, max(0, round(want)))
        levels[y][x] = got
        if dither:
            err = want - got
            for dx, dy, w in ((1, 0, 7), (-1, 1, 3), (0, 1, 5), (1, 1, 1)):
                if 0 <= x + dx < 128 and y + dy < 64:
                    ink[y + dy][x + dx] += err * w / 16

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
            if text.startswith("@grey") or text.startswith("@err"):
                print(time.strftime("%H:%M:%S"), text, flush=True)
            if text.startswith("@ok") or text.startswith("@err"):
                return text.startswith("@ok")
    print("no reply to", line[:40], flush=True)
    return False


for first in range(0, 64, 8):
    digits = "".join(format(v, "x") for row in levels[first:first + 8] for v in row)
    if not command(f"greyimg {first} {digits}", 5):
        sys.exit(1)
print(time.strftime("%H:%M:%S"), f"showing for {seconds} s at {hz} Hz, {steps} steps, dither {dither}", flush=True)
command(f"grey {seconds} {hz} 2 {steps}", seconds + 10)
