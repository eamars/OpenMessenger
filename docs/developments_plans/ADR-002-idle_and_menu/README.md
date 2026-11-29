# ADR-002: the idle clock, and a menu like OpenTrickler's

Status: **Built** 2026-11-29. Approved by the owner the same day, with the direction to build both gates without stopping between them and deliver the whole. Both gates built and proven on the unit (`rc_run.py menu`, `idle` and `gate3` pass). The owner set the unit up again from the new Wi-Fi card, followed by `rc_run.py setup` (PASS, its screen equal to its mock). The owner, after using it: "Thanks is good. And I like it." Nothing left. Progress in [progress.md](progress.md).

## What we want

The pager sits on the owner's desk all day and by them at night. When nobody is using it, it should be a quiet clock that still says whether something is waiting, dimmed by a turn of the knob, and wake at once when the owner presses or an agent pages. And its settings should be a proper menu, the way OpenTrickler's are, instead of ADR-001's one Settings page.

## Owner's direction (2026-11-29)

1. After more than X seconds idle, the pager goes into idle mode.
2. In idle mode:
   1. a press of the knob's button, or a new message, ends it;
   2. turning the knob either way sets the brightness;
   3. it shows the date and time, "like a night alarm": the design is ours to make.
3. A proper menu, like OpenTrickler's: a click on the list's "Messages" title opens it, and the Wi-Fi settings fold into it. The menu's fonts, its titles included, follow OpenTrickler's.

The answers to this ADR's questions, from the mock-ups (2026-11-29):
- **The glass goes negative while idle:** only the digits and words pass light (recommended, chosen).
- **Seven-segment digits,** drawn, filling the panel (recommended, chosen over OpenTrickler's helvB18).
- **X is 1 minute by default, set in the menu** ("Idle after": 30 s, 1 min, 5 min, 15 min, 1 hour, Never) (recommended, chosen).
- **A message at night wakes the pager at full brightness,** as today: the page is meant to be seen (chosen over keeping the clock's dim level until a press).

## What we know

Checked in the code and the two repositories, 2026-11-29:
- **The panel can show either way by one command.** `display_invert()` (`board/display.c`) sends the UC1701's `0xa7` (bright, as the whole UI is today, `APP_DISPLAY_BRIGHT`) or `0xa6` (negative, the glass's own way: a 1 passes light). The frame and its snaps keep a 1 as a set pixel either way, so a mock-up and a snap still compare pixel for pixel.
- **The backlight is the WS2812 chain** (`board_leds_set()`): white is R = G = B, 8 bits each, so 255 steps, coarse at the bottom (1 to 2 is double the light). The knob's two LEDs are on the same chain, a dull white today.
- **Nothing of ours is in NVS yet.** Only the provisioning component's stored network. AGENTS.md's rule applies to the first setting: one struct in its own namespace, with a CRC.
- **The clock** (`services/clock`, SNTP, New Zealand time) is unset until the unit first joins Wi-Fi after a start; the band already shows no time then.
- **OpenTrickler's menu** (its `tools/ui_mock/menu_12864.py` and `parity_12864.py`, the design its firmware draws): helvR08 for all text, helvB08 for titles; a title band, its baseline at 9 and a rule at 11; content from 13; rows of 13 px, four a screen, the focused one in reverse, `>` when a row opens something; "< " before a title when Back leads up; a choice on its own page with the current option checked; read-only cards in dense lines of 11 px with an action at their end; dialogs with two softkeys at the bottom, opening on Cancel. Its Wi-Fi page is such a card: Joined, IP, Name, Signal.
- **The Helvetica files are already here** (`fonts/helvR08.bdf`, `helvB08.bdf`, `helvB18.bdf`, copied from OpenTrickler for comparison in ADR-001), and `scripts/bdf2font.py` reads their Latin-1 BDF as it reads Fusion Pixel's.
- **Helvetica has no Chinese.** A network's name can be Chinese, so a Helvetica page draws a character Helvetica lacks from Fusion Pixel 10 px, as the mock-up does (`menu_12864.with_fallback`): never a box.
- **The firmware's version** is what ESP-IDF puts in the image (`esp_app_get_description()`): with no tag in this repository, the commit (`git describe`), as "5c65b28".

Not known yet, measured in gate 2: whether the lowest step (1 of 255) is readable in a dark room, whether the negative glass's dark pixels let enough light through to bother anyone at night, and whether the knob's ten steps feel even.

## What we propose

The mock-ups: [mockups/clock_12864.png](mockups/clock_12864.png) (`tools/ui_mock/clock_12864.py`) and [mockups/menu_12864.png](mockups/menu_12864.png) (`tools/ui_mock/menu_12864.py`).

### The idle clock

- **When:** after "Idle after" (1 min by default) with no press and no new message, from any screen but the hello and the Wi-Fi set-up (a person is at it with a phone). A dialog left open is cancelled; a message shown by itself has had its 30 s. With "Never", the pager never goes idle.
- **What it shows:** the time large in seven-segment digits, 24 x 45 px each with 5 px bevelled strokes, 24-hour, the hour's leading zero blank, as a bedside clock. Under it, one line in the menu's faces: the date ("Sun 29 Nov") at the left, at the right "2 new" in bold when messages wait unread, and the Wi-Fi mark. When the unit is not on Wi-Fi, "Not on Wi-Fi" takes the date's place: then nothing can arrive, which matters more than the date. Before the clock is set, the digits show "--:--". The minute changes on the minute; nothing blinks.
- **The glass is negative while idle:** the panel's inversion off, so only the digits and the line under them pass light; the rest of the glass is dark. Every other screen stays bright, as ADR-001 decided.
- **The knob sets the brightness:** a detent either way is a step, of ten: the backlight's white at 1, 2, 3, 6, 12, 22, 40, 74, 138 and 255 (each about 1.8 times the last, since the eye sees ratios). For 2 s after a turn the line under the time shows ten cells, those up to the level filled, then the date again. The level is the clock's own and is kept through a restart (stored when the 2 s are over, not each detent); the rest of the UI stays at full white. The knob's LEDs follow the clock's level, so the knob is found in the dark, never brighter than their dull white by day. A turn never wakes the pager.
- **What wakes it:** a click or Back (the first press only wakes; it does nothing else), or a new message. Back wakes it too: in the dark, either button should do. Waking restores the bright glass and the full backlight and shows the list, the newest focused; a new message plays its hello and shows itself as today, at full brightness.
- **To an agent:** `GET /api/v1/screen` returns the clock as the glass shows it (negative), with `X-Screen: clock`; posting works as always and wakes the pager.

### The menu

Drawn in OpenTrickler's faces and grid (above), its parts copied from its mock-ups. The pager's own screens (the hello, the message, the list) stay in Fusion Pixel, since they show what agents write in Chinese and English.

- **Opened** by a click on the list's "Messages" title (focused by turning up past the newest message, or from the start with no message), where ADR-001's Settings opened. Back, or a click on the focused "< Menu" title, goes back to the list.
- **Its rows:**
  - **Wi-Fi** (the network's name as its value) opens the Wi-Fi card: Joined, IP, Name, Signal, and "Set up again" at its end. Not joined, it says why and which network. This is ADR-001's Settings, folded in.
  - **Set up again** asks first, as today, in OpenTrickler's dialog: "Set up again?", what it does in two lines, Cancel and Set up as softkeys, opening on Cancel. The set-up screen itself (its QR code kept) is drawn in the menu's faces.
  - **Idle after** (1 min) opens its choice: 30 s, 1 min, 5 min, 15 min, 1 hour, Never, the current one checked; a click chooses and goes back.
  - **About:** the firmware's version, the unit's id, the messages kept ("12 of 64") and how long it has been up. Small, and it answers "which build is this?" without a cable.
- **Settings are stored** in the UI's own NVS namespace, one struct with a CRC: "Idle after" and the clock's level. A new namespace: nothing stored on a unit today is reset.

### The code

- `ui/font`: the two Helvetica faces made at build time by `scripts/bdf2font.py`, like Fusion Pixel's; a glyph Helvetica lacks is taken from Fusion Pixel 10 px.
- `ui/menu`: the menu's parts (title, rows, choice page, card, dialog) and its pages, ported from `menu_12864.py`, as `views.c` is from `pager_12864.py`. ADR-001's Settings and confirmation views go.
- `ui/clock_face`: the idle clock, ported from `clock_12864.py`.
- `ui/ui`: the idle state and its timer; the menu's states in place of `UI_SETTINGS` and `UI_CONFIRM`; the settings struct in NVS; the inversion and the LEDs on entering and leaving idle.
- `services/wifi`: the signal (`esp_wifi_sta_get_ap_info`) for the card. `services/api`: the screen's PNG negative while idle.
- The console: `idle` (go idle now, for tests) and `idle <s>` ("Idle after", as the menu sets it), `state` with "Idle after" and the level. `rc_run.py`: `menu` and `idle` scenarios; `gate3` walks the menu where it walked Settings; `gate2` and `gate3` set "Idle after" to never while they run, and back.
- AGENTS.md and the skill `embedded-ui-design` say the type rule anew: Fusion Pixel for the pager's screens, OpenTrickler's Helvetica for the menu, the seven-segment digits for the clock.

### Built in two gates

Each approved, built and proven on the unit on its own:

1. **The menu.** Helvetica in the firmware, the menu and its pages (Wi-Fi, Idle after with the settings in NVS, About), the dialog and the set-up screen in the new faces; Settings removed. ("Idle after" moved here from gate 2 while building: it is a menu page, and the clock then only reads it.) Proof: `rc_run.py menu` walks every page and the dialog (to Cancel), each snap equal to its mock pixel for pixel; `gate2` and `gate3` still pass; the owner sets up again once from the new Wi-Fi card, followed by `setup`. A Chinese network name (Helvetica's fallback) is proven by the mock only, unless a network so named is at hand, such as a phone's hotspot.
2. **The idle clock.** The clock, its brightness and its waking. Proof: `rc_run.py idle` with "Idle after" at 30 s: the clock comes after 30 s and not before, its snap equal to its mock (and with "2 new", not on Wi-Fi, a level being set); ten turns up and down give each level on the LEDs (`led`); a turn does not wake it; a click wakes it to the list and opens nothing; Back wakes it; a post wakes it with the hello at full brightness; a restart keeps "Idle after" and the level; "Never" never goes idle in 2 minutes. Then the owner at the unit, in a dark room: the lowest level readable, the dark glass dark enough, the steps even; the levels changed on what they find.

## Ideas, not part of this ADR unless the owner wants them

- **A brightness for the day too,** in the menu, for a bright desk or a dim one.
- **The clock's level by the time of day:** dim from 22:00 to 07:00 by itself, so it need not be turned down each night.
- **The knob's LEDs glow while something is unread** (ADR-001's idea), which would also show it on the clock in the dark without reading.
- **"Mark all read" in the menu,** for the morning after a night of pages.

## Not in this ADR

- Changing the pager's own screens (the hello, the message, the list): they keep Fusion Pixel and their grid.
- Alarms: the clock tells the time; the board has no buzzer.
