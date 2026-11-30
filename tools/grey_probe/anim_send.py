"""Console steps for the driver's demos (ADR-003), each waited for in full.

    anim_send.py <port> gif <frames.txt>          sends a clip (gif2grey.ps1's or pan2grey.ps1's: a frame a line,
                                                  base64 of 8192 grey bytes), kept in PSRAM until a restart
    anim_send.py <port> run <command>...          runs `demo ...` commands one after another, a 4 s gap between:
                                                  "demo 20 clip bayer 24", "demo 30 ray"
"""
import base64
import sys
import time

import serial

port = serial.Serial()
port.port = sys.argv[1]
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
    print("no reply to", line[:50], flush=True)
    return False


# Wait for anything still running: `state` is answered only after it
command("state", 330)

if sys.argv[2] == "gif":
    frames = [base64.b64decode(line.strip()) for line in open(sys.argv[3], encoding="utf-8-sig") if line.strip()]
    start = time.monotonic()
    for n, frame in enumerate(frames[:64]):
        for part in range(4):
            data = base64.b64encode(frame[part * 2048:(part + 1) * 2048]).decode()
            if not command(f"clip {n} {part} {data}", 5):
                sys.exit(1)
    print(f"{min(len(frames), 64)} frames sent in {time.monotonic() - start:.0f} s", flush=True)
else:
    for n, line in enumerate(sys.argv[3:]):
        if n:
            time.sleep(4)
        seconds = int(line.split()[1])
        print(time.strftime("%H:%M:%S"), line, flush=True)
        command(line, seconds + 10)
