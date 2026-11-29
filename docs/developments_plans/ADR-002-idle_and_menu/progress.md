# ADR-002 progress

## 2026-11-29

- Proposal written from the owner's request, with the mock-ups `tools/ui_mock/clock_12864.py` and `tools/ui_mock/menu_12864.py`. Four questions answered by the owner from them: the glass negative while idle, seven-segment digits, "Idle after" 1 min by default and set in the menu, a message at night shown at full brightness. Waiting for approval.
- Approved by the owner: "Do not stop between gates for my approval. Please deliver one piece at the end of the ADR." The unit on the bench (COM14 and COM15) for the session.

### Gate 1, the menu

Built:
- `ui/font`: helvR08 and helvB08 made at build time by `scripts/bdf2font.py`, as Fusion Pixel's; a font may name a fallback, and the two Helvetica faces take a character they lack from Fusion Pixel 10 px (`menu_12864.with_fallback`).
- `ui/menu`: the menu's parts and pages ported from `tools/ui_mock/menu_12864.py`, which was made into one function a page so `rc_run.py` draws the mock of what the unit says it shows. `ui/views`: ADR-001's Settings, confirmation and set-up views removed (and from `pager_12864.py`).
- `ui/ui_settings`: "Idle after" and the clock's level, one struct with a CRC in the NVS namespace `ui` (new: nothing stored before is reset). `services/wifi`: `wifi_signal()`.
- `ui/ui`: the menu's states (the menu, Idle after's page, the Wi-Fi card, the confirmation, the set-up, About) in place of Settings; on each page a turn up past the first row focuses its "<" title.
- `rc_run.py menu`; `gate3` walks the menu. `what` widened to 96 bytes (About's says the version and the time up).
- Built with no warning; the image 2.92 MB, 73% of its slot.

Measured, `rc_run.py --port COM15 menu`: **VERDICT PASS** (session 20261129-130557), at the first run: 32 screens, each equal to its mock pixel for pixel: the menu at each row and its title, the Wi-Fi card at its top, its button and its title, the confirmation on Cancel and on Set up and Back from it, Idle after's page at its start, its end (Never, the list turned) and its title, 5 min chosen, About and its title; after a restart Idle after still 5 min, then set back to 1 min.

### Gate 2, the idle clock

Built:
- `ui/clock_face`: the clock ported from `tools/ui_mock/clock_12864.py`.
- `ui/frame`: the glass kept with the frame (`frame_set_glass()`: the panel's inversion and the flag together), so a copy says how it is shown. `services/api`: the screen's PNG negative while idle (a 1 white), positive otherwise.
- `ui/ui`: the idle state: entered after "Idle after" untouched (a press or a new message touches it), not over a hello, a message shown by itself, the set-up or the test screen; the glass negative, the backlight at the clock's level, the knob's LEDs with it (never above their 15 by day); a turn a level of ten (1, 2, 3, 6, 12, 22, 40, 74, 138, 255), shown for 2 s and then stored; a click or Back wakes to the list (it does nothing else); a new message wakes to its hello; the set-up starting wakes to the set-up screen. Drawn again each second.
- The console: `idle`, `idle <s>`, `state` with `idle_after` and `level`. `rc_run.py idle`; `gate2` and `gate3` set "Idle after" to never while they run.

Measured, `rc_run.py --port COM15 idle`: **VERDICT PASS** (session 20261129-131146):
- With "Idle after" 30 s the clock came 30.0 s after the last press; its snap equal to its mock, and the API's PNG (negative, `X-Screen: clock ...`) equal to the same mock.
- Turned down to level 1 and up through every level to 10: the backlight and the knob's LEDs right at each (`leds`), the bar at 1 and at 10 equal to its mock; a turn past the top changed nothing; the date back after 2 s; no turn woke it.
- A click woke it to the list at the newest (the day's LEDs again), Back the same.
- Level 4 set, a restart: level 4 and "Idle after" 30 s kept.
- A post woke it: the hello at full brightness, equal to its mock; the message shown by itself for 29.9 s, then the clock again at once (more than 30 s untouched).
- "Never": no clock in 65 s.
- Both settings set back (1 min, level 5).

`rc_run.py --port COM15 gate3` on the same build: **VERDICT PASS** (session 20261129-131430), the menu walk in place of Settings.

Not run: `gate2`. It erases the messages, and the unit holds the owner's own (six from 小满); its scenario changed only by setting "Idle after" to never while it runs. The runs above added four test messages to the unit's list (ids 7 to 10).

The owner's set-up again from the new Wi-Fi card (Menu, Wi-Fi, Set up again, Set up), followed by `rc_run.py --port COM15 setup 540`: **VERDICT PASS** (session 20261129-131913). The set-up screen in the menu's faces, with its QR code, equal to its mock; by the unit's clock the set-up started at 542.1 s, the app's secure session at 565.2 s, CMCC sent at 582.5 s, the SoftAP moved from channel 1 to 11, joined at 587.1 s: 45 s, first attempt.

The owner on the whole, after using it: "Thanks is good. And I like it." Taken as their word on the clock too; the levels stay as built.

**ADR-002: Built 2026-11-29.**
