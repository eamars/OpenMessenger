# ADR-001: the pager, messages from agents on the mini 12864

Status: **Built** 2026-11-23, all four gates. Approved by the owner with every recommended answer ("Approve as recommended"), after settling Wi-Fi set-up and the message length the same day. Gate 1 (board bring-up) Built 2026-11-23. Gate 2 (the pager without a network) Built 2026-11-23, checked by the owner. Gate 3 (agents post over Wi-Fi) Built 2026-11-23: `gate3` passes, set up and set up again by the owner, the QR code kept. Gate 4 (for the agents) Built 2026-11-23: the skill `page-owner`, proven by a fresh agent paging from another repository. Progress in [progress.md](progress.md).

## What we want

A pager on the owner's desk. AI agents (Claude Code sessions, CI, scripts) post a short message to it; it shows who sent it and what it says, in Chinese or English, and keeps the last messages through a restart. It is built from parts on hand: the OpenTrickler controller board with a Waveshare ESP32-S3-Pico in its Pico socket, and the mini 12864 with its knob, wired as on an OpenTrickler.

## Owner's direction (2026-11-23)

- An ESP32 project, organised like the Open Weapon Mount Computer firmware; agent-driven development follows the ADR routine.
- Must support Chinese.
- Keeps the last X messages through a restart; old messages are pushed out ("pumped out").
- Every new message plays a hello like OpenTrickler's, showing who it is from, for 2 s.
- Then the message fills the screen, with a scroll bar when it is longer than a screen, for about 30 s ("like 30 s?").
- Then the pager falls back to the list of all kept messages. The knob moves through them, and opens and leaves a message's full view.
- The mock-ups are made like OpenTrickler's, reusing its code.
- Wi-Fi is set up with Espressif's provisioning app, as the Open Weapon Mount Computer does (2026-11-23).
- A message's length is limited; 2,000 bytes accepted as proposed (2026-11-23).
- The whole UI stays bright, dark on the lit glass: Claude-chan looks strange the other way (2026-11-23, after trying gate 1's test screen on the unit).
- No dedicated Wi-Fi row: a settings page, opened by a click on the list's "Messages" title (2026-11-23, during gate 3: "Perhaps instead, I want a dedicated settings page"; built as read here and passed by `gate3`).

## What we know

- **The hardware** is in the [technical brief](../../technical_brief.md), with the pin map: the ESP32-S3-Pico has the Pico's footprint but not its GPIO numbers, so every pin of the display and the knob moves (display SCK GPIO1, MOSI 2, CS 41, A0 4, reset 5; knob 40 and 39, click 6, Back 37; LEDs 38). Checked against Waveshare's pinout picture; not yet on a unit.
- **The backlight is a WS2812 chain.** The panel cannot be read with it dark, so the LEDs are part of the first gate, not an extra.
- **The board's motor drivers stay on it.** Their enable lines (GPIO17, GPIO34) are active low; nothing in this product turns a motor, so they are held high from the first line.
- **OpenTrickler drives the same panel and knob** (its `src/display.c`, `src/mini_12864_module.cpp`): the UC1701's start-up sequence, sending only the pages that changed, the knob's quadrature and debounce. Its hello (`src/menu_view_12864.c`) is ten steps of 200 ms: she rises, the bubble comes, she looks left and right, blinks, and sinks. Its figure is `fonts/claude_chan.txt`, copied here.
- **The mock-ups reuse OpenTrickler's `tools/ui_mock/panel.py`**, extended for Unicode, a box for a missing character, and bold by a second strike. `tools/ui_mock/pager_12864.py` draws this ADR's screens: [mockups/pager_12864.png](mockups/pager_12864.png).
- **Chinese:** Fusion Pixel Font (OFL 1.1) has Chinese and Latin in one pixel face. At 12 px it has 38,214 glyphs (19,546 CJK unified ideographs); packed one bit a pixel with an 8-byte index entry each, it is about 860 KB. At 10 px, 25,919 glyphs (10,687 CJK), about 460 KB. Both together fit an app slot of 4 MB with room to spare, so no subsetting and no missing common characters. Measured from the BDF files 2026-11-23.
- **On the sheet, 12 px reads clearly** at four lines a screen, ten Chinese characters a line. 10 px fits twelve a line, but the Chinese is visibly harder to read (the sheet's last row).
- **The build:** ESP-IDF v6.1 (as the Open Weapon Mount Computer) builds this repository's skeleton with no warning, 2026-11-23 (`scripts/idf_env.ps1`, then `idf.py build`).
- **Flash:** 16 MB. The partition table already holds a `messages` partition of 256 KB, two app slots of 4 MB and a core dump.
- **The Open Weapon Mount Computer's provisioning** (`main/services/wifi_provision.c`): the managed component `espressif/network_provisioning` over SoftAP, security 1 with a random numeric PoP, the app's QR code on its screen; ESP-IDF v6.1 turns security 1 off unless `CONFIG_ESP_PROTOCOMM_SUPPORT_SECURITY_VERSION_1=y` (its ADR-003).
- **The app's QR code does not fit this panel comfortably.** Its text, `{"ver":"v1","name":"PROV_4f2a","pop":"12345678","transport":"softap"}`, is about 69 bytes: QR version 4 (33 x 33 modules) at level L. At 2 px a module, with its quiet zone, it is taller than the panel's 64 px; at 1 px a module it fits, about 14 mm across at about 0.43 mm a pixel, which no one has tried to read off this glass. OpenTrickler kept its own code to version 3 for this reason (its skill `embedded-ui-design`).
- **The ESP SoftAP Prov app works without the QR code:** the phone joins the unit's network in its Wi-Fi settings, then the PoP is typed in the app.

## What we propose

### How an agent posts

Over the owner's Wi-Fi, by HTTP and JSON, the way OpenTrickler's API works, so any agent that can run `curl` can page:

```
POST http://om-<id>.local/api/v1/messages
{"from": "Claude", "text": "部署完成了！测试全部通过。"}
→ 201 {"id": 17}
```

- `from`: who is paging, 1 to 32 bytes of UTF-8; shown bold, cut with an ellipsis where it does not fit (the hello's bubble holds about 13 Latin or 8 Chinese characters).
- `text`: 1 to 2,000 bytes of UTF-8: about 660 Chinese characters (3 bytes each, about 17 screens) or 2,000 Latin ones (about 25 screens). A newline is kept; other control characters are dropped. A character the font lacks (an emoji) shows as a box.
- **Why 2,000:** a message is one 4 KB flash sector, so about 4,000 bytes is the hard ceiling; past it a message would span sectors, which is not worth it. Memory and HTTP are no limit at this size. The real limit is reading: a screen holds about 40 Chinese characters. 2,000 leaves room for a full report while a pager stays a pager; the number is one constant, changed in one place.
- **A post over a limit is refused, never cut:** 400 with a sentence saying which limit and by how much, so the agent shortens it and posts again. A cut message would look whole and not be. Every other bad request is answered the same way.
- `GET /api/v1` describes the unit and its paths in JSON, for an agent that finds it cold. `GET /api/v1/messages` lists what is kept, newest first. `GET /api/v1/screen` returns what the screen shows as a PNG: an agent sees its message as the owner does.
- **The unit's name** is `om-<id>.local` by mDNS, `<id>` four hex characters from its MAC, shown on the empty list's screen.
- **No password**, the same trust as the Open Weapon Mount Computer's remote control: anyone on the owner's network can post. (Question 3.)

### Wi-Fi

With the ESP SoftAP Prov app, as the Open Weapon Mount Computer:
- **The same code:** `network_provisioning` over SoftAP, security 1, a random numeric PoP made anew for each set-up, the network stored by the component in NVS. Ported from the Open Weapon Mount Computer's `wifi_provision.c`, with `CONFIG_ESP_PROTOCOMM_SUPPORT_SECURITY_VERSION_1=y`.
- **When it runs:** at start when no network is stored, and when the owner asks for it again. Messages already kept stay shown in the list meanwhile; new ones wait for the network.
- **The set-up screen gives the unit's network name (`PROV_<id>`) and the PoP as text,** and what to do in two short lines: join that network, open the app, type the PoP. This works with the app's "no QR code" path on any phone.
- **The QR code:** drawn at 1 px a module (version 4, 33 x 33, about 14 mm) with a quiet zone of four modules, the steps beside it. Tried in gate 3 and kept: the owner's phone reads it off the unit (2026-11-23). The text is there either way.
- **Setting up again is in Settings:** turned up past the newest message, the list's "Messages" title is focused (in reverse, like any row a click acts on), and a click opens Settings: the network joined, the unit's name and address, and "Set up Wi-Fi again" (a confirmation first, opening on Cancel, since it leaves the network). With no message the title is focused from the start. Settings is where later settings go. The console's `wifi reset` does the same for tests.
- **While it is not on its network** (stored but out of reach), the band's Wi-Fi mark is absent and the empty list says it cannot receive, in place of where to post.
- All of these are on the sheet's fourth and fifth rows.

### What the screen does

As the owner described it, with the details filled in:

1. **A message arrives:** the hello plays at once, over whatever was shown: Claude-chan rises at the bottom right and a bubble names the sender, "has a message!" under the name. Ten steps of 200 ms, 2 s.

**Every screen is bright,** dark on the lit glass, as OpenTrickler shows only its hello: the panel's own inversion (`0xa7`), set once at the start, so the frame and its snaps keep a 1 as ink and the mock-ups are drawn the same way.
2. **Then the message fills the screen:** the sender and its time in the band, the text below in 12 px, a scroll bar when it runs on. The knob scrolls a line a detent. The rule under the band shortens as its 30 s run out, so the owner sees it will go; a turn of the knob starts the 30 s again. A click or Back leaves it at once.
3. **Then the list:** newest first, the focus on the newest, one row each (the sender bold, then the start of the text), a mark before each one unread, "2 new" in the band. A turn moves the focus; a click opens the message full screen (the whole rule: it stays until a click or Back). Turned up past the newest, the title is focused, and a click opens Settings (above).
4. **A message counts as read** once it has been shown full screen, by itself or opened.
5. **Messages that arrive together** each get their hello, one after another; the newest is then shown. The ones between wait in the list, marked unread, so nothing is missed. More than eight waiting hellos are dropped (the messages are still kept and marked), so a runaway script cannot hold the screen.
6. **With nothing kept**, the list says "No messages yet" and where agents post (`om-<id>.local`), its title focused (Settings).

The UI's own words are English, like OpenTrickler's; messages are in whatever language they are written. (Question 1.)

### Keeping the last messages

- The `messages` partition is 64 slots of one 4 KB flash sector, one message each: a header (a marker, a sequence number, the time, a read flag, the lengths, a CRC) and the message.
- At start the unit reads the 64 headers; the newest is the highest sequence number. A new message erases the oldest slot and is written there: when full, **the oldest is pushed out**. So X is 64. (Question 2.)
- A power cut while writing loses only the message being written: its CRC fails and the slot is taken as empty.
- Marking a message read clears a bit of its read flag without an erase (flash bits go from 1 to 0 freely), so reading costs no wear.
- Each sector is erased once every 64 messages: at the flash's 100,000 cycles, about 6 million messages.

### Time

The unit sets its clock by SNTP once it is on Wi-Fi, in New Zealand time. Each message keeps the time it arrived. The band shows "19:42" for today, the weekday within the week, the date before that; a message that came before the clock was set shows no time.

### The code

Laid out like the Open Weapon Mount Computer's `main/` (AGENTS.md):
- `board/`: the UC1701 (ported from OpenTrickler's `display.c`), the knob and Back, the WS2812 chain (ESP-IDF's RMT `led_strip`).
- `services/`: Wi-Fi, the HTTP API, mDNS, SNTP, the message store. None of them draws: a new message is an event the UI takes.
- `ui/`: the UI task (the hello, the message, the list, as one state machine), the font, wrapping and drawing into the frame.
- `tools/`: the console commands for tests.

**Our own drawing, not LVGL.** The screen is one bit and 1 KB; what it shows is text, a scroll bar, a reversed row and a 48 x 48 figure. The wrapping and layout in `pager_12864.py` are ported to C line by line, so the unit draws exactly the mock-up, and a snap is a copy of the frame. LVGL would need its own CJK font conversion and its heap: OpenTrickler's hello ran LVGL's heap out twice. The cost: no widgets, which this screen does not use.

**The font is made at build time** from the BDF files by `scripts/bdf2font.py`: a sorted index of code points and the packed bitmaps, embedded in the image.

### Proving it on a unit

- **The USB console** (the CH343's COM port): `post <from> <text>`, `snap` (the frame as a PNG), `press cw|ccw|click|back [n]`, `state` (what is shown, the messages kept), `wifi` (the network, the address, the set-up's PoP), `wifi reset`, and `clock`.
- **`tools/remote_control/rc_run.py`** drives it and ends with `VERDICT PASS` or `VERDICT FAIL`, as on the other two projects.
- **The snaps are compared with the mock-ups pixel for pixel:** the mock tool draws the expected screen for the same message, and the two must be equal. This is what proves the Chinese, the wrapping and the layout.

### Built in four gates

Each is approved, built and proven before the next starts:

1. **Board bring-up:** motors held off, the backlight on, the UC1701 showing a test screen, the knob and Back reported on the console, `snap` and `press`. Proof: the test screen's snap equals its mock; the owner sees it on the panel and turns the knob.
2. **The pager without a network:** the font, the three screens and their flow, the message store. Messages come in by `post` on the console. Proof: a scenario posts messages and checks every screen against its mock; 70 posts leave the newest 64; a restart keeps them, their order and their read marks; a restart in the middle of a write loses only that message.
3. **Agents post:** provisioning with the ESP SoftAP Prov app and Settings, the HTTP API, mDNS, SNTP. Proof: the owner sets the unit up from the set-up screen's text with the app on a phone; the 1 px QR code tried with the same phone (kept or removed on the result); "Set up Wi-Fi again" from Settings and a restart both handled; a post with `curl` from the PC plays the hello and shows; `GET /api/v1/screen` matches the snap; a text of 2,000 bytes accepted and one of 2,001 refused with its reason, and every other bad request answered 400 with its reason.
4. **For the agents:** how to page the owner written down where agents read it (this repository's AGENTS.md, and a short skill other projects can copy). Proof: an agent in another repository pages the owner from that skill alone.

## Ideas, not part of this ADR unless the owner wants them

- **The knob's LEDs glow while something is unread,** so the pager shows news without a glance at the text.
- **A short flash of the backlight** with each hello, the way a pager buzzes.
- **A Claude Code hook** that pages the owner when a session stops or waits for an answer: the owner hears from agents without watching the terminal.
- **Each sender its own figure** (a small set to choose from in the post): who is paging, seen before the name is read.

## The owner's answers (2026-11-23)

1. The UI's own words are in English, as OpenTrickler's.
2. The last 64 messages are kept.
3. Anyone on the owner's network may post: no token.
4. Wi-Fi is set up with the ESP SoftAP Prov app, as the Open Weapon Mount Computer; a text is at most 2,000 bytes.
5. "Pumped out": the oldest message is dropped when the store is full.
6. The 30 s count from when the message is shown, and a turn of the knob starts them again.
7. Messages in 12 px.

## Not in this ADR

- Updates over Wi-Fi (the partition table leaves room for them).
- Provisioning over Bluetooth (the ESP BLE Prov app): no switching the phone's Wi-Fi, but the Bluetooth stack and a different app from the Open Weapon Mount Computer's.
- Sound: the board has no buzzer.
