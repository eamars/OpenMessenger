# ADR-001 progress

## 2026-11-23

- Proposal written, settled with the owner (Wi-Fi set-up, message length) and approved with every recommended answer.

### Gate 1, board bring-up

Built on the unit on COM14 (the ESP32-S3's own USB) and COM15 (the CH343, the console):
- `board/`: the motor drivers' enable lines held high from app_main's first line; the WS2812 chain (backlight white, the knob's LEDs dull white, OpenTrickler's defaults); the UC1701 ported from OpenTrickler's `display.c`; the knob, its click and Back from its `mini_12864_module.cpp`.
- `ui/`: the frame (pages sent only when they changed), Claude-chan read from the embedded `fonts/claude_chan.txt`, the UI task and the test screen.
- `tools/console.c`: `state`, `press`, `snap`, `flip`, `led`, `restart`, `help`; `tools/remote_control/rc_run.py` (`send`, `snap`, `gate1`, `watch`); `tools/ui_mock/test_12864.py`, the test screen's mock.
- Image 291 KB, no warning from our code.

Found on the way:
- A page of 128 bytes in one SPI transfer was refused (without DMA a transfer is at most 64 bytes) and the unit restarted at the panel's set-up; a page now goes in pieces under one chip select.
- The snap's last line encoded past the frame (1,056 bytes for 1,024); fixed.

Measured:
- Boot: PSRAM 2 MB, quad, its memory test passes; the console on GPIO43 and 44, the CH343's port. The chip's own USB shows as COM14 (303A:1001): both reach the USB-C through the hub.
- `rc_run.py --port COM15 gate1`: **VERDICT PASS** (session 20261123-200147). Six presses of every kind, each `state` as pressed and each snap equal to the mock pixel for pixel; flip asked and undone; no event dropped.

The owner's check at the unit (2026-11-23): the backlight lit, the picture upright and readable, the knob's direction right (`state`: turns=5 after five detents clockwise). The click and Back were not counted (`clicks=0 backs=0`); at rest all four inputs read high (`pins`: pulled up, none stuck). Whether they were pressed is not known yet.

The owner then asked for the whole UI bright (Claude-chan looks strange on the negative glass): the panel's inversion set at the start (`APP_DISPLAY_BRIGHT`), the mock sheets and the snaps drawn bright, the hello's own inversion dropped. `gate1` passes again (session 20261123-200559).

The owner then clicked twice and pressed Back once: `state` read clicks=2 backs=1, nothing dropped (session 20261123-200907). The first check's zeros were presses not yet made.

**Gate 1: Built 2026-11-23.** Next: gate 2 (the pager without a network), on the owner's approval.

### Gate 2, the pager without a network

Built 2026-11-23 on the same unit:
- `scripts/bdf2font.py`: the two Fusion Pixel BDF files made into font blobs at build time and embedded (12 px 1,187,689 bytes, 38,214 glyphs; 10 px 680,401 bytes, 25,919 glyphs). The image is 2.18 MB, 48% of its 4 MB slot free.
- `ui/`: `font` (the blobs, a glyph by binary search), `text` (drawing, bold by a second strike, wrapping and clipping ported line for line from the mock), `views` (the band, the message, the list, the empty list, the hello and its bubble, in doubles and Python's half-to-even rounding so the pixels match), `ui` (the flow: the hello's ten steps of 200 ms, at most 8 waiting; the message for 30 s with its rule, a turn scrolling a line and starting the 30 s again; the list; gate 1's test screen behind `test 1`).
- `services/message_store`: 64 slots of one 4 KB sector each, a record with a CRC, the oldest's slot taken when full, the read mark cleared without an erase. `common/utf8`: UTF-8 for both the store and the UI.
- The console: `post`, `messages [clear]`, `torn`, `test`; `snap` and `state` say what the screen shows (`@screen`). `rc_run.py gate2`; the mock drawn for what the unit says it shows (`pager_12864.py`: `joined`, `wifi_row`, `HELLO_STEPS`).

Measured, `rc_run.py --port COM15 gate2`: **VERDICT PASS** (session 20261123-202447):
- 16 screens, each equal to its mock pixel for pixel: the empty list, the hello at two steps, an English and a Chinese message, a long mixed one turned down and up, the list turned and a message opened and closed from it, the list after the 30 s, a text of 2,000 bytes (`中` x 666 and `ab`) turned to its end, the list after a restart, a message after a torn write.
- Three posted at once: each its hello, the newest shown, the other two left unread.
- A text of 2,001 bytes refused ("2001 bytes, 1 over the limit of 2000"); a name of 33 bytes refused.
- A restart: the messages, their order and their read marks unchanged.
- 70 more posted: the newest 64 kept, ids consecutive.
- A record written half way, then a restart: only it and the oldest message (whose slot it took) gone; the next id follows on.
- The hello began within 344 ms of the post's reply (measured by the console's polling, so an upper bound).
- The first run failed only its own timing: it snapped in the same instant the post returned, before the UI had taken the message; it now waits for the hello, up to 0.5 s.

The owner tried it on the unit with three messages on it: "Looks good".

**Gate 2: Built 2026-11-23.** Next: gate 3 (agents post over Wi-Fi), on the owner's approval.

### Gate 3, agents post over Wi-Fi

Built 2026-11-23 on the same unit:
- `services/wifi`: the ESP SoftAP Prov set-up and the station, after the Open Weapon Mount Computer's, without its expiry and switch; joined again 3 s after a loss; `om-<id>.local` by mDNS. `wifi_init()` (names, status) before the UI, `wifi_start()` (the radio) after it.
- `services/api`: `GET /api/v1` (what the unit is, how to post, a `curl` example), `POST` and `GET /api/v1/messages`, `GET /api/v1/screen` (a PNG, bright, made with a stored deflate block; header `X-Screen`). Its server is shared with the set-up's endpoints.
- `services/clock`: SNTP from `pool.ntp.org`, New Zealand time; the band shows `19:42` today, the weekday this week, the date before.
- The UI: the band's Wi-Fi mark, the message's time, the set-up screen shown by itself while the unit waits for the app, the list's title focused above the newest (a click opens Settings), Settings, the confirmation.
- The console: `wifi`, `wifi reset`, `clock`; `@msg` and `@wifi` as JSON lines written whole. `rc_run.py gate3`.
- The image is 2.9 MB, 72% of its slot. `sdkconfig`: 471 settings added with the network's components, none changed.

Found on the way, each fixed and measured again:
- The UI read Wi-Fi's status before its lock existed: the unit asserted at start. Split into `wifi_init()` and `wifi_start()`.
- The set-up's SoftAP started a second HTTP server on port 80, which the API held: the set-up failed and the unit restarted. The set-up now puts its endpoints on the API's server (`network_prov_scheme_softap_set_httpd_handle`).
- SNTP started before the unit had an address never set the clock in two minutes, though NTP answered this PC on the same network. It now starts on each new address: set within about 12 s of a start.
- A console reply written in pieces had a Wi-Fi log line land inside it, and the Wi-Fi library writes its own log lines in two pieces, so a reply could follow `I (3887) wifi:` on one line. Each reply line is now written by one call, and `rc_run.py` reads a reply from its tag wherever it is on the line.

The owner set the unit up with the app's text path (no QR code), on the network CMCC.

The owner's direction during the gate: no Wi-Fi row; Settings from the list's title. Mocked, built, and in `gate3`.

Measured:
- `rc_run.py --port COM15 gate3`: **VERDICT PASS** (session 20261123-210043): `om-231c.local` resolves on this PC; the index; a post's hello and message with its time (`21:00`), each equal to its mock; the API's PNG equal to the mock of what its `X-Screen` says; the messages listed with their time; 2,001 bytes, not JSON, a missing text, an empty name and a 17,000-byte body refused with their reasons, 2,000 bytes accepted; the title, Settings, the confirmation and Cancel, each equal to its mock; a restart joined again in about 5 s and a post after it shown.
- `rc_run.py --port COM15 gate2` on the same build: **VERDICT PASS** (session 20261123-205826).

Left: "Set up Wi-Fi again" by the owner at the unit (it forgets the network; set up again with the app); the QR code's trial, or its removal from the ADR.

The QR code's trial (the owner, 2026-11-23: "Try the QR code"): the set-up screen draws the app's QR code at the left at one pixel a module (version 4, 33 x 33, about 14 mm), a quiet zone of four modules of lit glass, the steps beside it in the small face (`espressif/qrcode`, Nayuki's qrcodegen, and its Python twin in the mock). The owner's phone read it and the unit was set up: "Scanned, and it works", but the first connection failed and the second succeeded. Nothing was recording then.

Followed with `rc_run.py --port COM15 setup 600` (session 20261123-211059), the owner doing "Set up Wi-Fi again" from Settings and scanning the code: **VERDICT PASS**, the set-up screen with its QR code equal to its mock, set up on the first attempt this time. Its course, by the unit's clock:
- 30.7 s: the set-up starts (SoftAP on channel 1);
- 44.2 s: the phone joins PROV_231c;
- 49.9 s: the app's secure session;
- 61.1 s: the app sends CMCC;
- 65.6 s: the radio moves the SoftAP from channel 1 to CMCC's channel 11 to join it ("ap channel adjust o:1 n:11"): the phone, on the SoftAP, is moved with it;
- 66.8 s: joined CMCC; the set-up ends.

Not established: what failed the first time. The channel move while the app waits for the unit's answer is a known way for the app to lose the unit and report a failure that is not one; this run shows the move but no failure. The unit now logs a set-up's failed joins with their reasons, so a failure followed by `setup` says whose it was.

The owner: the app went "straight through" this time, no error. The first attempt's failure stays not reproduced; the next one is caught by `setup` with its reason.

**Gate 3: Built 2026-11-23.** The QR code is kept (the owner's phone reads it). Next: gate 4 (for the agents), on the owner's approval.

### Gate 4, for the agents

Built 2026-11-23:
- The skill `page-owner` (`.agents/skills/page-owner/SKILL.md`), self-contained for any project: when to page (done, blocked, broken; never progress, never in a loop), what a page says on this screen, the request in PowerShell, curl and Python, what to do when it is refused or not answered. AGENTS.md's "Paging the owner" points this repository's agents to it.
- Each example posted to the unit with Chinese in it: PowerShell 7, Windows PowerShell 5.1 (direct and `-EncodedCommand`, and a script file with a BOM), curl from Git Bash, Python. Windows PowerShell 5.1 garbled the Chinese from a script file without a BOM (it reads it in the ANSI code page): the skill says so. A refusal's reason read with `$_.ErrorDetails.Message` in both PowerShells. An absent unit (`om-0000.local`) fails in under 5 s (curl exit 6).

The proof: a fresh agent working in the OpenTrickler repository, given only the skill's file, did a read-only job there (its ADR index) and paged the owner with the result: `201 {"id":1}` at the first attempt, `from` "Claude", text "OpenTrickler: ADR index lists 15 ADRs (015 archived). Open: only ADR-009, controller and tuning. No action needed." On the unit: the message kept as sent, at 21:15; its screen and the list equal to their mocks (session 20261123-211614-gate4). It touched no file.

What the agent found unclear, each answered in the skill: how a page wraps (by itself; about 60 Latin characters a screen, measured on its page, where the skill had guessed 80), which language (the one in use with the owner), what other replies mean (not taken: say so, no loop), how to see a refusal's reason in PowerShell (`try`/`catch`, both versions).

**Gate 4: Built 2026-11-23. ADR-001: Built.**
