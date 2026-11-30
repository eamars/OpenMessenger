"""
Claude-chan's grey figure (ADR-003, gate 3): fonts/claude_chan_grey.txt, square poses of SIZE x SIZE grey (ahead, then
a blink's frames, eyes closing to shut), a line a row of two hex digits a pixel (00 black, ff the glass), the poses
one after another.

    powershell -File tools\\grey_probe\\decode.ps1 -Image <picture> -Out <picture.bgra>     (each picture)
    venv\\Scripts\\python tools\\grey_probe\\figure_grey.py <width> <ahead.bgra> <half.bgra> <shut.bgra> ...
        [--size 56] [--eyes 170,260,460,380] [--out fonts\\claude_chan_grey.txt]

The pictures (the owner's, 2026-12-01): theirs, redrawn by Qwen-Image's edit on their own image service as a
simpler icon zoomed out so all her hair is in the picture, then her eyes half closed and shut by the same edit. The
blink's pictures add only their eyes: the band given by --eyes is taken from them, its edges blended over 16 px, the
rest is the first picture's, so nothing else moves.

To grey, for a small panel:
- the background, the light pixels joined to the picture's edge, becomes exactly the glass: she is cut out, and no
  square shows around her;
- the square she is drawn in: her extent, a margin each side, standing on her lowest pixel; the same for every pose;
- each pixel the average of its square darkened toward its darkest (--line), so thin outlines survive;
- grey weighted to blue (0.2 R, 0.3 G, 0.5 B), so her orange hair is a mid grey against her pale skin; stretched,
  the darkest 2 % black; a light unsharp mask.
"""
import argparse
import sys
from collections import deque
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
MIX = (0.2, 0.3, 0.5)
FEATHER = 16


def load(path, width):
    raw = Path(path).read_bytes()
    height = len(raw) // 4 // width
    return [[tuple(raw[(y * width + x) * 4 + k] for k in (2, 1, 0)) for x in range(width)] for y in range(height)]


def blend_eyes(base, other, box):
    """The other picture's eyes' band over the base, its edges blended."""
    x0, y0, x1, y1 = box
    out = [row[:] for row in base]
    for y in range(max(0, y0 - FEATHER), min(len(base), y1 + FEATHER)):
        for x in range(max(0, x0 - FEATHER), min(len(base[0]), x1 + FEATHER)):
            inside = min(x - x0, x1 - x, y - y0, y1 - y)
            t = 1.0 if inside >= 0 else max(0.0, 1 + inside / FEATHER)
            if t > 0:
                out[y][x] = tuple(round(a * (1 - t) + b * t) for a, b in zip(base[y][x], other[y][x]))
    return out


def background(pic, limit=232):
    """The light pixels joined to the picture's edge."""
    h, w = len(pic), len(pic[0])
    bg = [[False] * w for _ in range(h)]
    todo = deque([(x, 0) for x in range(w)] + [(x, h - 1) for x in range(w)] + [(0, y) for y in range(h)] +
                 [(w - 1, y) for y in range(h)])
    while todo:
        x, y = todo.popleft()
        if 0 <= x < w and 0 <= y < h and not bg[y][x] and min(pic[y][x]) >= limit:
            bg[y][x] = True
            todo.extend([(x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)])
    return bg


def square_of(bg, margin):
    h, w = len(bg), len(bg[0])
    xs = [x for y in range(h) for x in range(w) if not bg[y][x]]
    ys = [y for y in range(h) for x in range(w) if not bg[y][x]]
    side = max(max(xs) - min(xs), max(ys) - min(ys)) * (1 + 2 * margin)
    return (min(xs) + max(xs)) / 2 - side / 2, max(ys) + 1 - side, side


def to_grey(pic, bg, square, size, line, white):
    h, w = len(pic), len(pic[0])
    kr, kg, kb = MIX
    left, top, side = square
    step = side / size
    out = [[None] * size for _ in range(size)]
    for oy in range(size):
        for ox in range(size):
            ya, yb = int(top + oy * step), int(top + (oy + 1) * step)
            xa, xb = int(left + ox * step), int(left + (ox + 1) * step)
            total, dark, n, n_bg = 0.0, 255.0, 0, 0
            for yy in range(ya, max(yb, ya + 1)):
                for xx in range(xa, max(xb, xa + 1)):
                    n += 1
                    if not (0 <= yy < h and 0 <= xx < w) or bg[yy][xx]:
                        total += 255
                        n_bg += 1
                        continue
                    r, g, b = pic[yy][xx]
                    v = kr * r + kg * g + kb * b
                    total += v
                    dark = min(dark, v)
            if n_bg < n:
                avg = total / n
                out[oy][ox] = avg * (1 - line) + dark * line if dark < avg else avg
    return out


def finish(poses, white):
    """Stretched together (the darkest 2 % of the first pose black), sharpened; the background the glass."""
    flat = sorted(v for row in poses[0] for v in row if v is not None)
    lo = flat[len(flat) * 2 // 100]
    done = []
    for img in poses:
        size = len(img)
        g = [[255 if v is None else round(255 * min(1.0, max(0.0, (v - lo) / (white - lo)))) for v in row]
             for row in img]
        sharp = []
        for y in range(size):
            line = []
            for x in range(size):
                if img[y][x] is None:
                    line.append(255)
                    continue
                nb = [g[yy][xx] for yy, xx in ((y - 1, x), (y + 1, x), (y, x - 1), (y, x + 1))
                      if 0 <= yy < size and 0 <= xx < size]
                line.append(min(255, max(0, round(g[y][x] + 0.4 * (g[y][x] - sum(nb) / len(nb))))))
            sharp.append(line)
        done.append(sharp)
    return done


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("width", type=int)
    parser.add_argument("pictures", type=Path, nargs="+", help="ahead, then the blink's frames to shut (.bgra)")
    parser.add_argument("--size", type=int, default=56)
    parser.add_argument("--eyes", default="170,260,460,380")
    parser.add_argument("--line", type=float, default=0.4)
    parser.add_argument("--white", type=float, default=225)
    parser.add_argument("--margin", type=float, default=0.03)
    parser.add_argument("--out", type=Path, default=REPO / "fonts" / "claude_chan_grey.txt")
    args = parser.parse_args()
    box = tuple(int(v) for v in args.eyes.split(","))
    base = load(args.pictures[0], args.width)
    pictures = [base] + [blend_eyes(base, load(path, args.width), box) for path in args.pictures[1:]]
    bg = background(base)
    square = square_of(bg, args.margin)
    poses = finish([to_grey(pic, bg, square, args.size, args.line, args.white) for pic in pictures], args.white)
    args.out.write_text("".join("".join(f"{v:02x}" for v in row) + "\n" for pose in poses for row in pose))
    print(args.out, f"{len(poses)} poses of {args.size} x {args.size}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
