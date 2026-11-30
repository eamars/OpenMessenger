"""
Claude-chan's grey figure (ADR-003, gate 3) from a picture: fonts/claude_chan_grey.txt, two poses of 48 x 48 grey,
ahead and blinking, a line a row of two hex digits a pixel (00 black, ff the glass), the poses one after the other.

    powershell -File tools\\grey_probe\\decode.ps1 -Image <picture> -Out <picture.bgra>
    venv\\Scripts\\python tools\\grey_probe\\figure_grey.py <picture.bgra> <width> [--out fonts\\claude_chan_grey.txt]

How (the owner chose it from three, 2026-12-01): grey weighted to blue (0.2 R, 0.3 G, 0.5 B), so her orange hair is a
mid grey against her pale skin; her face cropped closer (a square of 500 px from (70, 55) of the 627 px picture);
each pixel the average of its square; the darkest 2 % black, the paper and anything as light the glass; an unsharp
mask for the lines the scaling softened. The blink: each eye covered with her skin, a closed lid drawn.
"""
import argparse
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
SIZE = 48
CROP = (70, 55, 500)
MIX = (0.2, 0.3, 0.5)
WHITE = 225
# Each eye: its rows and columns covered, and the closed lid's row (its ends a row higher)
EYES = [((24, 33), (8, 16), 28), ((26, 34), (25, 36), 29)]


def grey_of(raw, width):
    kr, kg, kb = MIX
    return [[kr * raw[(y * width + x) * 4 + 2] + kg * raw[(y * width + x) * 4 + 1] + kb * raw[(y * width + x) * 4]
             for x in range(width)] for y in range(len(raw) // 4 // width)]


def area(lum, x0, y0, size):
    out = [[0.0] * SIZE for _ in range(SIZE)]
    step = size / SIZE
    for oy in range(SIZE):
        for ox in range(SIZE):
            ya, yb = int(y0 + oy * step), int(y0 + (oy + 1) * step)
            xa, xb = int(x0 + ox * step), int(x0 + (ox + 1) * step)
            cells = [lum[yy][xx] for yy in range(ya, max(yb, ya + 1)) for xx in range(xa, max(xb, xa + 1))]
            out[oy][ox] = sum(cells) / len(cells)
    return out


def stretch(img):
    flat = sorted(v for row in img for v in row)
    lo = flat[len(flat) * 2 // 100]
    return [[round(255 * min(1.0, max(0.0, (v - lo) / (WHITE - lo)))) for v in row] for row in img]


def sharpen(img, k=0.6):
    out = []
    for y in range(SIZE):
        line = []
        for x in range(SIZE):
            nb = [img[yy][xx] for yy, xx in ((y - 1, x), (y + 1, x), (y, x - 1), (y, x + 1))
                  if 0 <= yy < SIZE and 0 <= xx < SIZE]
            line.append(min(255, max(0, round(img[y][x] + k * (img[y][x] - sum(nb) / len(nb))))))
        out.append(line)
    return out


def blink_of(ahead):
    blink = [row[:] for row in ahead]
    skin = max(ahead[31][18:22])
    lid = min(ahead[25][8:16])
    for (y0, y1), (x0, x1), lid_row in EYES:
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                blink[y][x] = skin
        for x in range(x0, x1 + 1):
            blink[lid_row - (1 if x in (x0, x1) else 0)][x] = lid
        blink[lid_row - 2][x1 if x1 > SIZE // 2 - 4 else x0] = lid
    return blink


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("bgra", type=Path)
    parser.add_argument("width", type=int)
    parser.add_argument("--out", type=Path, default=REPO / "fonts" / "claude_chan_grey.txt")
    args = parser.parse_args()
    lum = grey_of(args.bgra.read_bytes(), args.width)
    ahead = sharpen(stretch(area(lum, *CROP)))
    poses = [ahead, blink_of(ahead)]
    args.out.write_text("".join("".join(f"{v:02x}" for v in row) + "\n" for pose in poses for row in pose))
    print(args.out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
