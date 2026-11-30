"""
A 128 x 64 one-bit panel drawn with the screen's own fonts, for mock-ups of the unit's screen (ADR-010; the skill
`.agents/skills/embedded-ui-design`). Every glyph is the BDF file's bitmap, the same the firmware's fonts are made
from, so a mock-up is what the unit can draw. Taken from the OpenTrickler firmware's tools/ui_mock/panel.py, with
Unicode glyphs (the Chinese font), a box for a character the font lacks, and bold by a second strike.

Fonts are the BDF files in fonts/ (`Font.bdf("helvB08")`). A face to try is added there as its BDF file.
Lit pixels are drawn light on a dark glass, as the mini 12864's negative glass shows them, or dark on the lit glass
with write_sheet's bright (the pager's whole UI, ADR-001), as rc_run.py's snaps
draw them.

A screen with grey (ADR-003) is a GreyPanel: a byte a pixel as the unit's driver takes it, 0 black to 255 the glass,
so a mock-up of grey compares with the unit's snap byte for byte. write_sheet draws both kinds.

A font's glyphs, to check letters that may be confused (u v, I l 1, 0 O):
    venv\\Scripts\\python tools\\ui_mock\\panel.py glyphs helvR08 "uvwIl10O"
"""
import argparse
import struct
import sys
import zlib
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
BDF_DIR = REPO / "fonts"
W, H = 128, 64


class Font:
    """A font's glyphs: code -> {"dx", "w", "h", "xoff", "yoff", "rows"}, rows MSB first, w bits each."""

    def __init__(self, name, glyphs):
        """
        Args:
            name: the font's name.
            glyphs: its glyphs, as the class holds them.
        """
        self.name = name
        self.glyphs = glyphs
        caps = [glyphs[ord(c)] for c in "H0" if ord(c) in glyphs]
        self.cap = max(g["h"] + g["yoff"] for g in caps)
        self.descent = max(-g["yoff"] for code, g in glyphs.items() if 32 <= code < 127)

    @classmethod
    def bdf(cls, name):
        """
        A font from its BDF file in fonts/.

        Args:
            name: the file's name without .bdf ("helvB08").

        Returns:
            The Font.
        """
        glyphs = {}
        raw = (BDF_DIR / f"{name}.bdf").read_bytes()
        try:
            text = raw.decode("utf-8")
        except UnicodeDecodeError:
            text = raw.decode("latin-1")
        lines = iter(text.splitlines())
        for line in lines:
            if not line.startswith("STARTCHAR"):
                continue
            glyph = {}
            for line in lines:
                words = line.split()
                if not words:
                    continue
                if words[0] == "ENCODING":
                    glyph["code"] = int(words[-1])
                elif words[0] == "DWIDTH":
                    glyph["dx"] = int(words[1])
                elif words[0] == "BBX":
                    glyph["w"], glyph["h"], glyph["xoff"], glyph["yoff"] = (int(word) for word in words[1:5])
                elif words[0] == "BITMAP":
                    rows = []
                    for _ in range(glyph["h"]):
                        hex_row = next(lines).strip()
                        rows.append(int(hex_row, 16) >> (len(hex_row) * 4 - glyph["w"]) if glyph["w"] else 0)
                    glyph["rows"] = rows
                elif words[0] == "ENDCHAR":
                    break
            if "code" in glyph and "rows" in glyph and glyph["code"] >= 0:
                glyphs[glyph["code"]] = glyph
        return cls(name, glyphs)

    @classmethod
    def load(cls, name):
        """
        A font by name: its BDF file in fonts/.

        Args:
            name: "helvB08".

        Returns:
            The Font.
        """
        if not (BDF_DIR / f"{name}.bdf").exists():
            raise KeyError(f"no font {name}: add its BDF file to {BDF_DIR}")
        return cls.bdf(name)

    def glyph(self, char):
        """
        Args:
            char: a character.

        Returns:
            Its glyph, or a box as large as the font's "0" when the font has none.
        """
        found = self.glyphs.get(ord(char))
        if found:
            return found
        zero = self.glyphs[ord("0")]
        w, h = zero["w"], zero["h"]
        rows = [(1 << w) - 1] + [(1 << (w - 1)) | 1] * (h - 2) + [(1 << w) - 1]
        return {"dx": zero["dx"], "w": w, "h": h, "xoff": zero["xoff"], "yoff": zero["yoff"], "rows": rows}

    def width(self, text, bold=False):
        """
        Args:
            text: a line of text.
            bold: drawn bold (a second strike a pixel to the right, a pixel more advance a glyph).

        Returns:
            Its advance in pixels.
        """
        return sum(self.glyph(char)["dx"] + (1 if bold else 0) for char in text)


class Panel:
    """The 128 x 64 panel's pixels, True for lit."""

    def __init__(self):
        self.px = [[False] * W for _ in range(H)]

    def set(self, x, y, lit=True):
        """A pixel, ignored outside the panel."""
        if 0 <= x < W and 0 <= y < H:
            self.px[y][x] = lit

    def rect(self, x, y, w, h, lit=True):
        """A filled rectangle."""
        for yy in range(y, y + h):
            for xx in range(x, x + w):
                self.set(xx, yy, lit)

    def frame(self, x, y, w, h):
        """A rectangle's outline."""
        for xx in range(x, x + w):
            self.set(xx, y)
            self.set(xx, y + h - 1)
        for yy in range(y, y + h):
            self.set(x, yy)
            self.set(x + w - 1, yy)

    def hline(self, x, y, w):
        """A horizontal line."""
        for xx in range(x, x + w):
            self.set(xx, y)

    def text(self, font, x, base, text, lit=True, align="left", right=W, bold=False, clip=W):
        """
        A line of text, its baseline at `base`.

        Args:
            font: a Font.
            x: its left edge (align "left").
            base: the baseline's row.
            text: the text.
            lit: False to draw it unlit, on a lit box.
            align: "left", "right" (its right edge at `right`) or "center" (on the panel).
            right: the right edge for align "right".
            bold: a second strike a pixel to the right.
            clip: nothing drawn from this column on.

        Returns:
            Its width in pixels.
        """
        width = font.width(text, bold)
        if align == "right":
            x = right - width
        elif align == "center":
            x = (W - width) // 2
        for char in text:
            glyph = font.glyph(char)
            top = base - (glyph["h"] + glyph["yoff"]) + 1
            for r, row in enumerate(glyph["rows"]):
                for c in range(glyph["w"]):
                    if (row >> (glyph["w"] - 1 - c)) & 1:
                        for dx in ((0, 1) if bold else (0,)):
                            if x + glyph["xoff"] + c + dx < clip:
                                self.set(x + glyph["xoff"] + c + dx, top + r, lit)
            x += glyph["dx"] + (1 if bold else 0)
        return width

    def icon(self, x, y, art, lit=True):
        """An icon drawn as text rows, '#' a lit pixel, its top left at (x, y)."""
        for r, row in enumerate(art):
            for c, char in enumerate(row):
                if char == "#":
                    self.set(x + c, y + r, lit)


class GreyPanel:
    """The 128 x 64 panel in grey, as the driver's framebuffer holds it (ADR-003): v[y][x] from 0 (black) to 255 (the
    glass at its brightest), as the eye sees it on the bright glass."""

    def __init__(self, fill=255):
        self.v = [[fill] * W for _ in range(H)]

    @classmethod
    def of(cls, panel):
        """A one-bit Panel in grey: ink black, the rest the glass."""
        out = cls()
        out.v = [[0 if lit else 255 for lit in row] for row in panel.px]
        return out

    def set(self, x, y, grey):
        """A pixel, ignored outside the panel."""
        if 0 <= x < W and 0 <= y < H:
            self.v[y][x] = grey

    def rect(self, x, y, w, h, grey):
        """A filled rectangle."""
        for yy in range(y, y + h):
            for xx in range(x, x + w):
                self.set(xx, yy, grey)

    def frame(self, x, y, w, h, grey):
        """A rectangle's outline."""
        self.rect(x, y, w, 1, grey)
        self.rect(x, y + h - 1, w, 1, grey)
        self.rect(x, y, 1, h, grey)
        self.rect(x + w - 1, y, 1, h, grey)

    def circle(self, cx, cy, radius, grey):
        """A filled circle: the pixels within `radius` of the centre."""
        for y in range(-radius, radius + 1):
            for x in range(-radius, radius + 1):
                if x * x + y * y <= radius * radius:
                    self.set(cx + x, cy + y, grey)

    def text(self, font, x, base, text, grey=0):
        """A line of text in one grey, its baseline at `base`, as Panel.text draws it. Returns its width."""
        start = x
        for char in text:
            glyph = font.glyph(char)
            top = base - (glyph["h"] + glyph["yoff"]) + 1
            for r, row in enumerate(glyph["rows"]):
                for c in range(glyph["w"]):
                    if (row >> (glyph["w"] - 1 - c)) & 1:
                        self.set(x + glyph["xoff"] + c, top + r, grey)
            x += glyph["dx"]
        return x - start


def greys(panel, bright):
    """A panel's pixels as the glass shows them, 0 dark to 255 light, a list of rows."""
    if isinstance(panel, GreyPanel):
        return [row[:] if bright else [255 - v for v in row] for row in panel.v]
    return [[(0 if lit else 255) if bright else (255 if lit else 0) for lit in row] for row in panel.px]


def write_sheet(path, panels, captions=None, caption_font=None, scale=3, gap=20, columns=4, bright=False):
    """
    Panels side by side on a sheet, each with a caption under it, as a greyscale PNG: the panel's glass near black,
    lit pixels light grey, as the mini 12864's negative glass shows them.

    Args:
        path: the PNG written.
        panels: the Panels.
        captions: a line under each, or None.
        caption_font: the Font of the captions.
        scale: screen pixels to sheet pixels.
        gap: the space around each panel, in sheet pixels.
        columns: panels in a row.
        bright: the glass lit and the pixels dark, as the panel's own inversion shows them (the pager's whole
            UI, ADR-001).
    """
    cols = min(columns, len(panels))
    rows = (len(panels) + cols - 1) // cols
    cap_h = 24 if captions else 0
    sheet_w = cols * W * scale + (cols + 1) * gap
    sheet_h = rows * (H * scale + cap_h) + (rows + 1) * gap
    img = [[255] * sheet_w for _ in range(sheet_h)]
    for idx, panel in enumerate(panels):
        ox = gap + (idx % cols) * (W * scale + gap)
        oy = gap + (idx // cols) * (H * scale + cap_h + gap)
        shown = greys(panel, bright)
        for y in range(H * scale):
            for x in range(W * scale):
                # The glass's range on paper: black as 34, the lit glass as 222
                img[oy + y][ox + x] = 34 + shown[y // scale][x // scale] * (222 - 34) // 255
        for x in range(-2, W * scale + 2):
            img[oy - 2][ox + x] = img[oy + H * scale + 1][ox + x] = 120
        for y in range(-2, H * scale + 2):
            img[oy + y][ox - 2] = img[oy + y][ox + W * scale + 1] = 120
        if captions and caption_font and captions[idx]:
            x = ox
            for char in captions[idx]:
                glyph = caption_font.glyph(char)
                top = oy + H * scale + 6 + 14 - (glyph["h"] + glyph["yoff"])
                for r, row in enumerate(glyph["rows"]):
                    for c in range(glyph["w"]):
                        if (row >> (glyph["w"] - 1 - c)) & 1 and x + glyph["xoff"] + c < ox + W * scale:
                            img[top + r][x + glyph["xoff"] + c] = 60
                x += glyph["dx"]
    raw = bytearray()
    for row in img:
        raw.append(0)
        raw.extend(row)

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    header = struct.pack(">IIBBBBB", sheet_w, sheet_h, 8, 0, 0, 0, 0)
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(bytes(raw), 9))
                           + chunk(b"IEND", b""))


def print_glyphs(font, chars):
    """
    Glyphs side by side as text, on one baseline, to check letters that may be confused.

    Args:
        font: a Font.
        chars: the characters.
    """
    top_row = max(font.glyph(c)["h"] + font.glyph(c)["yoff"] for c in chars)
    bottom_row = min(font.glyph(c)["yoff"] for c in chars)
    print(f"{font.name}: cap {font.cap}, descent {font.descent}")
    for level in range(top_row, bottom_row, -1):
        line = []
        for char in chars:
            glyph = font.glyph(char)
            r = glyph["h"] + glyph["yoff"] - level
            row = glyph["rows"][r] if 0 <= r < glyph["h"] else 0
            line.append("".join("#" if (row >> (glyph["w"] - 1 - c)) & 1 else "." for c in range(glyph["w"])))
        print("  ".join(line))


def read_snap(path, scale=4):
    """
    A snap of the unit's screen (rc_run.py's PNG: one bit a pixel, each screen pixel `scale` by `scale`, lit light)
    as a Panel.

    Args:
        path: the PNG.
        scale: its pixels to a screen pixel.

    Returns:
        The Panel.
    """
    data = Path(path).read_bytes()
    at, idat, width = 8, b"", 0
    while at < len(data):
        length, tag = struct.unpack(">I4s", data[at:at + 8])
        if tag == b"IHDR":
            width = struct.unpack(">I", data[at + 8:at + 12])[0]
        elif tag == b"IDAT":
            idat += data[at + 8:at + 8 + length]
        at += 12 + length
    raw = zlib.decompress(idat)
    stride = 1 + (width + 7) // 8
    panel = Panel()
    for y in range(H):
        line = raw[y * scale * stride + 1:(y * scale + 1) * stride]
        for x in range(W):
            bit = (line[(x * scale) // 8] >> (7 - (x * scale) % 8)) & 1
            panel.px[y][x] = bit == 1
    return panel


def main():
    """
    The command line: `glyphs <font> <characters>` (a BDF file's name in fonts/), or `sheet <out.png>
    <snap.png>...`, the unit's snaps on one sheet, each captioned with its file's name, to set beside the mock-ups.

    Returns:
        The exit code.
    """
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    glyphs = sub.add_parser("glyphs", help="print a font's glyphs")
    glyphs.add_argument("font", help="a BDF file's name in fonts/ (helvB08)")
    glyphs.add_argument("chars")
    sheet = sub.add_parser("sheet", help="the unit's snaps on one sheet")
    sheet.add_argument("out", type=Path)
    sheet.add_argument("snaps", type=Path, nargs="+")
    args = parser.parse_args()
    if args.command == "glyphs":
        print_glyphs(Font.load(args.font), args.chars)
        return 0
    panels = [read_snap(path) for path in args.snaps]
    write_sheet(args.out, panels, [path.stem for path in args.snaps], Font.bdf("helvR14"))
    print(args.out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
