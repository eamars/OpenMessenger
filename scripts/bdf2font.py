"""
A BDF bitmap font as the firmware's font blob (ADR-001): every glyph, made at build time by main/CMakeLists.txt, so
the unit draws from the same file the mock-ups read (tools/ui_mock/panel.py).

    python scripts/bdf2font.py <font.bdf> <out.bin>

The blob, little-endian:
    "OMF1", the glyph count (u32);
    the index, sorted by code point, 16 bytes a glyph: code (u32), the bitmap's byte offset from the bitmaps' start
    (u32), dx (u8), w (u8), h (u8), xoff (i8), yoff (i8), 3 bytes of zero;
    the bitmaps: each glyph's w * h bits row by row, MSB first, from a byte boundary.

Standard library only: it runs in ESP-IDF's Python.
"""
import struct
import sys
from pathlib import Path


def read_bdf(path):
    """
    Returns:
        {code: (dx, w, h, xoff, yoff, rows)}, rows as integers of w bits, MSB the leftmost pixel.
    """
    raw = Path(path).read_bytes()
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError:
        text = raw.decode("latin-1")
    glyphs = {}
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
            glyphs[glyph["code"]] = (glyph["dx"], glyph["w"], glyph["h"], glyph["xoff"], glyph["yoff"], glyph["rows"])
    return glyphs


def pack(glyphs):
    index, bitmaps = bytearray(), bytearray()
    for code in sorted(glyphs):
        dx, w, h, xoff, yoff, rows = glyphs[code]
        bits = 0
        for row in rows:
            bits = (bits << w) | row
        count = w * h
        nbytes = (count + 7) // 8
        bits <<= nbytes * 8 - count
        index += struct.pack("<IIBBBbb3x", code, len(bitmaps), dx, w, h, xoff, yoff)
        bitmaps += bits.to_bytes(nbytes, "big") if nbytes else b""
    return b"OMF1" + struct.pack("<I", len(glyphs)) + bytes(index) + bytes(bitmaps)


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    glyphs = read_bdf(sys.argv[1])
    blob = pack(glyphs)
    Path(sys.argv[2]).parent.mkdir(parents=True, exist_ok=True)
    Path(sys.argv[2]).write_bytes(blob)
    print(f"{Path(sys.argv[1]).name}: {len(glyphs)} glyphs, {len(blob)} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
