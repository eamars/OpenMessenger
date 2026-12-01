"""
Doom's HUD on the mini 12864 (ADR-004): what replaces Doom's status bar, whose digits would be 4 pixels tall at
128 x 64, and Doom's messages, in the menu's faces. Drawn over real frames snapped from the unit (doom_frames/, a
byte a pixel each, as rc_run.py saves them), so the mock-up is the unit's picture with only the HUD added.

    venv\\Scripts\\python tools\\ui_mock\\doom_12864.py [out_dir]

The HUD is the bottom 10 rows, over the game: Doom's view takes the whole screen, its status bar off, and the HUD
is drawn on the game darkened by a shade (per cent: 100 is ADR-004's black band, 0 none; the owner tries them at the
glass, ADR-007): as Doom's own bar orders them, the ammo of the weapon
held, the health, the armour, and the keys held as cards. A message is its lines at the top, over the game shaded the same, one
line or two, cut with "..." past that. doom/main/doom_hud.c draws the same
pixels; rc_run.py doom compares them.

Doom's menus and its questions ("are you sure?") are text too: Doom's own are pictures of words, a blur at half
their size. A menu is drawn in the pager's menu grid (menu_12864.py: a title band, a rule at 11, rows of 13 from 13,
four a screen, a scroll bar when it runs on), in the glass on black as the HUD is, over the whole screen. A question is
its lines, centred. doom/main/doom_menu.c draws the same pixels.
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
BOLD = DIGITS

# The menu's grid, the pager's (menu_12864.py)
TITLE_BASE, RULE_Y = 9, 11
CONTENT_TOP, ROW_H = 13, 13
MENU_ROWS = 4
ROW_BASE = (ROW_H - 1 - (TEXT.cap + TEXT.descent)) // 2 + TEXT.cap
UNAVAILABLE = 128           # a row Doom will not take (an empty slot to load)
QUESTION_LINES = 5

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


def darken(panel, y, h, shade):
    """The game under the text darkened by `shade` per cent, as doom_hud.c: each grey times (100 - shade) // 100."""
    for yy in range(y, min(y + h, H)):
        panel.v[yy] = [v * (100 - shade) // 100 for v in panel.v[yy]]


def hud(panel, ammo, health, armour, keys, shade=0):
    """
    The HUD over the bottom 10 rows.

    Args:
        ammo: the held weapon's ammo, or None for a weapon without (the fist, the chainsaw): drawn as "-".
        health, armour: in percent.
        keys: the cards held, a string of "B", "Y", "R".
        shade: the game darkened under the HUD, per cent. A snap already carries it: 0 draws only the HUD's ink.
    """
    darken(panel, BAND_TOP, H - BAND_TOP, shade)
    icon(panel, AMMO_X, AMMO_ICON)
    number(panel, AMMO_END, "-" if ammo is None else str(ammo))
    icon(panel, HEALTH_X, HEALTH_ICON)
    number(panel, HEALTH_END, f"{health}%")
    icon(panel, ARMOUR_X, ARMOUR_ICON)
    number(panel, ARMOUR_END, f"{armour}%")
    for n, letter in enumerate("BYR"):
        if letter in keys:
            card(panel, CARDS_X + n * 6, letter)


def wrap(text, width, most=MESSAGE_LINES):
    """Doom's message in lines of `width` pixels at most, broken at spaces; past `most` lines, cut with '...'."""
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
    if len(lines) > most:
        last = lines[most - 1]
        while last and TEXT.width(last + "...") > width:
            last = last[:-1]
        lines = lines[:most - 1] + [last.rstrip() + "..."]
    return lines


def message(panel, text, shade=0):
    """Doom's message at the top: its lines in the glass, over the game darkened by `shade` per cent."""
    lines = wrap(text, W - 4)
    darken(panel, 0, LINE_H * len(lines), shade)
    for n, line in enumerate(lines):
        panel.text(TEXT, 2, n * LINE_H + TEXT.cap, line, GLASS)


def clipped(text, width):
    """A label cut with "..." to fit `width`."""
    if TEXT.width(text) <= width:
        return text
    while text and TEXT.width(text + "...") > width:
        text = text[:-1]
    return text.rstrip() + "..."


def first_row(focus, count):
    """The first row shown: the focus second from the top where the page lets it."""
    return max(0, min(focus - 1, count - MENU_ROWS))


def menu(panel, title, rows, focus):
    """
    A menu of Doom's over the whole screen, in the pager's grid, the glass on black.

    Args:
        title: its title.
        rows: (label, value, available) of the rows Doom lets the cursor on, in order.
        focus: the focused row's index in rows.
    """
    panel.rect(0, 0, W, H, BLACK)
    panel.text(BOLD, 1, TITLE_BASE, title, GLASS)
    panel.rect(0, RULE_Y, W, 1, GLASS)
    count = len(rows)
    edge = W - 5 if count > MENU_ROWS else W - 3
    first = first_row(focus, count)
    for idx in range(first, min(count, first + MENU_ROWS)):
        label, value, available = rows[idx]
        top = CONTENT_TOP + (idx - first) * ROW_H
        base = top + ROW_BASE
        ink = GLASS if available else UNAVAILABLE
        if idx == focus:
            panel.rect(0, top, edge + 2, ROW_H - 1, GLASS)
            ink = BLACK
        right = edge
        if value:
            panel.text(TEXT, right - TEXT.width(value), base, value, ink)
            right -= TEXT.width(value) + 6
        panel.text(TEXT, 3, base, clipped(label, right - 3), ink)
    if count > MENU_ROWS:
        span = H - CONTENT_TOP
        length = max(4, span * MENU_ROWS // count)
        at = CONTENT_TOP + (span - length) * first // (count - MENU_ROWS)
        panel.rect(W - 1, CONTENT_TOP, 1, span, GLASS)
        panel.rect(W - 3, at, 3, length, GLASS)


def question(panel, text):
    """
    Doom's message that waits for a key ("are you sure?"): its lines centred on black. Doom broke its lines for 320
    pixels: a line break is a space here, and a blank line starts a new line.
    """
    panel.rect(0, 0, W, H, BLACK)
    lines = []
    for paragraph in text.replace("\n\n", "\0").split("\0"):
        words = " ".join(paragraph.replace("\n", " ").split())
        if words:
            lines += wrap(words, W - 4, most=QUESTION_LINES)
    if len(lines) > QUESTION_LINES:
        last = lines[QUESTION_LINES - 1]
        while last and TEXT.width(last + "...") > W - 4:
            last = last[:-1]
        lines = lines[:QUESTION_LINES - 1] + [last.rstrip() + "..."]
    top = (H - (LINE_H * len(lines) - 1)) // 2
    for n, line in enumerate(lines):
        panel.text(TEXT, (W - TEXT.width(line)) // 2, top + n * LINE_H + TEXT.cap, line, GLASS)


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
    main_rows = [("New Game", "", True), ("Options", "", True), ("Load Game", "", True), ("Save Game", "", True),
                 ("Quit Game", "", True)]
    slots = [("E1M1", "", True), ("E1M3", "", True)] + [("empty slot", "", False)] * 6
    menus = [
        ("DOOM", main_rows, 0, "the main menu (Back)"),
        ("DOOM", main_rows, 4, "turned up: Quit Game"),
        ("Which Episode?", [("Knee-Deep in the Dead", "", True), ("The Shores of Hell", "", True),
                            ("Inferno", "", True)], 0, "a new game: the episode"),
        ("Choose Skill Level:", [("I'm too young to die.", "", True), ("Hey, not too rough.", "", True),
                                 ("Hurt me plenty.", "", True), ("Ultra-Violence.", "", True),
                                 ("Nightmare!", "", True)], 2, "the skill"),
        ("Options", [("End Game", "", True), ("Messages", "On", True)], 1, "Options"),
        ("Load Game", slots, 1, "Load Game: empty slots dim"),
        ("Save Game", slots[:2] + [("E1M5_", "", True)] + slots[3:], 2, "Save Game: naming slot 3"),
    ]
    for title, rows, focus, caption in menus:
        panel = GreyPanel(fill=0)
        menu(panel, title, rows, focus)
        panels.append(panel)
        captions.append(caption)
    questions = [
        ("are you sure you want to\nquit this great game?\n\n(press y to quit to dos.)", "Quit Game: asked"),
        ("please don't leave, there's more\ndemons to toast!\n\n(press y to quit to dos.)", "a longer one"),
        ("this is the shareware version of doom.\n\nyou need to order the entire trilogy.\n\npress a key.",
         "the shareware's episodes 2 and 3"),
    ]
    for words, caption in questions:
        panel = GreyPanel(fill=0)
        question(panel, words)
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
