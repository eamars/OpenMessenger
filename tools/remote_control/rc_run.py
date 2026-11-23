"""
Drives a unit over its console (main/tools/console.c) on the CH343's COM port, keeps each session's log in
logs/rc/<time>/, and ends with `VERDICT PASS` or `VERDICT FAIL <reasons>` (exit 0 or 1).

    venv\\Scripts\\python tools\\remote_control\\rc_run.py --port COM15 send state "press cw 2"
    venv\\Scripts\\python tools\\remote_control\\rc_run.py --port COM15 snap
    venv\\Scripts\\python tools\\remote_control\\rc_run.py --port COM15 gate1
    venv\\Scripts\\python tools\\remote_control\\rc_run.py --port COM15 gate2
    venv\\Scripts\\python tools\\remote_control\\rc_run.py --port COM15 watch 20

- `send`: commands one after another, each reply printed; an `@err` fails the run.
- `snap`: the screen as a PNG in the session's folder, with what the unit says it shows.
- `gate1`: ADR-001's gate 1 on the test screen (`test 1`): presses of every kind, each `state` checked against what
  was pressed and each snap against tools/ui_mock/test_12864.py's picture of that state, pixel for pixel; the flip
  asked and undone; back to the list (`test 0`). Nothing on the unit is stored.
- `gate2`: ADR-001's gate 2, the pager without a network. **It erases the unit's messages.** Every screen it meets
  is compared with tools/ui_mock/pager_12864.py's picture of what the unit says it shows (`@screen`), pixel for
  pixel: the hello at its step, a message at its line and rule, the list at its focus. On the way: the flow (hello,
  message, list, the 30 s), the knob in each, messages that arrive together, the limits, a restart, the 64 kept of
  70 more, and a write cut half way. About two minutes.
- `gate3`: ADR-001's gate 3 from this PC, the unit set up and on the PC's network: the API over HTTP (the index, a
  post and its hello, the message's time, the screen's PNG against its mock, the messages listed, every refusal
  with its reason), the list's title, Settings and the confirmation (cancelled: a set-up needs the phone), a restart
  and the network joined again. Each screen against its mock, as gate2.
- `setup <s>`: a set-up done by a person with the app, followed: the set-up screen against its mock, the Wi-Fi and
  provisioning log lines with their reasons, until the unit has joined.
- `watch <s>`: the state every half second while a person turns, clicks and presses Back; each change printed.

The port is opened with DTR and RTS released: on the ESP32-S3-Pico they drive the chip's reset and boot pins.
"""
import argparse
import base64
import json
import re
import socket
import struct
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
from panel import Panel, H, W, write_sheet  # noqa: E402
from test_12864 import test_screen  # noqa: E402
import pager_12864 as mock  # noqa: E402

REPLY_TIMEOUT_S = 5.0
# The console's reply lines, by their tags (main/tools/console.c)
REPLY_TAG = re.compile(r"@(?:ok|err|sd|snap|screen|state|msg|wifi|clock|pins|posted|help)(?:\b|$)")
ANSI = re.compile(r"\x1b\[[0-9;]*m")
# The log lines a set-up is followed by: the Wi-Fi service's, the provisioning's, the radio's state and reasons
SETUP_LINES = re.compile(r"WiFi:|network_prov|protocomm|security|wifi:state|disconnect|reason|Clock:", re.I)
HELLO_S = 2.0
READ_S = 30.0


class Unit:
    """The console of one unit, with the session's log."""

    def __init__(self, port, session):
        self.session = session
        self.log = open(session / "console.log", "a", encoding="utf-8")
        self.port_name = port
        self.port = None
        self.heard = []                 # the log's lines read since last taken (not replies)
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
        lines, buffer = [], b""
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            buffer += self.port.read(8192)
            while b"\n" in buffer:
                raw, buffer = buffer.split(b"\n", 1)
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
        what = next((line[8:] for line in lines if line.startswith("@screen ")), "")
        head = next((line for line in lines if line.startswith("@snap ")), "")
        match = re.match(r"@snap (\d+) (\d+) mono_rows$", head)
        if not match:
            raise RuntimeError("snap: no @snap line")
        width, height = (int(group) for group in match.groups())
        payload = b"".join(base64.b64decode(line[4:]) for line in lines if line.startswith("@sd "))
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
    """The pixels where two panels differ."""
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
        if kind == "settings":
            return mock.settings_view(self.faces, wifi["network"], wifi["host"], wifi["address"], joined=joined)
        if kind == "confirm":
            return mock.confirm_view(self.faces, wifi["network"], joined=joined,
                                     focus_setup=args["setup"] == "1")
        if kind == "setup":
            return mock.setup_view(self.faces, wifi["setup"], wifi["pop"], failed=args["failed"] == "1",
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
            top, pose, bubble = mock.HELLO_STEPS[int(args["step"])]
            return mock.hello_view(self.faces, m["from"], pose=pose, top=top, words=bubble)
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
        time.sleep(0.7)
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
        self.wait_screen("read", 8 * HELLO_S + 2.0)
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

    def png_panel(self, data):
        """The API's PNG as a Panel (ink where the PNG is dark), each chunk's CRC checked."""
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
        stride = 1 + W // 8
        panel = Panel()
        for y in range(H):
            line = raw[y * stride + 1:(y + 1) * stride]
            for x in range(W):
                panel.px[y][x] = not (line[x // 8] >> (7 - x % 8)) & 1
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

    def run(self):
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

        # The title, Settings, the confirmation (cancelled: a set-up needs the phone)
        u.must("press back")
        self.check("Back: the list at the newest", "list focus=0 ")
        u.must("press ccw")
        self.check("turned up: the title focused", "list focus=title ")
        u.must("press cw")
        self.check("and down: the newest again", "list focus=0 ")
        u.must("press ccw")
        u.must("press click")
        self.check("the title's click: Settings", "settings")
        u.must("press click")
        self.check("Set up again? opens on Cancel", "confirm setup=0")
        u.must("press cw")
        self.check("turned to Set up", "confirm setup=1")
        u.must("press ccw")
        u.must("press click")
        self.check("Cancel: Settings again", "settings")
        u.must("press back")
        self.check("Back: the list at its title", "list focus=title ")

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


def run_setup(unit, seconds):
    """
    A set-up done by a person with the app, followed: the set-up screen compared once with its mock, the Wi-Fi
    service's and the provisioning's log lines printed as they come (with their reasons), until the unit has joined
    after a set-up, or the time is up. Fails when the set-up screen differs from its mock, or no set-up ended joined.
    """
    gate = Gate2(unit)
    unit.note(f"following a set-up for up to {seconds:.0f} s: start it on the unit (Settings, Set up Wi-Fi again)")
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
