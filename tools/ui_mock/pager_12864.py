"""
The pager's screens on the mini 12864, as proposed in ADR-001 (`.agents/skills/embedded-ui-design` is the guideline
this follows). Draws each screen as the unit would, onto one sheet, so a design is seen before it is built.

    venv\\Scripts\\python tools\\ui_mock\\pager_12864.py [--out <folder>]

The design system, in one place:
  type      Fusion Pixel (zh_Hans), one family that has both Chinese and Latin, in two sizes: 12 px for what a
            message says, 10 px for the title band and small words. Bold is a second strike a pixel to the right
            (the family has no bold).
  grid      a title band, its baseline at 8, a rule at 11; content from 12. Lines and rows of 13 px, four a
            screen. A scroll bar at the right edge: a 1 px track and a 3 px thumb; content keeps 2 px from it.
  glass     the whole UI bright: dark on the lit glass, by the panel's own inversion (the owner, 2026-11-23: Claude-
            chan looks strange the other way). Drawn here as ink; the sheet shows it bright.
  screens   the hello (Claude-chan and a bubble naming the sender), the message (its sender and
            time in the band, the text wrapped below), the list (newest first, a mark on each unread one).
  marks     the rule under the band shortens as the message's 30 s run out; a message opened from the list has
            the whole rule (it stays until Back).
"""
import argparse
import sys
from pathlib import Path

from panel import Font, H, Panel, REPO, W, write_sheet

BODY_12, SMALL_10 = "fusion-pixel-12px-proportional-zh_hans", "fusion-pixel-10px-proportional-zh_hans"
CAPTION = Font.bdf("helvR14")
DEFAULT_OUT = REPO / "docs" / "developments_plans" / "ADR-001-pager" / "mockups"

BAND_BASE, RULE_Y, CONTENT_TOP = 8, 11, 12
BAR_X = W - 3                   # the scroll bar's thumb: x 125 to 127, its track at 126
TEXT_RIGHT = BAR_X - 2          # content keeps 2 px from the bar

# The title's Wi-Fi mark, as OpenTrickler's (full bars while joined)
BARS = ["      ##", "      ##", "   ## ##", "   ## ##", "## ## ##", "## ## ##"]

# Punctuation that never starts a line (it is carried to the line before with the character it follows)
NO_START = set("，。、！？；：）》」』”’…—,.!?;:)]}")


class Faces:
    """The two sizes a design draws in, and the line they set."""

    def __init__(self, body, small):
        self.body = Font.load(body)
        self.small = Font.load(small)
        top = max(g["h"] + g["yoff"] for g in (self.body.glyph(c) for c in "中H"))
        bottom = min(g["yoff"] for g in (self.body.glyph(c) for c in "gy中"))
        self.line_h = top - bottom + 1          # the body's whole height, then 1 px between lines
        self.ascent = top           # the baseline in a line: 1 px clear above its tallest glyph
        self.lines = (H - CONTENT_TOP) // self.line_h


def wrap(font, text, width):
    """
    A message's text in lines that fit a width: Latin breaks at spaces (a word longer than a line at a character),
    Chinese at any character, and closing punctuation never starts a line. A newline in the text is kept.

    Args:
        font: the body's Font.
        text: the message.
        width: the line's width in pixels.

    Returns:
        The lines.
    """
    lines = []
    for para in text.split("\n"):
        tokens, word = [], ""
        for char in para:
            if ord(char) < 0x2E80 and not char.isspace() and char not in "，。、！？；：":
                word += char
                continue
            if word:
                tokens.append(word)
                word = ""
            tokens.append(char)
        if word:
            tokens.append(word)
        line = ""
        for token in tokens:
            if font.width(line + token) <= width:
                line += token
                continue
            if token.isspace():
                lines.append(line)
                line = ""
                continue
            if font.width(token) > width:                   # a word longer than a line, broken at a character
                for char in token:
                    if font.width(line + char) > width:
                        lines.append(line)
                        line = ""
                    line += char
                continue
            if token in NO_START and line:                  # never start a line with it: take its character along
                carried = line[-1] + token
                lines.append(line[:-1].rstrip())
                line = carried
                continue
            lines.append(line.rstrip())
            line = token
        lines.append(line.rstrip())
    return lines


def clipped(font, text, width, bold=False):
    """
    A text cut to a width, with an ellipsis where it was cut.

    Returns:
        The text as drawn.
    """
    if font.width(text, bold) <= width:
        return text
    while text and font.width(text + "…", bold) > width:
        text = text[:-1]
    return text.rstrip() + "…"


def band(panel, faces, left, right_text="", wifi=True, rule=1.0, focused=False):
    """
    The title band: its words at the left in bold, a short text at the right, the Wi-Fi mark, and the rule under it.

    Args:
        left: the band's words (the sender, "Messages").
        right_text: the time, the count.
        wifi: the Wi-Fi mark (joined).
        rule: the share of the rule drawn, from the left: the time left before the list comes back.
        focused: in reverse, as a focused row: on the list, a click opens Settings (the owner, 2026-11-23).
    """
    lit = not focused
    if focused:
        panel.rect(0, 0, W, RULE_Y)
    right = W - 1
    if wifi:
        panel.icon(W - 8, 2, BARS, lit=lit)
        right = W - 11
    if right_text:
        right -= panel.text(faces.small, 0, BAND_BASE, right_text, align="right", right=right, lit=lit) + 4
    panel.text(faces.small, 1, BAND_BASE, clipped(faces.small, left, right - 1, bold=True), bold=True, lit=lit)
    panel.hline(0, RULE_Y, round(W * rule))


def scroll_bar(panel, first, shown, total):
    """A scroll bar at the right edge, from the content's top: a 1 px track and a 3 px thumb as long as the share
    shown."""
    if total <= shown:
        return
    top, height = CONTENT_TOP + 1, H - CONTENT_TOP - 1
    for y in range(top, top + height):
        panel.set(BAR_X + 1, y)
    thumb_h = max(4, round(height * shown / total))
    thumb_top = top + round((height - thumb_h) * first / (total - shown))
    panel.rect(BAR_X, thumb_top, 3, thumb_h)


def read_view(faces, sender, time, text, first=0, rule=1.0, joined=True):
    """
    A message on the whole screen: its sender and time in the band, its text below, a scroll bar when it runs on.

    Args:
        first: the first line shown.
        rule: the share of the 30 s left (1.0 when opened from the list).
        joined: on Wi-Fi (the band's mark).
    """
    p = Panel()
    band(p, faces, sender, time, wifi=joined, rule=rule)
    lines = wrap(faces.body, text, TEXT_RIGHT - 1)
    for idx, line in enumerate(lines[first:first + faces.lines]):
        p.text(faces.body, 1, CONTENT_TOP + idx * faces.line_h + faces.ascent, line)
    scroll_bar(p, first, faces.lines, len(lines))
    return p, len(lines)


def setup_payload(network, pop):
    """What the ESP provisioning apps read from a QR code (Espressif's examples), compact JSON."""
    return f'{{"ver":"v1","name":"{network}","pop":"{pop}","transport":"softap"}}'


# The QR code on the set-up screen (ADR-001's trial, the owner, 2026-11-23): one pixel a module, a quiet zone of four
# modules (the standard's minimum) of lit glass on every side, the rule above it included
QR_X, QR_Y = 4, 16
QR_TEXT_X = 42


def setup_view(faces, network, pop, failed=False, qr=False):
    """
    The Wi-Fi set-up with the ESP SoftAP Prov app: the unit's network and the PoP as text, what to do.

    Args:
        failed: the last attempt failed (a wrong password, a network out of reach): the band says so.
        qr: the trial: the app's QR code at the left (Nayuki's qrcodegen, as the unit's espressif/qrcode), the
            steps narrower at the right, in the small face.
    """
    p = Panel()
    band(p, faces, "Set up Wi-Fi", "failed" if failed else "", wifi=False)
    if qr:
        from qrcodegen import QrCode
        code = QrCode.encode_text(setup_payload(network, pop), QrCode.Ecc.LOW)
        for y in range(code.get_size()):
            for x in range(code.get_size()):
                if code.get_module(x, y):
                    p.set(QR_X + x, QR_Y + y)
        rows = [("Join", network, True), ("App", "SoftAP Prov", False), ("PoP", pop, True)]
        for idx, (key, value, bold) in enumerate(rows):
            base = CONTENT_TOP + idx * faces.line_h + faces.ascent + 2
            p.text(faces.small, QR_TEXT_X, base, key)
            p.text(faces.small, 0, base, value, align="right", right=W - 2, bold=bold)
        p.text(faces.small, QR_TEXT_X, CONTENT_TOP + 3 * faces.line_h + faces.ascent + 1, "or scan the code")
        return p
    rows = [("1 Join", network, faces.body, True), ("2 App", "ESP SoftAP Prov", faces.small, False),
            ("3 PoP", pop, faces.body, True)]
    for idx, (key, value, font, bold) in enumerate(rows):
        base = CONTENT_TOP + idx * faces.line_h + faces.ascent + 2
        p.text(faces.small, 1, base, key)
        p.text(font, 0, base, value, align="right", right=W - 2, bold=bold)
    return p


def settings_view(faces, network, host, address, joined=True):
    """
    Settings, opened by a click on the list's title: the network the unit joined, its names, and Set up Wi-Fi again,
    the one thing to do there (focused; Back is the title's "<"). The owner, 2026-11-23: a settings page from the
    title rather than a Wi-Fi row at the end of the list.

    Args:
        network: the network's name, "" when not on one.
        address: the unit's address, "" when it has none.
    """
    p = Panel()
    band(p, faces, "< Settings", wifi=joined)
    rows = [("Network", network or "-"), ("Name", host), ("Address", address or "-")]
    for idx, (key, value) in enumerate(rows):
        base = CONTENT_TOP + idx * faces.line_h + faces.ascent
        key_w = p.text(faces.small, 1, base, key)
        value = clipped(faces.body, value, W - 2 - (1 + key_w + 4))
        p.text(faces.body, 0, base, value, align="right", right=W - 2)
    top = CONTENT_TOP + 3 * faces.line_h
    p.rect(0, top, W, faces.line_h)
    p.text(faces.body, 1, top + faces.ascent, "Set up Wi-Fi again", lit=False)
    return p


def confirm_view(faces, network, joined=True, focus_setup=False):
    """
    Set up again, asked first (it leaves the network): a title, two centred lines, two softkeys. It opens on Cancel,
    as a dialog that undoes something does (OpenTrickler's rule); the knob moves between them, a click does the
    focused one, Back cancels.
    """
    p = Panel()
    band(p, faces, "Set up again?", wifi=joined)
    lines = (clipped(faces.small, f"Leaves {network}" if network else "Forgets the network", W - 4),
             "and waits for the app")
    for idx, line in enumerate(lines):
        p.text(faces.small, 0, CONTENT_TOP + 12 + idx * 11, line, align="center")
    top = CONTENT_TOP + 3 * faces.line_h
    half = W // 2
    for idx, label in enumerate(("Cancel", "Set up")):
        focused = (idx == 1) == focus_setup
        x0 = idx * half
        if focused:
            p.rect(x0, top, half, faces.line_h)
        width = faces.body.width(label)
        p.text(faces.body, x0 + (half - width) // 2, top + faces.ascent, label, lit=not focused)
    return p


def list_view(faces, messages, focus=0, first=0, total=None, joined=True, wifi_row=False):
    """
    The list: newest first, a row each, the focused one in reverse, a mark before each one unread.

    Args:
        messages: (sender, text, unread) newest first.
        focus: the focused row, in the list.
        first: the first row shown.
        total: the messages kept, when more than given.
        joined: on Wi-Fi (the band's mark).
        wifi_row: a Wi-Fi row ending the list (the first design of gate 3, replaced by Settings from the title).
    """
    p = Panel()
    total = (total or len(messages)) + (1 if wifi_row else 0)
    band(p, faces, "Messages", f"{sum(1 for m in messages if m[2])} new", wifi=joined, focused=focus is None)
    rows = (messages + ([("Wi-Fi", None, False)] if wifi_row else []))[first:first + faces.lines]
    for idx, (sender, text, unread) in enumerate(rows):
        top = CONTENT_TOP + idx * faces.line_h
        base = top + faces.ascent
        focused = first + idx == focus
        if focused:
            p.rect(0, top, TEXT_RIGHT + 1, faces.line_h)
        lit = not focused
        if text is None:
            p.text(faces.body, 6, base, sender, lit=lit)
            p.text(faces.body, 0, base, ">", lit=lit, align="right", right=TEXT_RIGHT - 1)
            continue
        if unread:
            p.rect(1, top + 4, 3, 5, lit)
        x = 6
        name = clipped(faces.body, sender, 44, bold=True)
        x += p.text(faces.body, x, base, name, lit=lit, bold=True) + 4
        preview = clipped(faces.body, text.replace("\n", " "), TEXT_RIGHT - x)
        p.text(faces.body, x, base, preview, lit=lit)
    scroll_bar(p, first, faces.lines, total)
    return p


def empty_view(faces, host, joined=True, wifi_row=False):
    """The list with nothing in it: where an agent posts (or that the unit is not on Wi-Fi), its title focused, the
    one thing to do (it opens Settings)."""
    p = Panel()
    band(p, faces, "Messages", wifi=joined, focused=not wifi_row)
    p.text(faces.body, 0, CONTENT_TOP + faces.ascent, "No messages yet", align="center")
    words = ("Agents post to", host) if joined else ("Not on Wi-Fi:", "can't receive")
    for idx, line in enumerate(words):
        p.text(faces.small, 0, CONTENT_TOP + faces.line_h + 9 + idx * 11, line, align="center")
    if not wifi_row:
        return p
    top = CONTENT_TOP + 3 * faces.line_h
    p.rect(0, top, W, faces.line_h)
    p.text(faces.body, 6, top + faces.ascent, "Wi-Fi", lit=False)
    p.text(faces.body, 0, top + faces.ascent, ">", lit=False, align="right", right=W - 3)
    return p


# --- The hello: Claude-chan, as OpenTrickler's (fonts/claude_chan.txt; its layout in OpenTrickler's
# src/menu_view_12864.c), with a bubble naming the sender

POSES = (REPO / "fonts" / "claude_chan.txt").read_text().split()
AHEAD, LEFT, RIGHT, BLINK = 0, 1, 2, 3
BUBBLE_N = 2.5
HELLO_WORDS = "has a message!"
# The hello's ten steps of 200 ms, as main/ui/ui.c's (after OpenTrickler's): her top, her pose, the bubble shown
HELLO_STEPS = [(50, AHEAD, False), (40, AHEAD, False), (16, AHEAD, True), (16, LEFT, True), (16, RIGHT, True),
               (16, AHEAD, True), (16, BLINK, True), (16, AHEAD, True), (16, AHEAD, True), (40, AHEAD, True)]


def hello_view(faces, sender, pose=AHEAD, top=16, words=True):
    """
    The hello: Claude-chan risen at the bottom right, a round bubble at the top
    left with the sender's name and the words, its tail pointing at her.

    Args:
        pose: AHEAD, LEFT, RIGHT or BLINK.
        top: her top row (16 stands her on the bottom edge, 50 just peeking).
        words: the bubble shown.
    """
    p = Panel()
    art = POSES[pose * 48:(pose + 1) * 48]
    p.icon(W - 48 - 2, top, art)
    if words:
        name = clipped(faces.body, sender, 104, bold=True)
        tw = max(faces.body.width(name, bold=True), faces.small.width(HELLO_WORDS)) / 2 + 2
        th, cy, b = 12, 17, 16
        a = min(tw / (1 - (th / b) ** BUBBLE_N) ** (1 / BUBBLE_N) + 3, (W - 5) / 2)
        cx = 2 + a
        k = 0.3
        tx = cx + k * a
        ty = cy + b * (1 - k ** BUBBLE_N) ** (1 / BUBBLE_N) - 3
        tip = (max(86, tx + 8), 42)

        def shape(x, y):
            if not (0 <= x < W and 0 <= y < H):
                return False
            if abs((x - cx) / a) ** BUBBLE_N + abs((y - cy) / b) ** BUBBLE_N <= 1:
                return True
            if ty <= y <= tip[1]:
                f = (y - ty) / (tip[1] - ty)
                return tx - 4 + (tip[0] - (tx - 4)) * f <= x <= tx + 4 + (tip[0] - (tx + 4)) * f
            return False

        for y in range(H):
            for x in range(W):
                if shape(x, y):
                    edge = any(not shape(nx, ny) for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)))
                    p.set(x, y, edge)
        for x, y in ((1, 1), (2, 2), (5, 0), (5, 1)):
            p.set(x, y)
        p.text(faces.body, round(cx - faces.body.width(name, bold=True) / 2), cy - 1, name, bold=True)
        p.text(faces.small, round(cx - faces.small.width(HELLO_WORDS) / 2), cy + 10, HELLO_WORDS)
    return p


SHORT = "Build passed. PR #42 is ready for your review."
CHINESE = "部署完成了！测试全部通过，等你来看一下结果。"
LONG = ("ADR-003 第二步做完了：显示驱动和旋钮都在真机上验证过，菜单巡检 PASS。"
        "Next: the message store. 有两个问题需要你决定，详见 PR 描述。")
INBOX = [
    ("Claude", CHINESE, True),
    ("Codex", SHORT, True),
    ("小助手", "提醒：明天上午十点开会。", False),
    ("CI", "nightly build failed on esp32s3", False),
    ("Claude", "Done. The pager now keeps 64 messages.", False),
    ("Gemini", "Reviewed ADR-002, two comments left.", False),
]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    args = parser.parse_args()

    d = Faces(BODY_12, SMALL_10)
    alt = Faces(SMALL_10, SMALL_10)
    panels, captions = [], []

    def add(panel, caption):
        panels.append(panel)
        captions.append(caption)

    add(hello_view(d, "Claude", top=40, words=False), "1 Hello: she rises (0.2 s)")
    add(hello_view(d, "Claude", AHEAD), "1 Hello: who it is from")
    add(hello_view(d, "小助手", LEFT), "1 Hello: a Chinese name, looking")
    add(hello_view(d, "deploy-bot-on-ci", BLINK), "1 Hello: a long name, blink")

    add(read_view(d, "Codex", "19:42", SHORT, rule=0.9)[0], "2 Message, 27 s left (rule)")
    add(read_view(d, "Claude", "19:43", CHINESE, rule=0.5)[0], "2 Chinese, 15 s left")
    long_view, count = read_view(d, "Claude", "19:45", LONG, rule=0.95)
    add(long_view, "2 Longer than a screen: bar")
    add(read_view(d, "Claude", "19:45", LONG, first=count - d.lines, rule=0.3)[0], "2 Turned to its end")

    add(list_view(d, INBOX, focus=0), "3 List: newest first, 2 new")
    add(list_view(d, INBOX, focus=4, first=2, total=len(INBOX)), "3 List: turned down")
    add(read_view(d, "小助手", "Mon", "提醒：明天上午十点开会。")[0], "3 Opened from the list")
    add(empty_view(d, "om-4f2a.local"), "3 Nothing yet: the title focused")

    add(setup_view(d, "PROV_4f2a", "70413926", qr=True), "4 Wi-Fi set-up: the QR code trial")
    add(list_view(d, INBOX, focus=None), "4 Turned up: the title, Settings")
    add(settings_view(d, "HomeNet", "om-4f2a.local", "192.168.1.57"), "4 Settings")
    add(empty_view(d, "om-4f2a.local", joined=False), "4 Not on Wi-Fi")
    add(confirm_view(d, "HomeNet"), "5 Set up again? Opens on Cancel")
    add(confirm_view(d, "HomeNet", focus_setup=True), "5 Turned to Set up")
    add(setup_view(d, "PROV_4f2a", "70413926", failed=True), "5 Set-up failed: try again")
    add(settings_view(d, "", "om-4f2a.local", "", joined=False), "5 Settings, not joined")

    add(read_view(alt, "Claude", "19:45", LONG, rule=0.95)[0], "Alt: all 10 px, 4 lines")
    add(list_view(alt, INBOX, focus=0), "Alt: list in 10 px")

    args.out.mkdir(parents=True, exist_ok=True)
    sheet = args.out / "pager_12864.png"
    write_sheet(sheet, panels, captions, CAPTION, scale=3, columns=4, bright=True)
    print(sheet)
    return 0


if __name__ == "__main__":
    sys.exit(main())
