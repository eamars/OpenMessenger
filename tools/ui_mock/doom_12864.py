"""
Doom's HUD on the mini 12864 (ADR-004): what replaces Doom's status bar, whose digits would be 4 pixels tall at
128 x 64, and Doom's messages, in the menu's faces. Drawn over real frames snapped from the unit (doom_frames/, a
byte a pixel each, as rc_run.py saves them), so the mock-up is the unit's picture with only the HUD added.

    venv\\Scripts\\python tools\\ui_mock\\doom_12864.py [out_dir]

The HUD is the bottom 10 rows, where Doom draws its status bar (20 of its 128 rows): a black band, and in it, as
Doom's own bar orders them, the ammo of the weapon held, the health, the armour, and the keys held as cards. A
message is a black band at the top, one line or two, cut with "..." past that. doom/main/doom_hud.c draws the same
pixels; rc_run.py doom compares them.
"""
import sys
from pathlib import Path

from panel import Font, GreyPanel, H, W, write_sheet

REPO = Path(__file__).resolve().parents[2]
DEFAULT_OUT = REPO / "docs" / "developments_plans" / "ADR-004-doom" / "mockups"
FRAMES = DEFAULT_OUT / "doom_frames"

DIGITS = Font.bdf("helvB08")
TEXT = Font.bdf("helvR08")
CAPTION = Font.bdf("helvR14")

BLACK, GLASS = 0, 255
# The HUD's band: Doom's status bar's rows, 20 of 128, are the panel's last 10
BAND_TOP = H - 10
BASE = H - 2
# The message's band: a line of helvR08 is 11 rows (cap 8, descent 2, a row between)
LINE_H = TEXT.cap + TEXT.descent + 1
MESSAGE_LINES = 2

# Icons, '#' the glass: a round, a cross, a shield (each 8 rows, standing on the baseline)
AMMO_ICON = [".#.", "###", "###", "###", "###", "###", "...", "###"]
HEALTH_ICON = ["..###..", "..###..", "#######", "#######", "#######", "..###..", "..###..", "......."]
ARMOUR_ICON = ["######", "######", "######", "######", ".####.", ".####.", "..##..", "......"]
# A key card: 5 x 8 of the glass, its colour's letter cut out of it in 3 x 5
CARD_LETTERS = {
    "B": ["##.", "#.#", "##.", "#.#", "##."],
    "Y": ["#.#", "#.#", ".#.", ".#.", ".#."],
    "R": ["##.", "#.#", "##.", "#.#", "#.#"],
}

# x of each field: an icon, then its number right-aligned to the field's end
AMMO_X, AMMO_END = 2, 26
HEALTH_X, HEALTH_END = 31, 67
ARMOUR_X, ARMOUR_END = 71, 105
CARDS_X = 108


def icon(panel, x, art, grey=GLASS):
    """An icon's '#' pixels, its last row on the baseline."""
    top = BASE - len(art) + 1
    for r, row in enumerate(art):
        for c, char in enumerate(row):
            if char == "#":
                panel.set(x + c, top + r, grey)


def number(panel, end, text):
    """A number in helvB08, its right edge at `end`."""
    panel.text(DIGITS, end - DIGITS.width(text), BASE, text, GLASS)


def card(panel, x, letter):
    """A key card: a 5 x 8 box of the glass with its letter cut out."""
    panel.rect(x, BASE - 7, 5, 8, GLASS)
    for r, row in enumerate(CARD_LETTERS[letter]):
        for c, char in enumerate(row):
            if char == "#":
                panel.set(x + 1 + c, BASE - 6 + r, BLACK)


def hud(panel, ammo, health, armour, keys):
    """
    The HUD over the bottom 10 rows.

    Args:
        ammo: the held weapon's ammo, or None for a weapon without (the fist, the chainsaw): drawn as "-".
        health, armour: in percent.
        keys: the cards held, a string of "B", "Y", "R".
    """
    panel.rect(0, BAND_TOP, W, H - BAND_TOP, BLACK)
    icon(panel, AMMO_X, AMMO_ICON)
    number(panel, AMMO_END, "-" if ammo is None else str(ammo))
    icon(panel, HEALTH_X, HEALTH_ICON)
    number(panel, HEALTH_END, f"{health}%")
    icon(panel, ARMOUR_X, ARMOUR_ICON)
    number(panel, ARMOUR_END, f"{armour}%")
    for n, letter in enumerate("BYR"):
        if letter in keys:
            card(panel, CARDS_X + n * 6, letter)


def wrap(text, width):
    """Doom's message in lines of `width` pixels at most, broken at spaces; past MESSAGE_LINES, cut with '...'."""
    lines, line = [], ""
    for word in text.split(" "):
        trial = f"{line} {word}" if line else word
        if TEXT.width(trial) <= width:
            line = trial
            continue
        if line:
            lines.append(line)
        line = word
    if line:
        lines.append(line)
    if len(lines) > MESSAGE_LINES:
        last = lines[MESSAGE_LINES - 1]
        while last and TEXT.width(last + "...") > width:
            last = last[:-1]
        lines = lines[:MESSAGE_LINES - 1] + [last.rstrip() + "..."]
    return lines


def message(panel, text):
    """Doom's message at the top: a black band of its lines, the text in the glass."""
    lines = wrap(text, W - 4)
    panel.rect(0, 0, W, LINE_H * len(lines), BLACK)
    for n, line in enumerate(lines):
        panel.text(TEXT, 2, n * LINE_H + TEXT.cap, line, GLASS)


def frame(name):
    """A frame snapped from the unit (doom_frames/<name>.grey), or a plain grey without one."""
    path = FRAMES / f"{name}.grey"
    panel = GreyPanel(fill=96)
    if path.exists():
        data = path.read_bytes()
        panel.v = [list(data[y * W:(y + 1) * W]) for y in range(H)]
    return panel


def sheet():
    """The HUD's states, each over a frame of the unit's."""
    shots = [
        ("e1m1", dict(ammo=50, health=100, armour=0, keys=""), None, "E1M1's start"),
        ("e1m3", dict(ammo=8, health=23, armour=0, keys=""), None, "low ammo, low health"),
        ("e1m7", dict(ammo=200, health=200, armour=200, keys="BYR"), None, "every field at its most"),
        ("e1m1", dict(ammo=None, health=100, armour=0, keys="Y"), None, "the fist; the yellow card"),
        ("e1m2", dict(ammo=60, health=100, armour=100, keys="B"), "Picked up a clip.", "a short message"),
        ("e1m6", dict(ammo=60, health=100, armour=0, keys=""), "You need a blue key to open this door",
         "a long one, two lines"),
    ]
    panels, captions = [], []
    for name, values, words, caption in shots:
        panel = frame(name)
        hud(panel, **values)
        if words:
            message(panel, words)
        panels.append(panel)
        captions.append(caption)
    return panels, captions


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else DEFAULT_OUT
    panels, captions = sheet()
    path = out / "doom_hud_12864.png"
    write_sheet(path, panels, captions, CAPTION, scale=3, columns=3, bright=True)
    print(path)


if __name__ == "__main__":
    main()
