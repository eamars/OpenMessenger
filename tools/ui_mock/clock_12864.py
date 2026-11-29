"""
The idle clock on the mini 12864, as proposed in ADR-002: after a while with nothing pressed and nothing new, the pager
shows the time large, like a bedside clock, the date and what waits under it. The knob sets its brightness; a click,
Back or a new message wakes the pager.

    venv\\Scripts\\python tools\\ui_mock\\clock_12864.py [--out <folder>]

The design, in one place:
  glass     negative while idle: the panel's inversion off, so only the digits and words pass light and the glass
            around them stays dark; the backlight at the clock's own level. The rest of the UI stays bright.
  digits    seven segments drawn, not a font: 24 x 45 px each, 5 px strokes with bevelled ends and a 1 px gap where
            they meet, a colon of two 4 px squares. 24-hour, the hour's leading zero blank, as a bedside clock.
  under     one line in the menu's faces (helvR08, helvB08): the date at the left, at the right "2 new" (bold) and
            the Wi-Fi mark when joined; when not, "Not on Wi-Fi" in the date's place, since then nothing can arrive.
  turning   the line under shows the brightness for 2 s: ten cells, those up to the level filled.
Drawn here as the glass shows it (lit is light); the frame and its snaps keep a 1 as a lit pixel.
"""
import argparse
import sys
from pathlib import Path

from panel import Font, H, Panel, REPO, W, write_sheet

import menu_12864 as menu

CAPTION = Font.bdf("helvR14")
DEFAULT_OUT = REPO / "docs" / "developments_plans" / "ADR-002-idle_and_menu" / "mockups"

DIGIT_W, DIGIT_H, STROKE = 24, 45, 5
DIGIT_GAP, COLON_W = 4, 12
DIGITS_TOP = 3
UNDER_BASE = 60
LEVELS = 10

# The segments of each digit: a top, b upper right, c lower right, d bottom, e lower left, f upper left, g middle
SEGMENTS = {"0": "abcdef", "1": "bc", "2": "abdeg", "3": "abcdg", "4": "bcfg", "5": "acdfg", "6": "acdefg",
            "7": "abc", "8": "abcdefg", "9": "abcdfg", "-": "g", " ": ""}


def digit(panel, x0, y0, char):
    """
    A seven-segment digit, its top left at (x0, y0): each stroke is bevelled at its ends, 1 px clear of the next.
    """
    half = STROKE // 2
    left, right = x0 + half, x0 + DIGIT_W - 1 - half
    top, mid, bottom = y0 + half, y0 + (DIGIT_H - 1) // 2, y0 + DIGIT_H - 1 - half
    for seg in SEGMENTS[char]:
        for off in range(-half, half + 1):
            if seg in "adg":                                # across, at its row
                row = {"a": top, "d": bottom, "g": mid}[seg] + off
                for x in range(left + abs(off) + 1, right - abs(off)):
                    panel.set(x, row)
            else:                                           # down, at its column
                col = (right if seg in "bc" else left) + off
                ya, yb = (top, mid) if seg in "bf" else (mid, bottom)
                for y in range(ya + abs(off) + 1, yb - abs(off)):
                    panel.set(col, y)


def time_digits(panel, hhmm):
    """The time large, centred: "21:47", " 7:05" (the leading zero blank) or "--:--" before the clock is set."""
    width = 4 * DIGIT_W + 2 * DIGIT_GAP + COLON_W
    x = (W - width) // 2
    for idx, char in enumerate(hhmm.replace(":", "")):
        digit(panel, x, DIGITS_TOP, char)
        x += DIGIT_W + (DIGIT_GAP if idx != 1 else COLON_W)
    colon_x = (W - width) // 2 + 2 * DIGIT_W + DIGIT_GAP + (COLON_W - 4) // 2
    for y in (DIGITS_TOP + DIGIT_H // 3 - 2, DIGITS_TOP + 2 * DIGIT_H // 3 - 1):
        panel.rect(colon_x, y, 4, 4)


def under(panel, date, unread=0, joined=True, level=None):
    """
    The line under the time: the date, the new messages and the Wi-Fi mark; or, while the knob turns, the brightness.

    Args:
        date: "Sun 29 Nov", "" before the clock is set.
        unread: messages not yet read.
        joined: on Wi-Fi.
        level: the brightness being set, 1 to LEVELS, or None.
    """
    if level is not None:
        cell, gap = 8, 2
        x = (W - (LEVELS * cell + (LEVELS - 1) * gap)) // 2
        for idx in range(LEVELS):
            if idx < level:
                panel.rect(x, UNDER_BASE - 6, cell, 7)
            else:
                panel.frame(x, UNDER_BASE - 6, cell, 7)
            x += cell + gap
        return
    right = W - 2
    if joined:
        panel.text(menu.TEXT, 2, UNDER_BASE, date)
        panel.icon(W - 12, UNDER_BASE - 7, menu.BARS)
        right = W - 16
    else:                                                   # what matters more than the date: nothing can arrive
        panel.text(menu.TEXT, 2, UNDER_BASE, "Not on Wi-Fi")
    if unread:
        panel.text(menu.BOLD, 0, UNDER_BASE, f"{unread} new", align="right", right=right)


def clock_view(hhmm, date, unread=0, joined=True, level=None):
    """The idle clock as the frame holds it (a 1 is a lit pixel on the negative glass)."""
    p = Panel()
    time_digits(p, hhmm)
    under(p, date, unread, joined, level)
    return p


def helv_view(hhmm, date, unread=0):
    """The alternative: the time in helvB18, OpenTrickler's figure face, the date and the new under it."""
    figure = Font.load("helvB18")
    p = Panel()
    p.text(figure, 0, 30, hhmm.strip(), align="center")
    p.text(menu.TEXT, 0, 45, date, align="center")
    if unread:
        p.text(menu.BOLD, 0, 58, f"{unread} new", align="center")
    return p


def glass(panel):
    """The panel as the negative glass shows it on the bright sheet: lit pixels light, the rest dark."""
    out = Panel()
    out.px = [[not px for px in row] for row in panel.px]
    return out


def screens():
    """The sheet's screens and their captions."""
    out, caps = [], []

    def add(panel, caption):
        out.append(panel)
        caps.append(caption)

    add(glass(clock_view("21:47", "Sun 29 Nov", unread=2)), "Idle at night: 2 new waiting")
    add(glass(clock_view(" 7:05", "Mon 30 Nov")), "Morning, nothing new")
    add(glass(clock_view("21:48", "Sun 29 Nov", level=3)), "Turned: brightness 3 of 10")
    add(glass(clock_view("21:48", "Sun 29 Nov", unread=1, joined=False)), "Not on Wi-Fi: nothing can arrive")
    add(glass(clock_view("--:--", "")), "Joined, the clock not set yet")
    add(clock_view("21:47", "Sun 29 Nov", unread=2), "Not chosen: the glass bright")
    add(glass(helv_view("21:47", "Sunday 29 November", unread=2)), "Not chosen: helvB18")
    add(glass(clock_view("18:88", "Wed 30 Dec", unread=12)), "Every segment, the widest line")
    return out, caps


def main():
    """Draws the sheet."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    args = parser.parse_args()
    panels, captions = screens()
    args.out.mkdir(parents=True, exist_ok=True)
    sheet = args.out / "clock_12864.png"
    write_sheet(sheet, panels, captions, CAPTION, scale=3, columns=4, bright=True)
    print(sheet)
    return 0


if __name__ == "__main__":
    sys.exit(main())
