"""
The hello animated in grey (ADR-003, gate 3): Claude-chan rises, the bubble fades in, the name types itself, she
looks about, blinks and breathes, and dips as the message comes. Drawn frame by frame onto the driver's grey (0 black,
255 the glass), so the unit's snap of a frame equals the mock's byte for byte. Every step is integer arithmetic, the
same in C (main/ui/views.c's views_hello_frame) as here.

    venv\\Scripts\\python tools\\ui_mock\\hello_12864.py [--out <folder>]

writes a sheet of frames and an animated PNG of the whole hello (any browser plays it).

She is the owner's picture in grey (fonts/claude_chan_grey.txt, made by tools/grey_probe/figure_grey.py): square
poses, ahead then a blink's frames to shut, cut out on the glass, standing on the panel's bottom edge.

The scene, 60 frames at 30 a second (the hello's 2 s, as before):
  0-17   she rises from below the panel to stand on its edge, eased out; between rows her edges are softer, a
         pixel's darkness shared between the two rows it falls across; settled she is sharp
  18-26  the bubble fades in over her
  27-38  her name types itself, a letter at a time; then "has a message!"
  31-34  she blinks (eyes closing through the blink's poses, shut for two frames, opening), and again at 46-49
  18-53  she breathes: half a pixel up and back in a second
  54-59  she dips, eased in, as the message comes
"""
import argparse
import struct
import sys
import zlib
from pathlib import Path

from panel import Font, GreyPanel, H, REPO, W, write_sheet

import pager_12864 as pager

CAPTION = Font.bdf("helvR14")
DEFAULT_OUT = REPO / "docs" / "developments_plans" / "ADR-003-grey_driver" / "mockups"

FRAMES = 60
FPS = 30
RISE_END = 17           # the last frame of the rise
FADE_END = 26           # of the bubble's fade
TYPE_END = 38           # of the name's typing
BREATH_END = 53
STROKES = ((1, 1), (2, 2), (5, 0), (5, 1))
# Her picture: square poses of SIZE x SIZE, a line a row of two hex digits a pixel, the poses one after another:
# ahead, then the blink's frames, eyes closing to shut
FIGURE_ROWS = (REPO / "fonts" / "claude_chan_grey.txt").read_text().split()
SIZE = len(FIGURE_ROWS[0]) // 2
FIGURE = [[[int(row[i:i + 2], 16) for i in range(0, 2 * SIZE, 2)] for row in FIGURE_ROWS[pose * SIZE:(pose + 1) * SIZE]]
          for pose in range(len(FIGURE_ROWS) // SIZE)]
FIGURE_X = W - SIZE - 2
# A blink: the poses through to shut and back, a frame each, shut for two (133 ms in all with three poses)
BLINKS = (31, 46)


def figure_top(f):
    """Her top row in 1/256 px at frame f: the rise (to stand on the panel's bottom edge), the breath, the dip."""
    rest = (H - SIZE) * 256
    if f <= RISE_END:
        p = f * 1024 // RISE_END
        q = 1024 - p
        eased = 1024 - q * q * q // 1048576
        return H * 256 - SIZE * 256 * eased // 1024
    if f <= BREATH_END:
        phase = (f - RISE_END - 1) % 30
        return rest - (15 - abs(phase - 15)) * 128 // 15
    k = f - BREATH_END
    return rest + 24 * 256 * k * k // 36


def pose_at(f):
    """Her pose at frame f: ahead, or a blink's frame (closing through the poses, shut for two frames, opening)."""
    shut = len(FIGURE) - 1
    for start in BLINKS:
        step = f - start
        sequence = list(range(1, shut + 1)) + [shut] + list(range(shut - 1, 0, -1))
        if 0 <= step < len(sequence):
            return sequence[step]
    return 0


def bubble_alpha(f):
    """The bubble's share, 0 to 256."""
    if f <= RISE_END:
        return 0
    if f >= FADE_END:
        return 256
    return (f - RISE_END) * 256 // (FADE_END - RISE_END)


def typed(f, n):
    """The name's characters shown at frame f, of n."""
    if f <= FADE_END:
        return 0
    return min(n, ((f - FADE_END) * n + (TYPE_END - FADE_END) - 1) // (TYPE_END - FADE_END))


def text(panel, font, x, base, string, bold=False):
    """Text in black, struck twice for bold, as the unit draws it."""
    for char in string:
        glyph = font.glyph(char)
        top = base - (glyph["h"] + glyph["yoff"]) + 1
        for r, row in enumerate(glyph["rows"]):
            for c in range(glyph["w"]):
                if (row >> (glyph["w"] - 1 - c)) & 1:
                    for dx in ((0, 1) if bold else (0,)):
                        panel.set(x + glyph["xoff"] + c + dx, top + r, 0)
        x += glyph["dx"] + (1 if bold else 0)


def hello_frame(faces, sender, f):
    """
    The hello at frame f (0 to FRAMES - 1).

    Returns:
        A GreyPanel.
    """
    p = GreyPanel()
    # Her: each pixel's darkness (255 less its grey) shared between the two rows its sub-pixel place falls across
    top = figure_top(f)
    art = FIGURE[pose_at(f)]
    ink = [[0] * W for _ in range(H + 1)]
    for r, row in enumerate(art):
        y = top + r * 256
        whole, part = y // 256, y % 256
        for c, grey in enumerate(row):
            dark = 255 - grey
            if dark == 0:
                continue
            if 0 <= whole < H:
                ink[whole][FIGURE_X + c] += dark * (256 - part)
            if part and 0 <= whole + 1 < H:
                ink[whole + 1][FIGURE_X + c] += dark * part
    for y in range(H):
        for x in range(W):
            if ink[y][x]:
                p.v[y][x] = 255 - min(255 * 256, ink[y][x]) // 256

    alpha = bubble_alpha(f)
    if alpha == 0:
        return p
    name, cx, cy, shape = pager.bubble(faces, sender)

    def blend(x, y, target):
        p.v[y][x] = (p.v[y][x] * (256 - alpha) + target * alpha) // 256

    for y in range(H):
        for x in range(W):
            if shape(x, y):
                edge = any(not shape(nx, ny) for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)))
                blend(x, y, 0 if edge else 255)
    for x, y in STROKES:
        blend(x, y, 0)
    shown = typed(f, len(name))
    if shown:
        text(p, faces.body, round(cx - faces.body.width(name, bold=True) / 2), cy - 1, name[:shown], bold=True)
    if f > TYPE_END:
        text(p, faces.small, round(cx - faces.small.width(pager.HELLO_WORDS) / 2), cy + 10, pager.HELLO_WORDS)
    return p


def write_apng(path, panels, scale=3, fps=FPS):
    """The frames as an animated PNG, looped, as the glass shows them (dark ink on the lit glass)."""
    width, height = W * scale, H * scale

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    def raw(panel):
        out = bytearray()
        for y in range(height):
            out.append(0)
            for x in range(width):
                out.append(34 + panel.v[y // scale][x // scale] * (222 - 34) // 255)
        return zlib.compress(bytes(out), 9)

    data = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0))
    data += chunk(b"acTL", struct.pack(">II", len(panels), 0))
    seq = 0
    for idx, panel in enumerate(panels):
        data += chunk(b"fcTL", struct.pack(">IIIIIHHBB", seq, width, height, 0, 0, 1, fps, 0, 0))
        seq += 1
        if idx == 0:
            data += chunk(b"IDAT", raw(panel))
        else:
            data += chunk(b"fdAT", struct.pack(">I", seq) + raw(panel))
            seq += 1
    data += chunk(b"IEND", b"")
    Path(path).write_bytes(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    faces = pager.Faces(pager.BODY_12, pager.SMALL_10)
    frames = [hello_frame(faces, "Claude", f) for f in range(FRAMES)]
    picked = [2, 6, 10, 17, 24, 29, 31, 32, 34, 38, 44, 57]
    write_sheet(args.out / "hello_12864.png", [frames[f] for f in picked],
                [f"frame {f}, {f * 1000 // FPS} ms" for f in picked], CAPTION, scale=3, columns=4, bright=True)
    write_apng(args.out / "hello_12864_anim.png", frames + [frames[-1]] * 15)
    print(args.out / "hello_12864.png")
    return 0


if __name__ == "__main__":
    sys.exit(main())
