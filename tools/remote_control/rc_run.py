"""
Drives a unit over its console (main/tools/console.c) on the CH343's COM port, keeps each session's log in
logs/rc/<time>/, and ends with `VERDICT PASS` or `VERDICT FAIL <reasons>` (exit 0 or 1).

    venv\\Scripts\\python tools\\remote_control\\rc_run.py --port COM15 send state "press cw 2"
    venv\\Scripts\\python tools\\remote_control\\rc_run.py --port COM15 snap
    venv\\Scripts\\python tools\\remote_control\\rc_run.py --port COM15 gate1
    venv\\Scripts\\python tools\\remote_control\\rc_run.py --port COM15 gate2
    venv\\Scripts\\python tools\\remote_control\\rc_run.py --port COM15 menu
    venv\\Scripts\\python tools\\remote_control\\rc_run.py --port COM15 idle
    venv\\Scripts\\python tools\\remote_control\\rc_run.py --port COM15 watch 20
    venv\\Scripts\\python tools\\remote_control\\rc_run.py --port COM15 look --photo <picture>

- `send`: commands one after another, each reply printed; an `@err` fails the run.
- `snap`: the screen as a PNG in the session's folder, with what the unit says it shows.
- `gate1`: ADR-001's gate 1 on the test screen (`test 1`): presses of every kind, each `state` checked against what
  was pressed and each snap against tools/ui_mock/test_12864.py's picture of that state, pixel for pixel; the flip
  asked and undone; back to the list (`test 0`). Nothing on the unit is stored.
- `gate2`: ADR-001's gate 2, the pager without a network. **It erases the unit's messages.** Every screen it meets
  is compared with tools/ui_mock/pager_12864.py's picture of what the unit says it shows (`@screen`), pixel for
  pixel: the hello at its frame (in grey, ADR-003), a message at its line and rule, the list at its focus. On the way: the flow (hello,
  message, list, the 30 s), the knob in each, messages that arrive together, the limits, a restart, the 64 kept of
  70 more, and a write cut half way. About two minutes.
- `gate3`: ADR-001's gate 3 from this PC, the unit set up and on the PC's network: the API over HTTP (the index, a
  post and its hello, the message's time, the screen's PNG against its mock, the messages listed, every refusal
  with its reason), the list's title, the menu, the Wi-Fi card and the confirmation (cancelled: a set-up needs the
  phone), the Display page's PNG in grey (ADR-003), a restart and the network joined again. Each screen against
  its mock, as gate2.
- `menu`: ADR-002's menu: every page, each turn and click, each screen against tools/ui_mock/menu_12864.py's picture
  pixel for pixel; "Idle after" changed, kept through a restart, and set back. Display (ADR-003), the driver's
  calibration page in grey, against its mock byte for byte: both steps, Back undoing both, a change kept through a
  restart and set back. Leaves the list at its title.
- `idle`: ADR-002's idle clock, the unit on this PC's network: "Idle after" 30 s timed, the clock against
  tools/ui_mock/clock_12864.py's picture, the API's PNG of it (negative), every level of the backlight and the
  knob's LEDs, a turn not waking it, a click and Back waking it to the list, a post waking it at full brightness
  after its message's 30 s, "Never" for 65 s, a restart keeping the level and "Idle after"; both set back.
  gate2 and gate3 set "Idle after" to never while they run, and back.
- `setup <s>`: a set-up done by a person with the app, followed: the set-up screen against its mock, the Wi-Fi and
  provisioning log lines with their reasons, until the unit has joined.
- `watch <s>`: the state every half second while a person turns, clicks and presses Back; each change printed.
- `demos`: the driver's demos (ADR-003), each timed: the 8 levels, the ray caster; a clip and a photo when one was
  sent (tools/grey_probe/anim_send.py, grey_photo.py); each snapped, and the screen drawn again after them.
- `look [--photo <picture>]`: the glass, for a person at the unit (ADR-003): what only an eye can judge, shown in
  turn, what to look for printed before each: the 8 levels both ways, the photo and a pan over it (made from
  --photo; left out without one), the ray caster, the hello twice (two messages are posted), the Display page.
  Leaves the list at its title. About two minutes.

- `doom`: ADR-004's Doom beside the pager, from the pager's console: into Doom (`doom`) until it draws; the WAD's
  three demos timed; E1M1 to E1M9 each entered and played standing, its frame rate and the heap at its least
  recorded, each snapped; Esc opening Doom's menu; `quit`, and the pager back with its messages as before; into
  Doom again and a forced crash, and the pager back. The snaps in doom.png, the measurements in doom.json. Doom's
  firmware must be in the second slot (scripts\\flash_doom.ps1). About five minutes.

- `pad`: ADR-007's Xbox controller in Doom, with a person holding it at the unit: into Doom if the pager is up; the
  pairing dropped (`pad forget`) and the controller paired by its pair button; on E1M1, each control asked for in
  turn and the key Doom received checked (`pad watch`), in the game and in Doom's menu; the right stick's turn both
  ways; the controller turned off while the trigger is held, every key let go and "Controller lost"; on again, the
  reconnection timed; Doom left for the pager and entered again, the controller found without pairing. The
  measurements in pad.json. About five minutes, most of it the person's.

A snap of a one-bit screen is `mono_rows`, of a screen with grey `grey8` (ADR-003): a byte a pixel as drawn, compared
with a mock-up's GreyPanel byte for byte.

The port is opened with DTR and RTS released: on the ESP32-S3-Pico they drive the chip's reset and boot pins.
"""
import argparse
import base64
import json
import re
import socket
import struct
import subprocess
import urllib.error
import urllib.request
import zlib
import sys
import time
from datetime import datetime, timedelta
from pathlib import Path

import serial

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tools" / "ui_mock"))
from panel import GreyPanel, Panel, H, W, write_sheet  # noqa: E402
from test_12864 import test_screen  # noqa: E402
import pager_12864 as mock  # noqa: E402
import menu_12864 as menu_mock  # noqa: E402
import clock_12864 as clock_mock  # noqa: E402
import hello_12864 as hello_mock  # noqa: E402
import doom_12864 as doom_mock  # noqa: E402

REPLY_TIMEOUT_S = 5.0
# The console's reply lines, by their tags (main/tools/console.c)
REPLY_TAG = re.compile(r"@(?:ok|err|sd|snap|screen|state|msg|wifi|clock|pins|posted|help|display|demo|lvgl|doom|"
                       r"timedemo|hud|menu|menurow|pad|padseen)(?:\b|$)")
# Doom's keys by their codes (doom/components/prboom/include/doomdef.h's KEYD_), and its default bindings
DOOM_KEYS = {"up": 0xad, "down": 0xaf, "left": 0xac, "right": 0xae, "escape": 27, "enter": 13, "map": 9,
             "fire": 0x80 + 0x1d, "use": 0x20, "run": 0x80 + 0x36, "y": ord("y"), "n": ord("n")}
ANSI = re.compile(r"\x1b\[[0-9;]*m")
# The log lines a set-up is followed by: the Wi-Fi service's, the provisioning's, the radio's state and reasons
SETUP_LINES = re.compile(r"WiFi:|network_prov|protocomm|security|wifi:state|disconnect|reason|Clock:", re.I)
HELLO_S = 2.0
READ_S = 30.0
# The idle clock's backlight at each level (main/ui/ui.c), and the knob's LEDs by day
CLOCK_LEVELS = [1, 2, 3, 6, 12, 22, 40, 74, 138, 255]
KNOB_DAY = 0x0f


class Unit:
    """The console of one unit, with the session's log."""

    def __init__(self, port, session):
        self.session = session
        self.log = open(session / "console.log", "a", encoding="utf-8")
        self.port_name = port
        self.port = None
        self.heard = []                 # the log's lines read since last taken (not replies)
        # Bytes read past a reply's @ok, kept for the next read: a line can arrive in the same read as the @ok
        # before it (Doom's `@doom leave` and a crash's report come milliseconds after their command's @ok, ADR-004)
        self.pending = b""
        self.last_lines = []            # the last snap's reply lines (Doom's carry its HUD's values, `@hud`)
        self.open()

    def open(self):
        self.port = serial.Serial()
        self.port.port = self.port_name
        self.port.baudrate = 115200
        self.port.timeout = 0.1
        self.port.dtr = False
        self.port.rts = False
        self.port.open()
        time.sleep(0.2)
        self.port.reset_input_buffer()
        self.pending = b""

    def close(self):
        self.port.close()
        self.log.close()

    def note(self, text):
        print(text)
        self.log.write(f"# {text}\n")
        self.log.flush()

    def command(self, line, timeout=REPLY_TIMEOUT_S):
        """
        One command and its reply.

        Returns:
            (ok, the reply's '@' lines before its @ok or @err, the @err text or "")
        """
        self.log.write(f"> {line}\n")
        self.port.write((line + "\n").encode("utf-8"))
        lines = []
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            self.pending += self.port.read(8192)
            while b"\n" in self.pending:
                raw, self.pending = self.pending.split(b"\n", 1)
                text = raw.decode("utf-8", "replace").rstrip("\r")
                self.log.write(text + "\n")
                # The unit writes each reply line whole, but the Wi-Fi library writes its log lines in two pieces
                # ("I (3887) wifi:", then the text): a reply can follow such a prefix on the same line. The reply
                # starts at its tag
                tag = REPLY_TAG.search(text)
                if tag is None:
                    self.heard.append(ANSI.sub("", text))
                    continue
                if tag.start() > 0:
                    self.heard.append(ANSI.sub("", text[:tag.start()]))
                text = text[tag.start():]
                if text == "@ok":
                    self.log.flush()
                    return True, lines, ""
                if text.startswith("@err"):
                    self.log.flush()
                    return False, lines, text[5:]
                lines.append(text)
        self.log.flush()
        return False, lines, f"no reply to '{line[:60]}' in {timeout:.0f} s"

    def must(self, line):
        ok, lines, err = self.command(line)
        if not ok:
            raise RuntimeError(f"{line[:60]}: {err}")
        return lines

    def state(self):
        lines = self.must("state")
        found = dict(word.split("=", 1) for word in lines[0].split()[1:])
        found["screen"] = next((line[8:] for line in lines if line.startswith("@screen ")), "")
        return found

    def snap(self):
        """
        Returns:
            (what the unit says the screen shows, the frame as a Panel)
        """
        lines = self.must("snap")
        self.last_lines = lines
        what = next((line[8:] for line in lines if line.startswith("@screen ")), "")
        head = next((line for line in lines if line.startswith("@snap ")), "")
        payload = b"".join(base64.b64decode(line[4:]) for line in lines if line.startswith("@sd "))
        grey = re.match(r"@snap (\d+) (\d+) grey8 bright=([01])$", head)
        if grey:
            if (int(grey.group(1)), int(grey.group(2))) != (W, H) or len(payload) != W * H:
                raise RuntimeError(f"snap: {len(payload)} bytes of grey for {grey.group(1)} x {grey.group(2)}")
            panel = GreyPanel()
            panel.v = [list(payload[y * W:(y + 1) * W]) for y in range(H)]
            return what, panel
        match = re.match(r"@snap (\d+) (\d+) mono_rows$", head)
        if not match:
            raise RuntimeError("snap: no @snap line")
        width, height = (int(group) for group in match.groups())
        stride = width // 8
        if (width, height) != (W, H) or len(payload) != stride * height:
            raise RuntimeError(f"snap: {len(payload)} bytes for {width} x {height}")
        panel = Panel()
        for y in range(H):
            for x in range(W):
                panel.px[y][x] = bool(payload[y * stride + x // 8] >> (7 - x % 8) & 1)
        return what, panel

    def messages(self):
        return [json.loads(line[5:]) for line in self.must("messages") if line.startswith("@msg ")]

    def wifi(self):
        """Wi-Fi as the unit says: state, network, address, host, setup, pop ("" for none)."""
        return json.loads(next(line for line in self.must("wifi") if line.startswith("@wifi "))[6:])

    def restart(self):
        self.command("restart", timeout=1.0)
        self.port.close()
        time.sleep(3.0)
        self.open()


def save_panels(path, panels, captions, columns=None):
    # Bright, as the unit shows its whole UI (ADR-001): dark on the lit glass
    write_sheet(path, panels, captions, None, scale=4, columns=columns or len(panels), bright=True)


def differ(a, b):
    """The pixels where two panels differ: one bit each, or in grey when either has grey (ADR-003)."""
    if isinstance(a, GreyPanel) or isinstance(b, GreyPanel):
        a = a if isinstance(a, GreyPanel) else GreyPanel.of(a)
        b = b if isinstance(b, GreyPanel) else GreyPanel.of(b)
        return [(x, y) for y in range(H) for x in range(W) if a.v[y][x] != b.v[y][x]]
    return [(x, y) for y in range(H) for x in range(W) if a.px[y][x] != b.px[y][x]]


def run_gate1(unit):
    """Gate 1 by the console, on the test screen. Returns the reasons it failed, none when it passed."""
    failures = []
    unit.must("test 1")
    start = unit.state()
    base = {key: int(start[key]) for key in ("turns", "clicks", "backs")}
    expect = dict(base)
    steps = [("cw", 1), ("cw", 4), ("ccw", 7), ("click", 3), ("back", 2), ("cw", 1)]
    pictures, captions = [], []
    for what, count in steps:
        ok, _, err = unit.command(f"press {what} {count}")
        if not ok:
            failures.append(f"press {what} {count}: {err}")
            continue
        key = {"cw": "turns", "ccw": "turns", "click": "clicks", "back": "backs"}[what]
        expect[key] += -count if what == "ccw" else count
        now = unit.state()
        got = {key: int(now[key]) for key in ("turns", "clicks", "backs")}
        if got != expect:
            failures.append(f"after press {what} {count}: state {got}, expected {expect}")
        if now["last"] != what:
            failures.append(f"after press {what} {count}: last={now['last']}")
        _, snap = unit.snap()
        shown = test_screen(got["turns"], got["clicks"], got["backs"], now["last"])
        wrong = differ(snap, shown)
        unit.note(f"{what} {count}: " + ("equal" if not wrong else f"{len(wrong)} px differ"))
        if wrong:
            failures.append(f"after press {what} {count}: the snap differs from the mock at {len(wrong)} pixels, "
                            f"first {wrong[:5]}")
        pictures += [snap, shown]
        captions += [f"unit: {what} {count}", "mock"]
    for flip in ("1", "0"):
        ok, _, err = unit.command(f"flip {flip}")
        if not ok:
            failures.append(f"flip {flip}: {err}")
        elif unit.state()["flipped"] != flip:
            failures.append(f"flip {flip}: state says flipped={unit.state()['flipped']}")
    dropped = int(unit.state()["dropped"])
    if dropped:
        failures.append(f"{dropped} knob events dropped")
    unit.must("test 0")
    sheet = unit.session / "gate1.png"
    save_panels(sheet, pictures, captions)
    unit.note(f"snaps and mocks side by side: {sheet}")
    return failures


class Gate2:
    """ADR-001's gate 2: the pager without a network, every screen against its mock."""

    LONG = ("ADR-003 第二步做完了：显示驱动和旋钮都在真机上验证过，菜单巡检 PASS。"
            "Next: the message store. 有两个问题需要你决定，详见 PR 描述。")

    def __init__(self, unit):
        self.unit = unit
        self.failures = []
        self.pictures = []
        self.captions = []
        self.faces = mock.Faces(mock.BODY_12, mock.SMALL_10)

    def fail(self, text):
        self.unit.note(f"FAIL {text}")
        self.failures.append(text)

    def mock_of(self, what, messages, wifi):
        """The mock's picture of what the unit says it shows, or None for a screen it has no mock of."""
        words = what.split()
        if not words:
            return None
        kind = words[0]
        args = dict(word.split("=", 1) for word in words[1:])
        joined = args.get("joined") == "1"
        by_id = {m["id"]: m for m in messages}
        if kind == "empty":
            return mock.empty_view(self.faces, wifi["host"], joined=joined)
        if kind == "list":
            rows = [(m["from"], m["text"], not m["read"]) for m in messages]
            focus = None if args["focus"] == "title" else int(args["focus"])
            return mock.list_view(self.faces, rows, focus=focus, first=int(args["first"]), joined=joined)
        focus = args.get("focus")
        if kind == "menu":
            return menu_mock.menu_view(None if focus == "title" else int(focus), wifi["network"], int(args["idle"]),
                                       joined=joined, first=int(args["first"]), doom=args["doom"] == "1")
        if kind == "doom":
            return menu_mock.doom_view(args["play"] == "1", joined)
        if kind == "nodoom":
            return menu_mock.no_doom_view(focus, joined=joined)
        if kind == "idle":
            return menu_mock.idle_view(int(args["now"]), None if focus == "title" else int(focus), int(args["first"]),
                                       joined=joined)
        if kind == "wifi":
            return menu_mock.wifi_view(args["state"], wifi["network"], wifi["address"], wifi["host"],
                                       int(args["signal"]), focus, joined)
        if kind == "about":
            unit = wifi["host"].split(".")[0].removeprefix("om-")
            return menu_mock.about_view(args["v"], unit, len(messages), 64, args["up"].replace("_", " "), focus,
                                        joined=joined)
        if kind == "clock":
            date = "" if args["date"] == "-" else args["date"].replace("_", " ")
            return clock_mock.clock_view(args["time"].replace("_", " "), date, int(args["new"]), joined,
                                         level=int(args["bar"]) or None)
        if kind == "confirm":
            return menu_mock.confirm_view(wifi["network"], args["setup"] == "1", joined)
        if kind == "display":
            return menu_mock.display_view(args["step"], int(args["contrast"]), int(args["gamma"]))
        if kind == "setup":
            return menu_mock.setup_view(wifi["setup"], wifi["pop"], failed=args["failed"] == "1",
                                        qr=args.get("qr") == "1")
        if kind == "read":
            m = by_id.get(int(args["id"]))
            if m is None:
                return None
            time_text = "" if args["time"] == "-" else args["time"].replace("_", " ")
            panel, _ = mock.read_view(self.faces, m["from"], time_text, m["text"], first=int(args["first"]),
                                      rule=int(args["rule"]) / W, joined=joined)
            return panel
        if kind == "hello":
            m = by_id.get(int(args["id"]))
            if m is None:
                return None
            return hello_mock.hello_frame(self.faces, m["from"], int(args["frame"]))
        return None

    def check(self, label, expect_kind=None):
        """A snap compared with the mock of what it shows. Returns what it shows."""
        what, snap = self.unit.snap()
        messages = self.unit.messages()
        shown = self.mock_of(what, messages, self.unit.wifi())
        if expect_kind and not what.startswith(expect_kind):
            self.fail(f"{label}: the screen shows '{what}', expected {expect_kind}")
        if shown is None:
            self.fail(f"{label}: no mock for '{what}'")
            self.pictures += [snap]
            self.captions += [f"{label}: {what}"]
            return what
        wrong = differ(snap, shown)
        self.unit.note(f"{label}: {what}: " + ("equal" if not wrong else f"{len(wrong)} px differ"))
        if wrong:
            self.fail(f"{label} ({what}): the snap differs from the mock at {len(wrong)} pixels, first {wrong[:5]}")
        if what.startswith("clock"):              # shown as the negative glass shows it
            snap, shown = clock_mock.glass(snap), clock_mock.glass(shown)
        self.pictures += [snap, shown]
        self.captions += [f"unit: {label}", "mock"]
        return what

    def post(self, sender, text):
        escaped = text.replace("\\", "\\\\").replace("\n", "\\n")
        ok, lines, err = self.unit.command(f"post {sender} {escaped}")
        if not ok:
            raise RuntimeError(f"post {sender}: {err}")
        return int(lines[0].split()[1])

    def wait_screen(self, kind, timeout):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            screen = self.unit.state()["screen"]
            if screen.startswith(kind):
                return screen
            time.sleep(0.1)
        screen = self.unit.state()["screen"]
        self.fail(f"waited {timeout:.0f} s for {kind}, the screen shows '{screen}'")
        return screen

    def run(self):
        was = int(self.unit.state()["idle_after"])
        self.unit.must("idle 0")
        try:
            return self.steps()
        finally:
            self.unit.must(f"idle {was}")

    def steps(self):
        u = self.unit
        u.must("test 0")
        u.must("messages clear")
        u.restart()
        self.check("empty", "empty")

        # A message: its hello, then the message for 30 s
        first = self.post("Claude", "Build passed. PR #42 is ready for your review.")
        posted = time.monotonic()
        self.wait_screen("hello", 0.5)
        u.note(f"the hello began within {(time.monotonic() - posted) * 1000:.0f} ms of the post's reply")
        self.check("hello just after", "hello")
        # A snap of grey is 8 KB over the console, about a second: the next lands as the bubble has come
        self.check("hello with its bubble", "hello")
        self.wait_screen("read", HELLO_S + 1.0)
        self.check("the message after its hello", f"read id={first} ")
        u.must("press click")
        self.check("click: the list", "list focus=0")

        cn = self.post("小助手", "部署完成了！测试全部通过，等你来看一下结果。")
        self.wait_screen(f"read id={cn} ", HELLO_S + 1.0)
        self.check("Chinese", "read")

        long_id = self.post("Claude", self.LONG)
        self.wait_screen(f"read id={long_id} ", HELLO_S + 1.0)
        u.must("press cw 3")
        self.check("turned 3 lines down", "read")
        u.must("press ccw 1")
        self.check("and one up", "read")
        u.must("press back")
        self.check("Back: the list", "list focus=0")

        # The list: the knob, open, close
        u.must("press cw 2")
        self.check("list turned to the third", "list focus=2")
        u.must("press click")
        self.check("opened from the list: the whole rule", "read")
        u.must("press back")
        self.check("closed: the list where it was", "list focus=2")

        # Three at once: each its hello, then the newest; the others wait unread
        ids = [self.post(name, f"message {name}") for name in ("A", "B", "C")]
        state = u.state()
        if int(state["hellos"]) < 1:
            self.fail(f"three posted at once: {state['hellos']} hellos waiting, expected some")
        self.wait_screen(f"read id={ids[-1]} ", 3 * HELLO_S + 1.5)
        unread = {m["id"] for m in u.messages() if not m["read"]}
        if not {ids[0], ids[1]} <= unread or ids[2] in unread:
            self.fail(f"three at once: unread {sorted(unread)}, expected {ids[:2]} unread and {ids[2]} read")

        # The 30 s, then the list
        self.wait_screen("list", READ_S + 1.5)
        self.check("after 30 s: the list", "list focus=0")

        # The limits
        cjk = "中" * 666 + "ab"                         # 2,000 bytes
        big = self.post("Limits", cjk)
        ok, _, err = u.command("post Limits " + cjk + "c")
        if ok or "2001 bytes, 1 over" not in err:
            self.fail(f"a text of 2,001 bytes: {'accepted' if ok else err}")
        ok, _, err = u.command("post " + "n" * 33 + " too long a name")
        if ok or "33 bytes" not in err:
            self.fail(f"a name of 33 bytes: {'accepted' if ok else err}")
        self.wait_screen(f"read id={big} ", HELLO_S + 1.0)
        u.must("press cw 100")
        u.must("press cw 100")
        self.check("2,000 bytes, turned to its end", "read")
        u.must("press back")

        # A restart keeps them, their order and their read marks
        before = u.messages()
        u.restart()
        after = u.messages()
        if before != after:
            self.fail(f"a restart changed the messages: {len(before)} before, {len(after)} after")
        self.check("after a restart", "list")

        # 70 more: the newest 64 kept
        last = None
        for n in range(70):
            last = self.post("Bulk", f"bulk {n}")
        kept = u.messages()
        ids_kept = [m["id"] for m in kept]
        if ids_kept != list(range(last, last - 64, -1)):
            self.fail(f"after 70 more: {len(kept)} kept, ids {ids_kept[:3]}..{ids_kept[-3:]}, "
                      f"expected {last} down to {last - 63}")
        # Up to 8 hellos waiting (UI_HELLOS_WAITING) and one playing
        self.wait_screen("read", 9 * HELLO_S + 2.0)
        self.wait_screen("list", READ_S + 1.5)

        # A write cut half way: only that message, and the oldest whose slot it took, are gone
        before = u.messages()
        u.must("torn Torn half a record")
        u.restart()
        after = u.messages()
        if after != before[:-1]:
            self.fail(f"after a torn write: {len(after)} kept, expected the {len(before)} before less the oldest")
        again = self.post("After", "the next one after a torn write")
        if again != before[0]["id"] + 1:
            self.fail(f"after a torn write the next id is {again}, expected {before[0]['id'] + 1}")
        self.wait_screen(f"read id={again} ", HELLO_S + 1.0)
        self.check("after the torn write", "read")

        dropped = int(u.state()["dropped"])
        if dropped:
            self.fail(f"{dropped} knob events dropped")
        sheet = u.session / "gate2.png"
        save_panels(sheet, self.pictures, self.captions, columns=6)
        u.note(f"snaps and mocks side by side: {sheet}")
        return self.failures


class Gate3(Gate2):
    """ADR-001's gate 3 from this PC: the API over Wi-Fi, the Wi-Fi row and page, a restart. The unit must be set up
    (joined); the set-up itself is done by a person with the app."""

    def http(self, method, path, body=None, raw=None):
        data = raw if raw is not None else (json.dumps(body).encode("utf-8") if body is not None else None)
        headers = {"Content-Type": "application/json"} if data is not None else {}
        request = urllib.request.Request(f"http://{self.address}{path}", data=data, method=method, headers=headers)
        try:
            with urllib.request.urlopen(request, timeout=10) as reply:
                return reply.status, reply.headers, reply.read()
        except urllib.error.HTTPError as error:
            return error.code, error.headers, error.read()

    def png_panel(self, data, bright=True):
        """The API's PNG as a Panel (a 1 where the PNG is dark; on the negative glass, where it is light), each
        chunk's CRC checked."""
        if data[:8] != b"\x89PNG\r\n\x1a\n":
            raise RuntimeError("the screen is not a PNG")
        at, idat = 8, b""
        while at < len(data):
            length, kind = struct.unpack(">I4s", data[at:at + 8])
            chunk = data[at + 4:at + 8 + length]
            crc = struct.unpack(">I", data[at + 8 + length:at + 12 + length])[0]
            if zlib.crc32(chunk) != crc:
                raise RuntimeError(f"the PNG's {kind.decode()} chunk fails its CRC")
            if kind == b"IDAT":
                idat += data[at + 8:at + 8 + length]
            at += 12 + length
        raw = zlib.decompress(idat)
        depth = data[24]
        if depth == 8:
            # A screen with grey (ADR-003): as the glass shows it, so back to what was drawn
            stride = 1 + W
            panel = GreyPanel()
            for y in range(H):
                line = raw[y * stride + 1:(y + 1) * stride]
                panel.v[y] = [v if bright else 255 - v for v in line]
            return panel
        stride = 1 + W // 8
        panel = Panel()
        for y in range(H):
            line = raw[y * stride + 1:(y + 1) * stride]
            for x in range(W):
                bit = (line[x // 8] >> (7 - x % 8)) & 1
                panel.px[y][x] = bool(not bit if bright else bit)
        return panel

    def expect(self, label, status, want, body_has=None):
        code, _, body = status
        text = body.decode("utf-8", "replace")
        if code != want or (body_has and body_has not in text):
            self.fail(f"{label}: {code} {text[:120]}, expected {want}" + (f" saying '{body_has}'" if body_has else ""))
        else:
            self.unit.note(f"{label}: {code} {text[:100]}")

    def wait_joined(self, timeout):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            wifi = self.unit.wifi()
            if wifi["state"] == "joined":
                return wifi
            time.sleep(0.5)
        return None

    def steps(self):
        u = self.unit
        u.must("test 0")
        wifi = self.wait_joined(5)
        if wifi is None:
            self.fail(f"the unit is not on Wi-Fi ({u.wifi()['state']}): set it up with the app first")
            return self.failures
        self.address = wifi["address"]
        u.note(f"joined {wifi['network']} as {self.address}, {wifi['host']}")
        try:
            resolved = socket.gethostbyname(wifi["host"])
            u.note(f"{wifi['host']} resolves to {resolved} on this PC")
        except OSError as error:
            u.note(f"{wifi['host']} does not resolve on this PC ({error}); the address is used")

        code, _, body = self.http("GET", "/api/v1")
        index = json.loads(body) if code == 200 else {}
        if code != 200 or "post" not in index or index.get("name") != wifi["host"]:
            self.fail(f"GET /api/v1: {code} {body[:120]}")
        else:
            u.note(f"GET /api/v1: 200, {index['post']['request']}")

        # A post over Wi-Fi: its hello, then the message with its time
        posted_at = datetime.now()
        code, _, body = self.http("POST", "/api/v1/messages",
                                  {"from": "Claude", "text": "Gate 3: posted over Wi-Fi from the PC. 第三关通过！"})
        if code != 201:
            self.fail(f"POST: {code} {body[:120]}")
            return self.failures
        new_id = json.loads(body)["id"]
        u.note(f"POST /api/v1/messages: 201, id {new_id}")
        self.wait_screen("hello", 0.5)
        self.check("posted over Wi-Fi: its hello", "hello")
        what = self.wait_screen(f"read id={new_id} ", HELLO_S + 1.0)
        args = dict(word.split("=", 1) for word in what.split()[1:])
        stamp = args.get("time", "-")
        near = {(posted_at + timedelta(minutes=d)).strftime("%H:%M") for d in (-1, 0, 1)}
        if stamp not in near:
            self.fail(f"the message's time is '{stamp}', expected about {posted_at.strftime('%H:%M')} (this PC)")
        self.check("posted over Wi-Fi: the message with its time", f"read id={new_id} ")

        # The screen as an agent sees it, against the mock of what its header says it shows
        code, headers, body = self.http("GET", "/api/v1/screen")
        if code != 200:
            self.fail(f"GET /api/v1/screen: {code}")
        else:
            panel = self.png_panel(body)
            shown_what = headers.get("X-Screen", "")
            shown = self.mock_of(shown_what, u.messages(), u.wifi())
            wrong = differ(panel, shown) if shown else ["no mock"]
            u.note(f"GET /api/v1/screen: {shown_what}: " + ("equal" if not wrong else f"{len(wrong)} px differ"))
            if wrong:
                self.fail(f"the API's screen ({shown_what}) differs from its mock at {len(wrong)} pixels")
            self.pictures += [panel, shown or Panel()]
            self.captions += ["API: the screen", "mock"]

        code, _, body = self.http("GET", "/api/v1/messages")
        listed = json.loads(body) if code == 200 else []
        mine = next((m for m in listed if m["id"] == new_id), None)
        if mine is None or mine["time"] is None:
            self.fail(f"GET /api/v1/messages: {code}, id {new_id} " + ("missing" if mine is None else "has no time"))

        # Refusals, each with its reason
        self.expect("2,001 bytes", self.http("POST", "/api/v1/messages", {"from": "x", "text": "a" * 2001}), 400,
                    "2001 bytes, 1 over")
        self.expect("2,000 bytes", self.http("POST", "/api/v1/messages", {"from": "Limits", "text": "中" * 666 + "ab"}),
                    201)
        self.expect("not JSON", self.http("POST", "/api/v1/messages", raw=b"hello"), 400, "not a JSON object")
        self.expect("no text", self.http("POST", "/api/v1/messages", {"from": "x"}), 400, "must both be strings")
        self.expect("an empty name", self.http("POST", "/api/v1/messages", {"from": "", "text": "x"}), 400, "from is empty")
        self.expect("17,000 bytes", self.http("POST", "/api/v1/messages", raw=b"x" * 17000), 413, "at most")
        self.wait_screen("read", 2 * HELLO_S + 2.0)

        # The title, the menu, the Wi-Fi card, the confirmation (cancelled: a set-up needs the phone)
        u.must("press back")
        self.check("Back: the list at the newest", "list focus=0 ")
        u.must("press ccw")
        self.check("turned up: the title focused", "list focus=title ")
        u.must("press cw")
        self.check("and down: the newest again", "list focus=0 ")
        u.must("press ccw")
        u.must("press click")
        self.check("the title's click: the menu", "menu focus=0 ")
        u.must("press click")
        self.check("Wi-Fi: its card", "wifi focus=top ")
        u.must("press cw")
        u.must("press click")
        self.check("Set up again? opens on Cancel", "confirm setup=0")
        u.must("press cw")
        self.check("turned to Set up", "confirm setup=1")
        u.must("press ccw")
        u.must("press click")
        self.check("Cancel: the card again", "wifi focus=button ")
        u.must("press back")

        # A screen with grey (ADR-003), as an agent sees it: the Display page's PNG, 8 bits, against its mock
        u.must("press cw 2")
        u.must("press click")
        code, headers, body = self.http("GET", "/api/v1/screen")
        shown_what = headers.get("X-Screen", "") if code == 200 else ""
        if code != 200 or not shown_what.startswith("display ") or body[24] != 8:
            self.fail(f"GET /api/v1/screen on Display: {code}, '{shown_what}', not 8 bits of grey")
        else:
            panel = self.png_panel(body)
            shown = self.mock_of(shown_what, u.messages(), u.wifi())
            wrong = differ(panel, shown)
            u.note(f"GET /api/v1/screen: {shown_what}: " + ("equal" if not wrong else f"{len(wrong)} px differ"))
            if wrong:
                self.fail(f"the API's grey screen ({shown_what}) differs from its mock at {len(wrong)} pixels")
            self.pictures += [panel, shown]
            self.captions += ["API: Display, in grey", "mock"]
        u.must("press back")
        self.check("Back: the menu on Display", "menu focus=2 ")
        u.must("press back")
        self.check("Back twice: the list at its title", "list focus=title ")

        # A restart: on the network again by itself
        u.restart()
        started = time.monotonic()
        wifi = self.wait_joined(30)
        if wifi is None:
            self.fail("after a restart the unit was not on Wi-Fi within 30 s")
        else:
            u.note(f"after a restart: joined in {time.monotonic() - started + 3:.0f} s (from the restart)")
            self.address = wifi["address"]
            self.expect("a post after the restart",
                        self.http("POST", "/api/v1/messages", {"from": "Claude", "text": "Back after a restart."}), 201)
            self.wait_screen("read", HELLO_S + 1.5)
            self.check("after the restart", "read")

        sheet = u.session / "gate3.png"
        save_panels(sheet, self.pictures, self.captions, columns=6)
        u.note(f"snaps and mocks side by side: {sheet}")
        return self.failures


class MenuGate(Gate2):
    """ADR-002's menu: every page, each turn and click, against its mock; "Idle after" kept through a restart."""

    def to_list_title(self):
        """Back out of whatever is shown to the list, then up to its title."""
        u = self.unit
        u.must("test 0")
        for _ in range(4):
            u.must("press back")
        u.must(f"press ccw {len(u.messages()) + 2}")
        what = u.state()["screen"]
        if not (what.startswith("list focus=title") or what.startswith("empty")):
            self.fail(f"could not reach the list's title: the screen shows '{what}'")

    def idle_after(self):
        return int(self.unit.state()["screen"].split("idle=")[1].split()[0])

    def display(self):
        """The driver's contrast and gamma now (`display`)."""
        line = next(line for line in self.unit.must("display") if line.startswith("@display "))
        found = dict(word.split("=", 1) for word in line.split()[1:])
        return int(found["contrast"]), int(found["gamma"])

    def calibrate(self, contrast, gamma_steps):
        """From the menu on Display: the page, the contrast and the gamma turned by steps, kept."""
        u = self.unit
        u.must("press click")
        if contrast:
            u.must(f"press {'cw' if contrast > 0 else 'ccw'} {abs(contrast)}")
        u.must("press click")
        if gamma_steps:
            u.must(f"press {'cw' if gamma_steps > 0 else 'ccw'} {abs(gamma_steps)}")
        u.must("press click")

    def choose_idle(self, index):
        """From the menu at Idle after: its page, the choice at `index`, back to the menu."""
        u = self.unit
        u.must("press click")
        now = int(u.state()["screen"].split("now=")[1].split()[0])
        at = [s for s, _ in menu_mock.IDLE_CHOICES].index(now)
        if index > at:
            u.must(f"press cw {index - at}")
        elif index < at:
            u.must(f"press ccw {at - index}")
        u.must("press click")

    def run(self):
        u = self.unit
        self.to_list_title()
        u.must("press click")
        self.check("the title's click: the menu, on Wi-Fi", "menu focus=0 ")
        u.must("press cw")
        self.check("turned: Idle after", "menu focus=1 ")
        u.must("press cw 3")
        self.check("turned on: About, the last; the list scrolled", "menu focus=4 first=1 ")
        u.must("press ccw 5")
        self.check("turned up past Wi-Fi: the title", "menu focus=title ")
        u.must("press ccw")
        self.check("and on up: still the title", "menu focus=title ")
        u.must("press cw")

        # Wi-Fi: its card, its button, the dialog cancelled, its title
        u.must("press click")
        self.check("Wi-Fi: its card", "wifi focus=top ")
        u.must("press cw")
        self.check("turned down: Set up again", "wifi focus=button ")
        u.must("press click")
        self.check("Set up again? opens on Cancel", "confirm setup=0 ")
        u.must("press cw")
        self.check("turned to Set up", "confirm setup=1 ")
        u.must("press back")
        self.check("Back: the card, Set up again focused", "wifi focus=button ")
        u.must("press ccw 2")
        self.check("turned up: the card's title", "wifi focus=title ")
        u.must("press click")
        self.check("the title's click: the menu on Wi-Fi", "menu focus=0 ")

        # Idle after: its page, turned to its end, its title; a choice changed
        u.must("press cw")
        was = self.idle_after()
        u.must("press click")
        self.check("Idle after: its page", "idle focus=")
        u.must("press cw 6")
        self.check("turned to its end: Never", "idle focus=5 first=2 ")
        u.must("press ccw 7")
        self.check("turned up past the first: the title", "idle focus=title ")
        u.must("press click")
        self.check("the title's click: the menu, nothing changed", "menu focus=1 ")
        if self.idle_after() != was:
            self.fail(f"Idle after changed from {was} to {self.idle_after()} without a choice")
        self.choose_idle(2)
        self.check("5 min chosen", "menu focus=1 first=0 idle=300 ")

        # Display (ADR-003): the calibration page, both steps, undone by Back; a change kept
        u.must("press cw")
        self.check("turned: Display", "menu focus=2 ")
        panel_was = self.display()
        u.must("press click")
        self.check("Display: its first step, the contrast", "display step=contrast ")
        u.must("press ccw 2")
        self.check("turned down: the contrast less 2", f"display step=contrast contrast={panel_was[0] - 2} ")
        u.must("press click")
        self.check("clicked: the gamma", f"display step=gamma contrast={panel_was[0] - 2} gamma={panel_was[1]}")
        u.must("press cw")
        self.check("turned up: the gamma a tenth more", f"display step=gamma contrast={panel_was[0] - 2} gamma={panel_was[1] + 10}")
        u.must("press back")
        self.check("Back: the menu on Display", "menu focus=2 ")
        if self.display() != panel_was:
            self.fail(f"Back left the panel at {self.display()}, it was {panel_was}")
        else:
            u.note(f"Back undid both: contrast {panel_was[0]}, gamma {panel_was[1]}")
        self.calibrate(-1, 0)
        self.check("a contrast a step less kept: the menu on Display", "menu focus=2 ")

        # Doom (ADR-004): its dialog opens on Cancel, Cancel goes back (Play is the doom run's)
        u.must("press cw")
        self.check("turned: Doom", "menu focus=3 ")
        u.must("press click")
        self.check("Doom: asked first, on Cancel", "doom play=0 ")
        u.must("press cw")
        self.check("turned to Play", "doom play=1 ")
        u.must("press ccw")
        u.must("press click")
        self.check("Cancel: the menu on Doom", "menu focus=3 ")

        # About: its card and its title
        u.must("press cw")
        u.must("press click")
        self.check("About", "about focus=top ")
        u.must("press ccw")
        self.check("turned up: About's title", "about focus=title ")
        u.must("press click")
        self.check("the title's click: the menu on About", "menu focus=4 ")
        u.must("press click")
        u.must("press back")
        self.check("About, then Back: the menu on About", "menu focus=4 ")
        u.must("press back")
        self.check("Back: the list at its title", "list focus=title ")

        # Kept through a restart, then set back
        display_was = panel_was
        u.restart()
        self.to_list_title()
        u.must("press click")
        u.must("press cw")
        if self.idle_after() != 300:
            self.fail(f"after a restart Idle after is {self.idle_after()} s, 300 was chosen")
        else:
            u.note("after a restart: Idle after 5 min, as chosen")
        self.choose_idle([s for s, _ in menu_mock.IDLE_CHOICES].index(was))
        self.check(f"set back to {was} s", f"menu focus=1 first=0 idle={was} ")
        kept = self.display()
        if kept != (display_was[0] - 1, display_was[1]):
            self.fail(f"after a restart the panel is at {kept}, {(display_was[0] - 1, display_was[1])} was kept")
        else:
            u.note(f"after a restart: contrast {kept[0]}, gamma {kept[1]}, as kept")
        u.must("press cw")
        self.calibrate(+1, 0)
        if self.display() != display_was:
            self.fail(f"the panel set back to {self.display()}, it was {display_was}")
        u.must("press back")

        sheet = u.session / "menu.png"
        save_panels(sheet, self.pictures, self.captions, columns=6)
        u.note(f"snaps and mocks side by side: {sheet}")
        return self.failures


class IdleGate(Gate3):
    """ADR-002's idle clock, timed and pressed, each screen against its mock. The unit must be on the PC's network."""

    def leds(self):
        state = self.unit.state()
        return [int(v, 16) for v in state["leds"].split(",")]

    def expect_leds(self, label, level):
        want = CLOCK_LEVELS[level - 1]
        knob = min(want, KNOB_DAY)
        got = self.leds()
        if got != [want * 0x010101, knob * 0x010101, knob * 0x010101]:
            self.fail(f"{label}: LEDs {[f'{v:06x}' for v in got]}, expected backlight {want * 0x010101:06x}")
            return False
        return True

    def to_list(self):
        u = self.unit
        u.must("test 0")
        for _ in range(4):
            u.must("press back")

    def wait_clock(self, timeout):
        """Seconds until the clock, polled; None when it did not come."""
        start = time.monotonic()
        while time.monotonic() - start < timeout:
            if self.unit.state()["screen"].startswith("clock"):
                return time.monotonic() - start
            time.sleep(0.2)
        return None

    def run(self):
        u = self.unit
        start = u.state()
        was_after, was_level = int(start["idle_after"]), int(start["level"])
        try:
            return self.steps()
        finally:
            u.must(f"idle {was_after}")
            self.set_level(was_level)
            self.to_list()

    def set_level(self, level):
        """The clock's level set by the knob, as a person would, and stored (the bar's 2 s waited out)."""
        u = self.unit
        if not u.state()["screen"].startswith("clock"):
            u.must("idle")
        now = int(u.state()["level"])
        if level != now:
            u.must(f"press {'cw' if level > now else 'ccw'} {abs(level - now)}")
            time.sleep(2.5)

    def steps(self):
        u = self.unit
        wifi = self.wait_joined(5)
        if wifi is None:
            self.fail(f"the unit is not on Wi-Fi ({u.wifi()['state']}): the API's PNG needs it")
            return self.failures
        self.address = wifi["address"]

        # Idle after 30 s, timed from the last press
        self.to_list()
        u.must("idle 30")
        u.must("press back")
        after = self.wait_clock(40)
        if after is None:
            self.fail("Idle after 30 s: no clock in 40 s")
            return self.failures
        u.note(f"the clock came {after:.1f} s after the last press (Idle after 30 s)")
        if not 29.5 <= after <= 31.5:
            self.fail(f"the clock came after {after:.1f} s, expected 30")
        self.check("idle: the clock", "clock ")
        level = int(u.state()["level"])
        self.expect_leds(f"idle at level {level}", level)

        # The API's PNG: negative, as the glass shows it
        code, headers, body = self.http("GET", "/api/v1/screen")
        shown_what = headers.get("X-Screen", "") if code == 200 else ""
        if not shown_what.startswith("clock"):
            self.fail(f"GET /api/v1/screen while idle: {code} '{shown_what}'")
        else:
            panel = self.png_panel(body, bright=False)
            shown = self.mock_of(shown_what, u.messages(), u.wifi())
            wrong = differ(panel, shown)
            u.note(f"GET /api/v1/screen: {shown_what}: " + ("equal" if not wrong else f"{len(wrong)} px differ"))
            if wrong:
                self.fail(f"the API's clock differs from its mock at {len(wrong)} pixels")
            self.pictures += [clock_mock.glass(panel), clock_mock.glass(shown)]
            self.captions += ["API: the clock", "mock"]

        # Every level, down then up; a turn never wakes it
        u.must("press ccw 10")
        self.expect_leds("turned all the way down", 1)
        self.check("turned down: level 1 shown", "clock ")
        for want in range(2, 11):
            u.must("press cw")
            if int(u.state()["level"]) != want:
                self.fail(f"a turn up: level {u.state()['level']}, expected {want}")
            self.expect_leds(f"level {want}", want)
        self.check("turned all the way up: level 10", "clock ")
        u.must("press cw")
        if int(u.state()["level"]) != 10:
            self.fail("a turn past the top changed the level")
        time.sleep(2.5)
        self.check("2 s after the turn: the date again", "clock ")
        if not u.state()["screen"].startswith("clock"):
            self.fail("the turns woke the pager")

        # A click wakes it to the list and opens nothing; the backlight full again
        u.must("press click")
        self.check("a click: awake, the list", "list focus=0 ")
        if self.leds() != [0xffffff, 0x0f0f0f, 0x0f0f0f]:
            self.fail(f"awake: LEDs {self.leds()}, expected the day's")
        u.must("idle")
        u.must("press back")
        self.check("Back: awake, the list", "list focus=0 ")

        # A level kept through a restart, with Idle after
        self.set_level(4)
        u.restart()
        state = u.state()
        if (int(state["level"]), int(state["idle_after"])) != (4, 30):
            self.fail(f"after a restart: level {state['level']}, Idle after {state['idle_after']}; expected 4, 30")
        else:
            u.note("after a restart: level 4 and Idle after 30 s kept")
        self.wait_joined(30)

        # A post wakes it at full brightness; its message keeps its 30 s; then the clock again
        u.must("idle")
        if not self.expect_leds("idle again", 4):
            pass
        self.post("Claude", "ADR-002: the idle clock woke for this message.")
        self.wait_screen("hello", 1.0)
        if self.leds()[0] != 0xffffff:
            self.fail(f"the hello at {self.leds()[0]:06x}, expected full brightness")
        self.check("a post: awake, its hello", "hello")
        read_at = None
        list_at = None
        start = time.monotonic()
        while time.monotonic() - start < HELLO_S + READ_S + 5:
            screen = u.state()["screen"]
            if screen.startswith("read") and read_at is None:
                read_at = time.monotonic()
            if screen.startswith(("list", "clock")) and read_at is not None:
                list_at = time.monotonic()
                break
            time.sleep(0.3)
        if read_at is None or list_at is None or list_at - read_at < READ_S - 1:
            self.fail("the message by itself did not keep its 30 s")
        else:
            u.note(f"the message shown by itself for {list_at - read_at:.1f} s")
        after = self.wait_clock(5)
        if after is None:
            self.fail("after the message's 30 s (more than Idle after), no clock")
        else:
            self.check("then idle again, the message read", "clock ")

        # Never: no clock in 65 s (longer than the default minute)
        u.must("press click")
        u.must("idle 0")
        u.must("press back")
        if self.wait_clock(65) is not None:
            self.fail("Idle after Never: the clock came")
        else:
            u.note("Idle after Never: no clock in 65 s")

        sheet = u.session / "idle.png"
        save_panels(sheet, self.pictures, self.captions, columns=6)
        u.note(f"snaps and mocks side by side: {sheet}")
        return self.failures


def run_setup(unit, seconds):
    """
    A set-up done by a person with the app, followed: the set-up screen compared once with its mock, the Wi-Fi
    service's and the provisioning's log lines printed as they come (with their reasons), until the unit has joined
    after a set-up, or the time is up. Fails when the set-up screen differs from its mock, or no set-up ended joined.
    """
    gate = Gate2(unit)
    unit.note(f"following a set-up for up to {seconds:.0f} s: start it on the unit (Menu, Wi-Fi, Set up again)")
    seen_setup = False
    compared = False
    last_screen = None
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        state = unit.state()
        for line in unit.heard:
            if SETUP_LINES.search(line):
                unit.note(f"  log: {line.strip()}")
        unit.heard.clear()
        screen = state["screen"]
        if screen != last_screen:
            unit.note(f"screen: {screen}")
            last_screen = screen
        if screen.startswith("setup"):
            seen_setup = True
            if not compared:
                gate.check("the set-up screen", "setup")
                compared = True
        if seen_setup and unit.wifi()["state"] == "joined":
            unit.note("joined after the set-up")
            break
        time.sleep(0.5)
    else:
        gate.fail("no set-up ended joined in the time")
    if not seen_setup:
        gate.fail("no set-up screen was seen")
    if gate.pictures:
        save_panels(unit.session / "setup.png", gate.pictures, gate.captions)
    return gate.failures


def run_demos(unit):
    """
    The driver's demos (ADR-003), each timed by the unit; a clip's and a photo's only when one was sent. Afterwards
    the screen drawn again, against its mock.

    Returns:
        The failures.
    """
    gate = Gate2(unit)
    gate.check("before the demos")
    runs = [("demo 5 levels", "the 8 levels, diffused"), ("demo 5 levels bayer", "the 8 levels, ordered"),
            ("demo 15 ray", "the ray caster, ordered"), ("demo 5 picture", "the photo, diffused"),
            ("demo 10 clip bayer 24", "the clip at 24 a second, ordered"),
            ("demo 10 clip diffuse 24", "the clip at 24 a second, diffused")]
    for command, label in runs:
        ok, lines, err = unit.command(command, timeout=int(command.split()[1]) + 10)
        if not ok and "no clip" in err:
            unit.note(f"{label}: no clip sent, not run")
            continue
        if not ok:
            gate.fail(f"{command}: {err}")
            continue
        timing = next((line[6:] for line in lines if line.startswith("@demo ")), "")
        unit.note(f"{label}: {timing}")
        found = dict(word.split("=", 1) for word in timing.split())
        if "ray" in command or "clip" in command:
            if float(found["refresh_hz"]) < 59.0:
                gate.fail(f"{label}: the refresh at {found['refresh_hz']} Hz, not 60")
        elif float(found["refresh_hz"]) < 59.0:
            gate.fail(f"{label}: the refresh at {found['refresh_hz']} Hz, not 60")
    # A demo wakes the pager as a press would (the idle clock's dim backlight would hide its grey): the list after it
    gate.check("the screen drawn again after them")
    save_panels(unit.session / "demos.png", gate.pictures, gate.captions)
    return gate.failures


def send_clip(unit, frames):
    """Frames of 128 x 64 grey bytes as the unit's clip (`clip`), in order: one frame is a picture."""
    for n, frame in enumerate(frames):
        for part in range(4):
            unit.must(f"clip {n} {part} {base64.b64encode(frame[part * 2048:(part + 1) * 2048]).decode()}")


def look_pictures(photo, session):
    """The photo as a picture (stretched, the 1st to the 99th percentile, as grey_photo.py) and a pan of 24 frames."""
    probe = REPO / "tools" / "grey_probe"
    still, pan = session / "photo.txt", session / "pan.txt"
    for script, args in (("shrink.ps1", ["-Photo", str(photo), "-Out", str(still)]),
                         ("pan2grey.ps1", ["-Photo", str(photo), "-Frames", "24", "-Out", str(pan)])):
        subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(probe / script)] + args,
                       check=True, capture_output=True)
    grey = [int(v) for line in still.read_text(encoding="utf-8-sig").splitlines() if line.strip() for v in line.split()]
    flat = sorted(grey)
    lo, hi = flat[len(flat) // 100], flat[len(flat) * 99 // 100]
    picture = bytes(min(255, max(0, round((v - lo) * 255 / max(1, hi - lo)))) for v in grey)
    frames = [base64.b64decode(line.strip()) for line in pan.read_text(encoding="utf-8-sig").splitlines() if line.strip()]
    return picture, frames


def run_look(unit, photo):
    """
    The glass, for a person at the unit (ADR-003): what a snap cannot show, each in turn, what to look for printed
    first. Nothing is compared; a command that fails fails the run.
    """
    gate = MenuGate(unit)
    picture, frames = look_pictures(photo, unit.session) if photo else (None, None)

    def show(what, judge, command=None):
        unit.note(f"NOW: {what}. Look for: {judge}")
        if command:
            ok, _, err = unit.command(command, timeout=int(command.split()[1]) + 10)
            if not ok:
                gate.fail(f"{command}: {err}")

    show("the 8 levels, diffused, 10 s", "eight even steps from black to the glass; no flicker, no crawling",
         "demo 10 levels")
    show("the 8 levels, ordered (Bayer), 10 s", "the same steps; the pattern steady", "demo 10 levels bayer")
    if picture:
        send_clip(unit, [picture])
        show("the photo, 15 s", "as the probes showed it: the darks not crushed, the lights not burnt out",
             "demo 15 picture")
        send_clip(unit, frames)
        show("a pan over the photo at 24 a second, 15 s", "smooth motion, no tearing or smear beyond the glass's own",
             "demo 15 clip bayer 24")
    else:
        unit.note("no --photo: the photo and the pan left out")
    show("the ray caster, 15 s (the knob turns it)", "the walls' greys and the darks", "demo 15 ray")

    gate.to_list_title()
    for n in (1, 2):
        show(f"the hello ({n} of 2), 2 s", "she rises, breathes, blinks twice (half closed, shut, half closed), dips "
             "as the message comes; no square around her; the bubble's grey edge")
        gate.post("Claude", f"Look at the glass: hello {n} of 2.")
        gate.wait_screen("read", 5.0)
        time.sleep(3.0)
    gate.to_list_title()
    unit.must("press click")
    unit.must("press cw 2")
    unit.must("press click")
    gate.wait_screen("display", 3.0)
    show("the Display page, 30 s (turn to try; Back leaves it as it was)",
         "the circle one level off black and the one off the glass both just visible at the kept contrast")
    time.sleep(30.0)
    unit.must("press back")
    gate.to_list_title()
    unit.note("done: the list at its title")
    return gate.failures


class DoomRun:
    """
    ADR-004's Doom on the unit, from the pager and back. Doom's firmware answers on the same port (doom/main/
    doom_console.c); the port stays open across each restart, the CH343 being its own chip.
    """

    def __init__(self, unit):
        self.unit = unit
        self.failures = []
        self.pictures, self.captions = [], []
        self.measured = {"timedemos": [], "levels": []}

    def fail(self, text):
        self.unit.note(f"FAIL: {text}")
        self.failures.append(text)

    def wait_line(self, pattern, timeout):
        """Reads the port, every line logged, until one matches. Returns the match, or None at the timeout."""
        regex = re.compile(pattern)
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            self.unit.pending += self.unit.port.read(8192)
            while b"\n" in self.unit.pending:
                raw, self.unit.pending = self.unit.pending.split(b"\n", 1)
                text = ANSI.sub("", raw.decode("utf-8", "replace").rstrip("\r"))
                self.unit.log.write(text + "\n")
                found = regex.search(text)
                if found:
                    self.unit.log.flush()
                    return found
        self.unit.log.flush()
        return None

    def stats(self):
        lines = self.unit.must("stats")
        head = next(line for line in lines if line.startswith("@doom frames="))
        found = dict(word.split("=", 1) for word in head.split()[1:])
        found["screen"] = next((line[8:] for line in lines if line.startswith("@screen ")), "")
        return found

    def snap(self, caption, name=None):
        """
        The screen, with what Doom's HUD and menu showed on that frame (`@hud`, `@menu`): when the HUD showed anything,
        the mock's HUD (tools/ui_mock/doom_12864.py) is drawn over the snap and must change no pixel; a menu or a
        question covers the screen, and the mock's must equal it. The frame is kept as <name>.grey in the session, a
        byte a pixel, for the mock-up's frames.

        Returns:
            (what the screen shows, the HUD's values as the unit said, with "menu": the menu's or None)
        """
        what, panel = self.unit.snap()
        line = next((text for text in self.unit.last_lines if text.startswith("@hud ")), "")
        found = re.match(r"@hud shown=(\d) shade=\d+ ammo=(-?\d+) health=(-?\d+) armour=(-?\d+) keys=(\S+) message=(.*)$", line)
        if not found:
            raise RuntimeError(f"snap: no @hud line ({line!r})")
        hud = {"shown": found.group(1) == "1", "ammo": int(found.group(2)), "health": int(found.group(3)),
               "armour": int(found.group(4)), "keys": found.group(5).strip("-"), "message": found.group(6),
               "menu": self.menu_of(self.unit.last_lines)}
        if name:
            (self.unit.session / f"{name}.grey").write_bytes(bytes(v for row in panel.v for v in row))
        if hud["menu"]:
            drawn = GreyPanel()
            drawn.v = [row[:] for row in panel.v]
            if hud["menu"]["kind"] == "list":
                doom_mock.menu(drawn, hud["menu"]["title"], hud["menu"]["rows"], hud["menu"]["focus"])
            else:
                doom_mock.question(drawn, hud["menu"]["text"])
            wrong = differ(panel, drawn)
            if wrong:
                self.fail(f"{caption}: the menu differs from the mock's at {len(wrong)} pixels, first {wrong[:5]}")
        elif hud["shown"] or hud["message"]:
            drawn = GreyPanel()
            drawn.v = [row[:] for row in panel.v]
            if hud["shown"]:
                doom_mock.hud(drawn, None if hud["ammo"] < 0 else hud["ammo"], hud["health"], hud["armour"], hud["keys"])
            if hud["message"]:
                doom_mock.message(drawn, hud["message"])
            wrong = differ(panel, drawn)
            if wrong:
                self.fail(f"{caption}: the HUD differs from the mock's at {len(wrong)} pixels, first {wrong[:5]}")
        self.pictures.append(panel)
        self.captions.append(caption)
        return what, hud

    @staticmethod
    def menu_of(lines):
        """Doom's menu as the snap's `@menu` lines give it: a dict of its kind, title, rows and focus, or None."""
        menu = None
        for text in lines:
            if text.startswith("@menu list "):
                found = re.match(r"@menu list focus=(\d+) title=(.*)$", text)
                menu = {"kind": "list", "focus": int(found.group(1)), "title": found.group(2), "rows": []}
            elif text.startswith("@menurow ") and menu:
                found = re.match(r"@menurow available=(\d) value=(\S*) label=(.*)$", text)
                menu["rows"].append((found.group(3), found.group(2), found.group(1) == "1"))
            elif text.startswith("@menu question "):
                menu = {"kind": "question", "text": text[len("@menu question text="):].replace("\\n", "\n")}
        return menu

    def menu_now(self, caption):
        """A snap a moment after a press, and Doom's menu on it (None when none is up)."""
        time.sleep(0.4)
        return self.snap(caption)[1]["menu"]

    def menu_to(self, label, caption):
        """In the menu up, the knob turned to the row `label` and a snap of it. Returns the menu."""
        time.sleep(0.4)
        menu = self.snap(caption)[1]["menu"]
        self.pictures.pop()
        self.captions.pop()
        labels = [row[0] for row in (menu or {}).get("rows", [])]
        if label not in labels:
            raise RuntimeError(f"{caption}: no row {label!r} in {labels}")
        steps = labels.index(label) - menu["focus"]
        if steps:
            self.unit.must(f"press {'cw' if steps > 0 else 'ccw'} {abs(steps)}")
        menu = self.menu_now(caption)
        if not menu or menu["rows"][menu["focus"]][0] != label:
            self.fail(f"{caption}: the focus is not on {label!r}")
        return menu

    def menus(self):
        """
        Doom's menus as text, by the knob: each against the mock; Options; a new game's episode and skill (not
        started); a save named after the map in three clicks; the slot then listed by Load Game.
        """
        unit = self.unit
        unit.must("press back")
        menu = self.menu_now("the menu as text (Back)")
        if not menu or menu["title"] != "DOOM":
            self.fail(f"Back: not Doom's main menu as text ({menu})")
            return
        if "Read This!" in [row[0] for row in menu["rows"]]:
            self.fail("the main menu still has Read This!")
        self.menu_to("Options", "the menu on Options")
        unit.must("press click")
        menu = self.menu_now("Options")
        if not menu or [row[0] for row in menu["rows"]] != ["End Game", "Messages"]:
            self.fail(f"Options: not End Game and Messages ({menu})")
        unit.must("press back")
        time.sleep(0.4)
        if self.snap("Back: the menu closed")[1]["menu"]:
            self.fail("Back in Options did not close the menu")
        self.pictures.pop()
        self.captions.pop()

        unit.must("press back")
        self.menu_to("New Game", "the menu on New Game")
        unit.must("press click")
        menu = self.menu_now("New Game: the episode")
        if not menu or menu["title"] != "Which Episode?":
            self.fail(f"New Game: not the episodes ({menu})")
        unit.must("press click")
        menu = self.menu_now("the skill")
        if not menu or menu["title"] != "Choose Skill Level:":
            self.fail(f"the episode: not the skill ({menu})")
        unit.must("press back")

        unit.must("press back")
        self.menu_to("Save Game", "the menu on Save Game")
        unit.must("press click")
        menu = self.menu_now("Save Game")
        if not menu or menu["title"] != "Save Game" or len(menu["rows"]) != 8:
            self.fail(f"Save Game: not its 8 slots ({menu})")
            unit.must("press back")
            return
        # The empty slots share their label: the last is reached by turning, not by name
        if menu["focus"] != 7:
            unit.must(f"press cw {7 - menu['focus']}")
        menu = self.menu_now("Save Game: the last slot")
        if not menu or menu["focus"] != 7:
            self.fail(f"Save Game: the focus is not on the last slot ({menu and menu['focus']})")
        unit.must("press click")
        menu = self.menu_now("Save Game: the last slot named")
        named = menu["rows"][menu["focus"]][0] if menu else ""
        if not named.startswith("E1M") or not named.endswith("_"):
            self.fail(f"Save Game: the slot's name {named!r}, not the map's")
        unit.must("press click")
        deadline = time.monotonic() + 10.0
        while time.monotonic() < deadline:
            saved = self.hud_now("Save Game: saved by the knob")
            if saved["message"].lower().startswith("game saved"):
                break
        else:
            self.fail(f"a save by the knob: no 'game saved' (the HUD says {saved['message']!r})")
        unit.must("press back")
        self.menu_to("Load Game", "the menu on Load Game")
        unit.must("press click")
        menu = self.menu_now("Load Game")
        if not menu or menu["rows"][7][0] != named.rstrip("_") or not menu["rows"][7][2]:
            self.fail(f"Load Game: the last slot is not {named.rstrip('_')!r} ({menu and menu['rows'][7]})")
        unit.must("press back")
        unit.note(f"menus: as text, each against the mock; saved and listed as {named.rstrip('_')!r} by the knob")

    @staticmethod
    def wad_backlights():
        """
        Each of Doom's palettes as the backlight lights it (ADR-006), from the WAD on this PC: the colour the palette
        gives the normal palette's white, white itself for palette 0. None without the WAD.
        """
        path = REPO / "doom" / "wad" / "doom1.wad"
        if not path.exists():
            return None
        data = path.read_bytes()
        count, directory = struct.unpack("<ii", data[4:12])
        for n in range(count):
            at, size, name = struct.unpack("<ii8s", data[directory + 16 * n:directory + 16 * n + 16])
            if name.rstrip(b"\0") == b"PLAYPAL":
                playpal = data[at:at + size]
                break
        else:
            return None
        normal = [playpal[i * 3:i * 3 + 3] for i in range(256)]
        white = max(range(256), key=lambda i: sum(normal[i]))
        lit = {pal: playpal[(pal * 256 + white) * 3:(pal * 256 + white) * 3 + 3].hex() for pal in range(len(playpal) // 768)}
        lit[0] = "ffffff"
        return lit

    def tints(self):
        """
        ADR-006: Doom's flashes as the backlight's colour. In E1M1, a hurt, a pick-up and the radiation suit set by
        `flash`; while each fades, every palette Doom shows lights the backlight as the WAD says, and it ends white.
        """
        unit = self.unit
        lit = self.wad_backlights()
        if lit is None:
            self.fail("tints: no doom/wad/doom1.wad on this PC to compute the colours from")
            return
        self.level(1, 1)
        seen_all = {}
        for kind, tics, palettes, end in (("damage", 64, range(1, 9), None), ("bonus", 32, range(9, 13), None),
                                          ("suit", 400, (13,), "flash suit 0")):
            unit.must(f"flash {kind} {tics}")
            seen = {}
            deadline = time.monotonic() + (2.0 if end else tics / 35 + 2.0)
            while time.monotonic() < deadline:
                now = self.stats()
                palette, backlight = int(now["palette"]), now["backlight"]
                seen.setdefault(palette, set()).add(backlight)
                if palette == 0 and any(p in seen for p in palettes):
                    break
            if end:
                unit.must(end)
                time.sleep(0.5)
                now = self.stats()
                seen.setdefault(int(now["palette"]), set()).add(now["backlight"])
            shown = [p for p in seen if p in palettes]
            if not shown:
                self.fail(f"tints: {kind} showed none of its palettes ({sorted(seen)})")
            for palette, colours in seen.items():
                if colours != {lit[palette]}:
                    self.fail(f"tints: {kind}, palette {palette}: the backlight {sorted(colours)}, the WAD's {lit[palette]}")
            final = self.stats()
            if (int(final["palette"]), final["backlight"]) != (0, "ffffff"):
                self.fail(f"tints: after {kind}, palette {final['palette']} and {final['backlight']}, not white")
            seen_all[kind] = {p: lit[p] for p in sorted(shown)}
            unit.note(f"tints: {kind}: palettes {sorted(shown)}, lit {[lit[p] for p in sorted(shown)]}; then white")
        self.measured["tints"] = seen_all

    def key(self, name, hold=0.15):
        self.unit.must(f"key down {DOOM_KEYS[name]}")
        time.sleep(hold)
        self.unit.must(f"key up {DOOM_KEYS[name]}")

    def in_pager(self, timeout):
        """Whether the pager answers `state` within the time."""
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            ok, lines, _ = self.unit.command("state", timeout=2.0)
            if ok and lines and lines[0].startswith("@state "):
                return True
            time.sleep(0.5)
        return False

    def enter(self):
        """From the pager into Doom, until it has drawn. Returns the seconds it took."""
        start = time.monotonic()
        ok, _, err = self.unit.command("doom")
        if not ok:
            raise RuntimeError(f"doom: {err}")
        if not self.wait_line(r"@doom started", 15.0):
            raise RuntimeError("Doom's firmware did not start in 15 s")
        while time.monotonic() - start < 40.0:
            if int(self.stats()["frames"]) > 0:
                took = time.monotonic() - start
                self.unit.note(f"into Doom: drawing {took:.1f} s after `doom`")
                return took
            time.sleep(0.5)
        raise RuntimeError("Doom drew nothing in 40 s")

    def level(self, episode, mission):
        """A new game at E<episode>M<mission>, played a few seconds standing. Returns its stats."""
        self.unit.must(f"warp {episode} {mission}")
        want = f"doom level e{episode}m{mission} "
        deadline = time.monotonic() + 20.0
        while time.monotonic() < deadline:
            now = self.stats()
            if now["screen"].startswith(want):
                break
            time.sleep(0.3)
        else:
            raise RuntimeError(f"warp {episode} {mission}: the screen still says {now['screen']}")
        time.sleep(3.0)
        return self.stats()

    def hud_now(self, caption):
        """A snap a moment after the game has run on, and what its HUD showed."""
        time.sleep(0.6)
        return self.snap(caption)[1]

    def play(self):
        """
        ADR-004's gate 2 from the console: E1M1 walked and shot at by key changes, as tools/doom_keys sends them; a
        terminal's `f` fires too; the game saved in slot 0 (`save`, PrBoom's own save), its HUD's values kept for
        load_saved() after a trip through the pager.
        """
        unit = self.unit
        self.level(1, 1)
        start = self.hud_now("E1M1: before the walk")
        before = [row[:] for row in self.pictures[-1].v]
        self.key("up", hold=1.0)
        self.hud_now("E1M1: after a second's walk")
        moved = sum(1 for y in range(H) for x in range(W) if self.pictures[-1].v[y][x] != before[y][x])
        unit.note(f"walk: {moved} pixels changed")
        if moved < W * H // 10:
            self.fail(f"a second's walk changed only {moved} pixels")
        self.key("fire", hold=0.1)
        fired = self.hud_now("E1M1: one shot (Ctrl)")
        if fired["ammo"] != start["ammo"] - 1:
            self.fail(f"a shot: ammo {start['ammo']} became {fired['ammo']}, not one less")
        ok, _, err = unit.command("term")
        if not ok:
            self.fail(f"term: {err}")
        unit.port.write(b"f")
        time.sleep(0.8)
        unit.port.write(bytes([0x1d]))
        if not self.wait_line(r"@term left", 5.0):
            self.fail("term: Ctrl+] did not leave")
        termed = self.hud_now("E1M1: one shot from a terminal (f)")
        if termed["ammo"] != fired["ammo"] - 1:
            self.fail(f"a terminal's f: ammo {fired['ammo']} became {termed['ammo']}, not one less")

        unit.must("save 0")
        deadline = time.monotonic() + 10.0
        while time.monotonic() < deadline:
            saved = self.hud_now("E1M1: saved in slot 0")
            if saved["message"].lower().startswith("game saved"):
                break
        else:
            self.fail(f"save 0: no 'game saved' (the HUD says {saved['message']!r})")
        self.saved = saved
        unit.note(f"saved: ammo {saved['ammo']}, health {saved['health']}")
        self.measured["save"] = {"ammo": saved["ammo"], "health": saved["health"]}

    def load_saved(self):
        """The game saved by play() loaded after a trip through the pager: E1M1, the same ammo and health."""
        unit = self.unit
        self.level(1, 5)            # elsewhere first, so a load that did nothing shows
        unit.must("load 0")
        deadline = time.monotonic() + 15.0
        while time.monotonic() < deadline:
            if self.stats()["screen"].startswith("doom level e1m1 "):
                break
            time.sleep(0.3)
        else:
            self.fail("load 0: not back in E1M1")
            return
        loaded = self.hud_now("E1M1: loaded from slot 0, after the pager")
        if (loaded["ammo"], loaded["health"]) != (self.saved["ammo"], self.saved["health"]):
            self.fail(f"load 0: ammo {loaded['ammo']}, health {loaded['health']}; saved "
                      f"{self.saved['ammo']}, {self.saved['health']}")
        unit.note("load: E1M1 as saved, through the pager")

    def knob_quit(self):
        """
        Doom left by the unit's knob and Back alone (ADR-004's gate 3): Back opens Doom's menu, a turn up wraps to
        Quit Game, a click chooses it and a click answers yes; the pager comes back.
        """
        unit = self.unit
        unit.must("press back")
        time.sleep(0.4)
        if "menu=1" not in self.stats()["screen"]:
            self.fail("the knob: Back did not open Doom's menu")
        unit.must("press ccw")
        unit.must("press click")
        time.sleep(0.4)
        self.snap("the knob: Quit Game, asked")
        # Doom may leave before the press's @ok: its leave line is looked for in the reply too
        _, lines, _ = unit.command("press click")
        if not any(line.startswith("@doom leave 0") for line in lines) and not self.wait_line(r"@doom leave 0", 10.0):
            self.fail("the knob: Quit Game did not leave Doom")
        if not self.in_pager(30.0):
            raise RuntimeError("after Quit Game by the knob: the pager does not answer in 30 s")
        unit.note("the knob: out of Doom by Back, Quit Game and yes; the pager back")

    def knob_enter(self):
        """Doom started from the pager's menu by the knob alone: the Doom row, its dialog on Cancel, turned to Play."""
        unit = self.unit
        gate = MenuGate(unit)
        gate.to_list_title()
        unit.must("press click")
        unit.must("press cw 3")
        gate.check("the menu on Doom", "menu focus=3 ")
        unit.must("press click")
        gate.check("Play Doom? on Cancel", "doom play=0 ")
        unit.must("press cw")
        gate.check("turned to Play", "doom play=1 ")
        self.pictures += gate.pictures
        self.captions += gate.captions
        self.failures += gate.failures
        start = time.monotonic()
        # The pager restarts before the press's @ok: Doom's start line may come in the press's reply
        _, lines, _ = unit.command("press click", timeout=3.0)
        if not any(line.startswith("@doom started") for line in lines) and not self.wait_line(r"@doom started", 15.0):
            raise RuntimeError("Play: Doom's firmware did not start in 15 s")
        while time.monotonic() - start < 40.0:
            if int(self.stats()["frames"]) > 0:
                unit.note(f"the knob: into Doom from the menu, drawing {time.monotonic() - start:.1f} s after Play")
                return
            time.sleep(0.5)
        raise RuntimeError("Play: Doom drew nothing in 40 s")

    def run(self):
        unit = self.unit
        if not self.in_pager(5.0):
            raise RuntimeError("the pager does not answer: the run starts from the pager")
        before = [message["id"] for message in unit.messages()]
        unit.note(f"the pager: {len(before)} messages kept")

        self.measured["enter_s"] = round(self.enter(), 1)
        time.sleep(2.0)
        self.snap("the demo, as it starts", "demo")

        for demo in (1, 2, 3):
            unit.must(f"timedemo {demo}")
            done = self.wait_line(r"@timedemo gametics=(\d+) realtics=(\d+) fps=([\d.]+)", 240.0)
            if not done:
                self.fail(f"timedemo {demo}: no report in 240 s")
                continue
            gametics, realtics, fps = int(done.group(1)), int(done.group(2)), float(done.group(3))
            unit.note(f"demo {demo}: {gametics} tics in {realtics} ({fps} frames a second)")
            self.measured["timedemos"].append({"demo": demo, "gametics": gametics, "realtics": realtics, "fps": fps})

        for mission in range(1, 10):
            now = self.level(1, mission)
            row = {"map": f"E1M{mission}", "fps": float(now["fps"]), "engine_us": int(now["engine_us"]),
                   "convert_us": int(now["convert_us"]), "present_us": int(now["present_us"]),
                   "internal_least": int(now["internal_least"]), "psram_least": int(now["psram_least"]),
                   "zone_needed": int(now["zone_needed"]), "zone_needed_peak": int(now["zone_needed_peak"]),
                   "zone_cache": int(now["zone_cache"])}
            self.measured["levels"].append(row)
            unit.note(f"E1M{mission}: {row}")
            _, hud = self.snap(f"E1M{mission}", f"e1m{mission}")
            if not hud["shown"]:
                self.fail(f"E1M{mission}: no HUD")

        self.play()
        self.menus()
        self.tints()

        self.key("escape")
        time.sleep(0.5)
        if "menu=1" not in self.stats()["screen"]:
            self.fail("Esc did not open Doom's menu")
        self.snap("the menu (Esc)")
        self.key("escape")

        ok, _, err = unit.command("quit")
        if not ok:
            self.fail(f"quit: {err}")
        if not self.wait_line(r"@doom leave 0", 10.0):
            self.fail("quit: Doom did not leave")
        if not self.in_pager(30.0):
            raise RuntimeError("after quit: the pager does not answer in 30 s")
        after = [message["id"] for message in unit.messages()]
        if after != before:
            self.fail(f"the pager's messages changed through Doom: {len(before)} before, {len(after)} after")
        unit.note("quit: back in the pager, its messages as before")

        self.enter()
        self.load_saved()
        self.knob_quit()
        self.knob_enter()
        unit.must("crash")
        if not self.wait_line(r"Guru Meditation|panic", 15.0):
            self.fail("crash: no fault reported")
        if not self.in_pager(40.0):
            raise RuntimeError("after a crash: the pager does not answer in 40 s")
        unit.note("crash: back in the pager")

        save_panels(unit.session / "doom.png", self.pictures, self.captions, columns=4)
        (unit.session / "doom.json").write_text(json.dumps(self.measured, indent=2), encoding="utf-8")
        unit.note(f"measured: {json.dumps(self.measured)}")
        return self.failures


class PadRun(DoomRun):
    """
    ADR-007's controller, with a person holding it: every prompt says what to do, and the run waits for the key Doom
    received from it (`@padkey`, printed while `pad watch 1`).
    """

    PROMPT_S = 30.0
    KEYS_GAME = [
        ("Push the LEFT stick LEFT a little, and let go", [ord(",")]),
        ("Push the LEFT stick RIGHT a little, and let go", [ord(".")]),
        ("CLICK the LEFT stick in, and let go", [DOOM_KEYS["run"]]),
        ("Pull the RIGHT TRIGGER, and let go", [DOOM_KEYS["fire"]]),
        ("Press A, and let go", [DOOM_KEYS["use"]]),
        ("Press the RIGHT BUMPER, and let go", [ord(str(n)) for n in range(1, 8)]),
        ("Press the LEFT BUMPER, and let go", [ord(str(n)) for n in range(1, 8)]),
        ("Press VIEW (the left small button), and let go: the map", [DOOM_KEYS["map"]]),
        ("Press VIEW again, to close the map", [DOOM_KEYS["map"]]),
        ("Press MENU (the right small button), and let go: Doom's menu opens", [DOOM_KEYS["escape"]]),
    ]
    KEYS_MENU = [
        ("Press the D-pad DOWN, and let go", [DOOM_KEYS["down"]]),
        ("Press the D-pad UP, and let go", [DOOM_KEYS["up"]]),
        ("Press A, and let go: the episode menu opens", [DOOM_KEYS["enter"]]),
        ("Press B, and let go: back to the main menu", [127]),
        ("Press MENU, and let go: the menu closes", [DOOM_KEYS["escape"]]),
    ]

    def __init__(self, unit):
        super().__init__(unit)
        self.measured = {"keys": {}}

    def pad(self):
        line = next(text for text in self.unit.must("pad") if text.startswith("@pad "))
        # A value runs to the next key: the controller's name has spaces ("Xbox Wireless Controller")
        return dict(re.findall(r"(\w+)=(.*?)(?= \w+=|$)", line[5:]))

    def ask(self, text):
        self.unit.note(f">>> {text}")

    def wait_pad(self, state, timeout):
        """Seconds until the controller's state is `state`, or None at the timeout."""
        start = time.monotonic()
        while time.monotonic() - start < timeout:
            if self.pad()["state"] == state:
                return time.monotonic() - start
            time.sleep(0.5)
        return None

    def key_pair(self, codes, timeout):
        """The first key of `codes` pressed, and its release. Returns (code, seconds held) or None."""
        wanted = "|".join(str(code) for code in codes)
        down = self.wait_line(rf"@padkey down ({wanted})\b", timeout)
        if not down:
            return None
        pressed = time.monotonic()
        code = down.group(1)
        if not self.wait_line(rf"@padkey up {code}\b", timeout):
            return None
        return int(code), time.monotonic() - pressed

    def control(self, text, codes):
        self.ask(text)
        got = self.key_pair(codes, self.PROMPT_S)
        if got is None:
            self.fail(f"{text}: no key {codes} pressed and let go in {self.PROMPT_S:.0f} s")
            return
        self.unit.note(f"  key {got[0]} pressed and let go after {got[1]:.2f} s")
        self.measured["keys"][text] = got[0]

    def turn(self, text, sign, field="turn"):
        """A stick held: Doom's turn (or its walk, `move`) that way, by how far it is pushed."""
        self.ask(text)
        deadline = time.monotonic() + self.PROMPT_S
        most = 0
        least_most = 100 if field == "turn" else 20
        while time.monotonic() < deadline:
            turn = int(self.pad()[field])
            most = turn if abs(turn) > abs(most) else most
            if most * sign >= least_most:
                break
            time.sleep(0.2)
        if most * sign <= 0:
            self.fail(f"{text}: no turn that way ({most})")
        self.unit.note(f"  the {field} reached {most} a tic")
        self.measured.setdefault(f"{field}_most", []).append(most)

    def run(self):
        if self.in_pager(3.0):
            self.enter()
        self.stats()
        self.unit.must("pad forget")
        time.sleep(1.0)
        if int(self.pad()["bonded"]) != 0:
            self.fail("pad forget: a pairing is still kept")

        self.ask("Hold the controller's PAIR button (on its top, by the USB port) until the Xbox logo flashes fast")
        took = self.wait_pad("connected", 90.0)
        if took is None:
            for line in self.unit.must("pad seen"):
                self.unit.note(f"  heard: {line}")
            raise RuntimeError("the controller did not connect in 90 s")
        time.sleep(2.0)
        pad = self.pad()
        self.unit.note(f"paired in {took:.1f} s: {pad['name']} {pad['addr']}, interval {pad['interval_us']} us, "
                       f"battery {pad['battery']}%, {pad['bonded']} pairing kept")
        self.measured.update(paired_s=round(took, 1), name=pad["name"], interval_us=int(pad["interval_us"]),
                             battery=int(pad["battery"]))
        if int(pad["bonded"]) != 1:
            self.fail(f"after pairing: {pad['bonded']} pairings kept, not 1")
        if int(pad["reports"]) == 0:
            self.fail("after pairing: no report read")

        self.unit.must("warp 1 1")
        time.sleep(3.0)
        self.unit.must("pad watch 1")
        for text, codes in self.KEYS_GAME + self.KEYS_MENU:
            self.control(text, codes)
        self.unit.must("pad watch 0")
        self.turn("Push the LEFT stick UP all the way, and hold it until told", 1, "move")
        self.ask("Let go")
        self.turn("Pull the LEFT stick DOWN all the way, and hold it until told", -1, "move")
        self.ask("Let go")
        self.turn("Push the RIGHT stick RIGHT all the way, and hold it until told", 1)
        self.ask("Let go")
        self.turn("Push the RIGHT stick LEFT all the way, and hold it until told", -1)
        self.ask("Let go")
        time.sleep(1.0)

        # Lost: a key held as the controller goes, let go by Doom, not by the person
        self.unit.must("pad watch 1")
        self.ask("Pull the RIGHT TRIGGER and keep it pulled; then hold the XBOX button until the controller turns off")
        if not self.wait_line(rf"@padkey down {DOOM_KEYS['fire']}\b", self.PROMPT_S):
            self.fail("lost: the trigger was not pulled")
        elif not self.wait_line(rf"@padkey up {DOOM_KEYS['fire']}\b", 60.0):
            self.fail("lost: the trigger's key was never let go")
        else:
            state = self.pad()["state"]
            if state == "connected":
                self.fail("lost: the trigger was let go while the controller was still connected")
            else:
                self.unit.note(f"  the trigger's key let go as the controller went ({state})")
        self.unit.must("pad watch 0")
        _, hud = self.snap("controller lost")
        if "lost" not in hud["message"].lower():
            self.fail(f"lost: the message is {hud['message']!r}, not 'Controller lost'")

        self.ask("Press the XBOX button to turn the controller on again")
        took = self.wait_pad("connected", 60.0)
        if took is None:
            self.fail("the controller did not come back in 60 s")
        else:
            self.unit.note(f"  connected again {took:.1f} s after the prompt")
            self.measured["reconnect_s"] = round(took, 1)

        # Through the pager and back: the pairing kept in NVS
        self.unit.must("quit")
        if not self.in_pager(40.0):
            raise RuntimeError("quit: the pager does not answer in 40 s")
        self.enter()
        self.ask("If the controller's logo is off, press the XBOX button")
        took = self.wait_pad("connected", 60.0)
        pad = self.pad()
        if took is None:
            self.fail("after a trip to the pager: the controller was not found in 60 s")
        elif int(pad["bonded"]) != 1:
            self.fail(f"after a trip to the pager: {pad['bonded']} pairings kept")
        else:
            self.unit.note(f"  found again without pairing {took:.1f} s after Doom started")
            self.measured["found_after_restart_s"] = round(took, 1)

        stats = self.stats()
        self.measured.update(internal_least=int(stats["internal_least"]), psram_least=int(stats["psram_least"]))
        self.unit.note(f"internal RAM at its least {stats['internal_least']}, PSRAM {stats['psram_least']}")
        if self.pictures:
            save_panels(self.unit.session / "pad.png", self.pictures, self.captions)
        (self.unit.session / "pad.json").write_text(json.dumps(self.measured, indent=2), encoding="utf-8")
        self.unit.note(f"measured: {json.dumps(self.measured)}")
        return self.failures


def run_watch(unit, seconds):
    last = None
    end = time.monotonic() + seconds
    unit.note(f"watching for {seconds} s: turn the knob, click it, press Back")
    while time.monotonic() < end:
        now = unit.state()
        shown = {key: now[key] for key in ("turns", "clicks", "backs", "last", "dropped", "screen")}
        if shown != last:
            unit.note(" ".join(f"{key}={value}" for key, value in shown.items()))
            last = shown
        time.sleep(0.5)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", required=True, help="the CH343's COM port")
    sub = parser.add_subparsers(dest="action", required=True)
    send = sub.add_parser("send")
    send.add_argument("commands", nargs="+")
    sub.add_parser("snap")
    sub.add_parser("gate1")
    sub.add_parser("gate2")
    sub.add_parser("gate3")
    sub.add_parser("menu")
    sub.add_parser("idle")
    sub.add_parser("demos")
    sub.add_parser("doom")
    sub.add_parser("pad")
    look = sub.add_parser("look")
    look.add_argument("--photo", type=Path, help="a photo for the photo and the pan (any format Windows reads)")
    setup = sub.add_parser("setup")
    setup.add_argument("seconds", type=float)
    watch = sub.add_parser("watch")
    watch.add_argument("seconds", type=float)
    args = parser.parse_args()
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")

    session = REPO / "logs" / "rc" / datetime.now().strftime("%Y%m%d-%H%M%S")
    session.mkdir(parents=True, exist_ok=True)
    failures = []
    unit = Unit(args.port, session)
    try:
        if args.action == "send":
            for line in args.commands:
                ok, lines, err = unit.command(line)
                for text in lines:
                    print(text)
                print("@ok" if ok else f"@err {err}")
                if not ok:
                    failures.append(f"{line}: {err}")
        elif args.action == "snap":
            what, panel = unit.snap()
            path = session / "snap.png"
            save_panels(path, [panel], [""])
            unit.note(f"snap: {what}: {path}")
        elif args.action == "gate1":
            failures = run_gate1(unit)
        elif args.action == "setup":
            failures = run_setup(unit, args.seconds)
        elif args.action == "gate3":
            failures = Gate3(unit).run()
        elif args.action == "gate2":
            failures = Gate2(unit).run()
        elif args.action == "menu":
            failures = MenuGate(unit).run()
        elif args.action == "idle":
            failures = IdleGate(unit).run()
        elif args.action == "demos":
            failures = run_demos(unit)
        elif args.action == "look":
            failures = run_look(unit, args.photo)
        elif args.action == "doom":
            failures = DoomRun(unit).run()
        elif args.action == "pad":
            failures = PadRun(unit).run()
        elif args.action == "watch":
            run_watch(unit, args.seconds)
    except Exception as error:  # noqa: BLE001 - any failure is the run's verdict
        failures.append(f"{type(error).__name__}: {error}")
    finally:
        unit.close()
    print(f"session: {session}")
    print("VERDICT PASS" if not failures else "VERDICT FAIL " + "; ".join(failures))
    return 0 if not failures else 1


if __name__ == "__main__":
    sys.exit(main())
