"""
The menu's screens on the mini 12864, as proposed in ADR-002: a click on the list's "Messages" title opens the menu,
and Wi-Fi, the idle clock's setting and About live in it. Drawn in OpenTrickler's faces and grid (its
`tools/ui_mock/menu_12864.py` and `parity_12864.py`, whose parts are copied here), onto one sheet.

    venv\\Scripts\\python tools\\ui_mock\\menu_12864.py [--out <folder>]

The design system, in one place (OpenTrickler's, the owner, 2026-11-29: "the use of font in settings, including the
heading, shall follow the OpenTrickler controller"):
  type      Helvetica: helvR08 for all text, helvB08 for titles and emphasis (caps 8 px). A character Helvetica
            lacks (a Chinese network name) is drawn from Fusion Pixel 10 px, so it is never a box.
  grid      a title band, its baseline at 9, a rule at 11; content from 13. Pages: rows of 13 px, four a screen.
            Dense pages: lines of the text's height and 1 px (11 px). Softkeys on the bottom row, 53 to 63.
  kinds     pages (rows; ">" when a row opens something), choices (their own page, the current option checked),
            cards (read-only, dense, an action at the end), dialogs (a message, two softkeys, opening on Cancel).
  back      "< " before a title: Back (or a click on the focused title) goes up a level.
The pager's own screens (the hello, the message, the list) stay in Fusion Pixel: they show what agents write.
"""
import argparse
import sys
from pathlib import Path

from panel import Font, GreyPanel, H, Panel, REPO, W, write_sheet

import pager_12864 as pager

CAPTION = Font.bdf("helvR14")
DEFAULT_OUT = REPO / "docs" / "developments_plans" / "ADR-002-idle_and_menu" / "mockups"

TITLE_BASE, RULE_Y = 9, 11
CONTENT_TOP, ROW_H = 13, 13
SOFTKEY_TOP = 53
LIST_ROWS = 4


def with_fallback(name, fallback):
    """
    A Helvetica face that draws a character it lacks from Fusion Pixel, so a network's Chinese name reads.

    Args:
        name: the Helvetica face.
        fallback: the Fusion Pixel face.

    Returns:
        The Font, its cap and descent Helvetica's.
    """
    face = Font.load(name)
    back = Font.load(fallback)
    font = Font(name, {**back.glyphs, **face.glyphs})
    font.cap, font.descent = face.cap, face.descent
    return font


TEXT = with_fallback("helvR08", pager.SMALL_10)
BOLD = with_fallback("helvB08", pager.SMALL_10)
HEIGHT = TEXT.cap + TEXT.descent
ROW_BASE = (ROW_H - 1 - HEIGHT) // 2 + TEXT.cap
DENSE_H = HEIGHT + 1
DENSE_BASE = TEXT.cap
SOFTKEY_BASE = SOFTKEY_TOP + (H - SOFTKEY_TOP - HEIGHT) // 2 + TEXT.cap

# OpenTrickler's title mark while joined (its scripts/bdf2lvgl.py, ICONS), and a choice's check (U+E002)
BARS = ["         ##", "         ##", "      ## ##", "      ## ##", "   ## ## ##", "   ## ## ##",
        "## ## ## ##", "## ## ## ##"]
CHECK = ["      #", "     ##", "#   ## ", "## ##  ", " ###   ", "  #    "]


def title(panel, text, back=False, joined=True, focused=False):
    """
    The title band: its text, "< " when Back leads up a level, the Wi-Fi mark at the right, a rule under it.

    Args:
        focused: the "<" title focused (turned up past the first row): in reverse, a click goes back.
    """
    text = ("< " if back else "") + text
    if focused:
        panel.rect(0, 0, BOLD.width(text) + 3, RULE_Y - 1)
    panel.text(BOLD, 1, TITLE_BASE, text, lit=not focused)
    if joined:
        panel.icon(W - 11, 1, BARS)
    panel.hline(0, RULE_Y, W)


def scrollbar(panel, first, shown, total, top=CONTENT_TOP):
    """A scroll bar at the right edge on a page that runs on: a 1 px track and a 3 px thumb."""
    if total <= shown:
        return
    span = H - top
    length = max(4, span * shown // total)
    at = top + (span - length) * first // max(1, total - shown)
    panel.rect(W - 1, top, 1, span)
    panel.rect(W - 3, at, 3, length)


def rows(panel, items, focus, first=0, total=None):
    """
    A page's rows: the label at the left, its value at the right, ">" when the row opens something.

    Args:
        items: (label, value, opens), those shown.
        focus: the focused row among those shown, or None.
        first: the first row's index in the whole page.
        total: the rows in the whole page.
    """
    total = total or len(items)
    edge = W - 5 if total > LIST_ROWS else W - 3
    for idx, (label, value, opens) in enumerate(items[:LIST_ROWS]):
        top = CONTENT_TOP + idx * ROW_H
        base = top + ROW_BASE
        lit = idx != focus
        if idx == focus:
            panel.rect(0, top, edge + 2, ROW_H - 1)
        panel.text(TEXT, 3, base, label, lit=lit)
        right = edge
        if opens:
            panel.text(TEXT, 0, base, ">", lit=lit, align="right", right=right)
            right -= TEXT.width(">") + 3
        if value:
            value = pager.clipped(TEXT, value, right - (3 + TEXT.width(label) + 6))
            panel.text(TEXT, 0, base, value, lit=lit, align="right", right=right)
    scrollbar(panel, first, LIST_ROWS, total)


def choice_page(panel, name, options, now, focus, first=0, joined=True):
    """
    A choice's own page: its options, the current one checked; a click chooses and goes back.

    Args:
        focus: the focused option, or None for the "<" title (turned up past the first).
    """
    title(panel, name, back=True, joined=joined, focused=focus is None)
    edge = W - 5 if len(options) > LIST_ROWS else W - 3
    for idx, label in enumerate(options[first:first + LIST_ROWS]):
        top = CONTENT_TOP + idx * ROW_H
        reverse = first + idx == focus
        if reverse:
            panel.rect(0, top, edge + 2, ROW_H - 1)
        panel.text(TEXT, 3, top + ROW_BASE, label, lit=not reverse)
        if first + idx == now:
            panel.icon(edge - 7, top + 3, CHECK, lit=not reverse)
    scrollbar(panel, first, LIST_ROWS, len(options))


DENSE_SHOWN = (H - CONTENT_TOP) // DENSE_H


def dense(panel, items, at="top"):
    """
    A card: (key, value) pairs a line each, then an optional (label, focused, "button"), shown from its top or its end.
    """
    width = W - 3 - 5
    first = 0 if at == "top" else max(0, len(items) - DENSE_SHOWN)
    for idx, item in enumerate(items[first:first + DENSE_SHOWN]):
        y = CONTENT_TOP + idx * DENSE_H
        base = y + DENSE_BASE
        if len(item) == 3:                                  # a button
            if item[1]:
                panel.rect(2, y, W - 8, DENSE_H)
            else:
                panel.frame(2, y, W - 8, DENSE_H)
            panel.text(TEXT, 0, base, item[0], lit=not item[1], align="center")
            continue
        key, value = item
        key_w = panel.text(TEXT, 3, base, key)
        value = pager.clipped(TEXT, value, width - key_w - 6)
        panel.text(TEXT, 0, base, value, align="right", right=3 + width)
    scrollbar(panel, first, DENSE_SHOWN, len(items))


def softkeys(panel, left, right, focus="left"):
    """The bottom row's softkeys, each as wide as its text and 3 px each side; the focused one in reverse."""
    for text, at_left in ((left, True), (right, False)):
        if not text:
            continue
        width = TEXT.width(text) + 6
        x = 0 if at_left else W - width
        focused = focus == ("left" if at_left else "right")
        if focused:
            panel.rect(x, SOFTKEY_TOP, width, H - SOFTKEY_TOP)
        panel.text(TEXT, x + 3, SOFTKEY_BASE, text, lit=not focused)


def message(panel, first, second):
    """A dialog's message, two lines centred."""
    panel.text(TEXT, 0, 29, first, align="center")
    panel.text(TEXT, 0, 40, second, align="center")


# --- The pages, as the unit draws them (main/ui/menu.c is their port; rc_run.py compares its snaps with these)

# "Idle after": its choices, in seconds (0 never), and their words
IDLE_CHOICES = [(30, "30 s"), (60, "1 min"), (300, "5 min"), (900, "15 min"), (3600, "1 hour"), (0, "Never")]


def idle_words(seconds):
    """The words for an "Idle after" in seconds."""
    return dict(IDLE_CHOICES)[seconds]


def menu_view(focus, network, idle_after, joined=True, first=0, doom=True):
    """
    The menu, opened from the list's title. Five rows, four a screen: it scrolls as components/menu12864 does, the
    focused row always shown.

    Args:
        focus: the focused row (0 Wi-Fi, 1 Idle after, 2 Display, 3 Doom, 4 About), or None for the title.
        network: the network's name, "" when none is stored.
        idle_after: "Idle after" in seconds.
        first: the first row shown.
        doom: Doom's firmware is in the second slot (ADR-004); without it the row says so.
    """
    p = Panel()
    title(p, "Menu", back=True, joined=joined, focused=focus is None)
    items = [("Wi-Fi", network, True), ("Idle after", idle_words(idle_after), True), ("Display", "", True),
             ("Doom", "" if doom else "not installed", True), ("About", "", True)]
    rows(p, items[first:first + LIST_ROWS], None if focus is None else focus - first, first, len(items))
    return p


def doom_view(play, joined):
    """Doom (ADR-004), asked first: the pager is offline while it runs. Opens on Cancel; Play restarts into Doom."""
    p = Panel()
    title(p, "Play Doom?", joined=joined)
    message(p, "The pager is offline", "until Doom quits")
    softkeys(p, "Cancel", "Play", focus="right" if play else "left")
    return p


def no_doom_view(focus, joined=True):
    """Doom's card on a unit without it (ADR-004): what it lacks and what writes it."""
    p = Panel()
    title(p, "Doom", back=True, joined=joined, focused=focus == "title")
    dense(p, [("Installed", "no"), ("flash_doom.ps1", "writes it")])
    return p


LEVELS = 8


def level_grey(level):
    """A level's grey, 0 to 7: the driver's nearest level to it is exactly it (components/mini12864's calibrate.c)."""
    return (level * 255 + (LEVELS - 1) // 2) // (LEVELS - 1)


def display_view(step, contrast, gamma):
    """
    Display: the driver's calibration page (ADR-003), in grey, as components/mini12864/src/calibrate.c draws it with
    the menu's faces. Its first step shows the panel's own levels: a circle a level off black and one a level off the
    glass, the 8 levels, the contrast's slider; its second, 8 greys evenly spaced through the tone curve, the gamma's.

    Args:
        step: "contrast" or "gamma".
        contrast: 0 to 63.
        gamma: in hundredths, 100 to 250.
    """
    p = GreyPanel(level_grey(LEVELS - 1))
    black = level_grey(0)
    if step == "contrast":
        p.text(TEXT, 2, 8, "Both circles just visible", black)
        p.rect(2, 11, 60, 24, black)
        p.circle(32, 23, 8, level_grey(1))
        p.frame(66, 11, 60, 24, black)
        p.circle(96, 23, 8, level_grey(LEVELS - 2))
        for level in range(LEVELS):
            p.rect(level * 16, 37, 16, 8, level_grey(LEVELS - 1 - level))
        filled, value, keys = (contrast + 3) // 4, str(contrast), "Click: next   Back: undo"
    else:
        p.text(TEXT, 2, 8, "Make the steps even", black)
        for level in range(LEVELS):
            p.rect(level * 16, 11, 16, 34, level_grey(LEVELS - 1 - level))
        filled, value, keys = (gamma - 100) // 10 + 1, f"{gamma // 100}.{gamma % 100 // 10}", \
            "Click: keep   Back: undo"
    for idx in range(16):
        x = 1 + idx * 7
        if idx < filled:
            p.rect(x, 47, 5, 7, black)
        else:
            p.frame(x, 47, 5, 7, black)
    p.text(BOLD, W - BOLD.width(value), 54, value, black)
    p.text(TEXT, 2, 63, keys, black)
    return p


def idle_view(now, focus, first, joined=True):
    """
    "Idle after"'s page.

    Args:
        now: the stored choice, in seconds.
        focus: the focused choice's index, or None for the title.
        first: the first choice shown.
    """
    p = Panel()
    seconds = [s for s, _ in IDLE_CHOICES]
    choice_page(p, "Idle after", [words for _, words in IDLE_CHOICES], seconds.index(now), focus, first, joined)
    return p


# The Wi-Fi card's word for a state that is not joined
NOT_JOINED = {"starting": "starting", "connecting": "joining", "lost": "joining again", "setup": "setting up",
              "setup_failed": "setting up"}


def wifi_view(state, network, address, host, signal, focus, joined):
    """
    The Wi-Fi card: its state, and Set up again at its end.

    Args:
        state: the Wi-Fi service's state name ("joined", "lost" and so on).
        signal: the network's signal in dBm.
        focus: "title", "top" or "button".
    """
    p = Panel()
    title(p, "Wi-Fi", back=True, joined=joined, focused=focus == "title")
    if state == "joined":
        items = [("Joined", network), ("IP", address), ("Name", host), ("Signal", f"{signal} dBm")]
    else:
        items = [("Not joined", NOT_JOINED.get(state, state)), ("Network", network or "-"), ("Name", host)]
    dense(p, items + [("Set up again", focus == "button", "button")], at="end" if focus == "button" else "top")
    return p


def confirm_view(network, focus_setup, joined):
    """Set up again, asked first: it leaves the network. Opens on Cancel."""
    p = Panel()
    title(p, "Set up again?", joined=joined)
    first = pager.clipped(TEXT, f"Leaves {network} and" if network else "Forgets the network", W - 4)
    message(p, first, "waits for the app")
    softkeys(p, "Cancel", "Set up", focus="right" if focus_setup else "left")
    return p


def about_view(version, unit, kept, slots, up, focus, joined=True):
    """
    About: the firmware's version, the unit's id, the messages kept, how long it has been up.

    Args:
        up: "3 d 4 h", "2 h 5 min", "7 min".
        focus: "title" or "top".
    """
    p = Panel()
    title(p, "About", back=True, joined=joined, focused=focus == "title")
    dense(p, [("Firmware", version), ("Unit", unit), ("Messages", f"{kept} of {slots}"), ("Up", up)])
    return p


def uptime_words(seconds):
    """How long the unit has been up, as About says it."""
    minutes = seconds // 60
    if minutes >= 24 * 60:
        return f"{minutes // (24 * 60)} d {minutes // 60 % 24} h"
    if minutes >= 60:
        return f"{minutes // 60} h {minutes % 60} min"
    return f"{minutes} min"


def setup_view(network, pop, failed=False, qr=True):
    """
    The Wi-Fi set-up (ADR-001's, its QR code kept) in the menu's faces: the code at the left at one pixel a module,
    the steps at the right; without a code (a payload too long for it), the steps alone.
    """
    p = Panel()
    title(p, "Set up Wi-Fi: failed" if failed else "Set up Wi-Fi", joined=False)
    left = 3
    if qr:
        from qrcodegen import QrCode
        code = QrCode.encode_text(pager.setup_payload(network, pop), QrCode.Ecc.LOW)
        for y in range(code.get_size()):
            for x in range(code.get_size()):
                if code.get_module(x, y):
                    p.set(pager.QR_X + x, pager.QR_Y + 1 + y)
        left = pager.QR_TEXT_X
    steps = [("Join", network, True), ("App", "SoftAP Prov", False), ("PoP", pop, True)]
    steps.append(("or scan the code", "", False) if qr else ("in the ESP SoftAP Prov app", "", False))
    for idx, (key, value, bold) in enumerate(steps):
        base = CONTENT_TOP + idx * DENSE_H + DENSE_BASE + 2
        p.text(TEXT, left, base, key)
        if value:
            p.text(BOLD if bold else TEXT, 0, base, value, align="right", right=W - 2)
    return p


def screens():
    """The sheet's screens and their captions."""
    d = pager.Faces(pager.BODY_12, pager.SMALL_10)
    out, caps = [], []

    def add(panel, caption):
        out.append(panel)
        caps.append(caption)

    host = "om-231c.local"
    add(pager.list_view(d, pager.INBOX, focus=None), "The list, turned up: a click opens the menu")
    add(menu_view(0, "CMCC", 60), "Menu (Back: the list)")
    add(menu_view(1, "CMCC", 60), "Menu: idle after, its page")
    add(idle_view(60, 3, 0), "Idle after: a choice, 1 min checked")

    add(wifi_view("joined", "CMCC", "192.168.1.57", host, -59, "top", True), "Wi-Fi: its state (ADR-001's Settings)")
    add(wifi_view("joined", "CMCC", "192.168.1.57", host, -59, "button", True), "Wi-Fi turned down: Set up again")
    add(wifi_view("lost", "家里的网", "", host, 0, "top", False), "Not joined; a Chinese name, Fusion's")
    add(menu_view(None, "家里的网", 60, joined=False), "Turned up: the title, Back by a click")

    add(confirm_view("CMCC", False, True), "Set up again? Opens on Cancel")
    add(confirm_view("CMCC", True, True), "Turned to Set up")
    add(setup_view("PROV_231c", "70413926"), "The set-up, in the menu's faces")
    add(setup_view("PROV_231c", "70413926", failed=True), "The set-up: the last try failed")

    add(about_view("5c65b28", "231c", 12, 64, "3 d 4 h", "top"), "About: what the unit is")
    add(menu_view(2, "CMCC", 60), "Menu: Display, the panel's calibration")
    add(display_view("contrast", 61, 160), "Display: contrast, the panel's levels")
    add(display_view("gamma", 61, 160), "Display: gamma, greys evenly spaced")
    add(idle_view(60, 5, 2), "Idle after, turned to its end")

    add(menu_view(3, "CMCC", 60, first=0), "Menu: Doom (ADR-004)")
    add(menu_view(4, "CMCC", 60, first=1), "Menu: About, the list scrolled")
    add(doom_view(False, True), "Play Doom? Opens on Cancel")
    add(doom_view(True, True), "Turned to Play: restarts into Doom")
    add(menu_view(3, "CMCC", 60, first=0, doom=False), "No Doom on the unit")
    add(no_doom_view("top"), "Its card: what writes it")
    return out, caps


def main():
    """Draws the sheet."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    args = parser.parse_args()
    panels, captions = screens()
    args.out.mkdir(parents=True, exist_ok=True)
    sheet = args.out / "menu_12864.png"
    write_sheet(sheet, panels, captions, CAPTION, scale=3, columns=4, bright=True)
    print(sheet)
    return 0


if __name__ == "__main__":
    sys.exit(main())
