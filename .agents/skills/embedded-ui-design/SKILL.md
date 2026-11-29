---
name: embedded-ui-design
description: Design rules for the pager's screen, the mini 12864 (128 x 64 pixels, one bit, a passive LCD) driven by a rotary knob with a click and a Back button, showing messages in Chinese and English. Taken from the OpenTrickler firmware's skill of the same name (same panel, same knob) and adapted to a pager. Use before proposing, building or reviewing any screen, wording, font, spacing or animation on the unit. Mock-ups come first, with tools/ui_mock.
---

# Embedded UI design (128 x 64, one bit, knob and Back)

**The device:**
- **The panel:** the mini 12864, 128 x 64 pixels, one bit, a UC1701, a passive (STN) LCD lit by WS2812 LEDs. The glass is negative: a lit pixel shows light on a dark ground. **The pager shows its whole UI bright,** dark on the lit glass, by the panel's own inversion (the owner, 2026-11-23: Claude-chan looks strange the other way). Screens are drawn as ink; the mock sheets and snaps show them bright. A reversed row is a dark bar with light text.
- **How it is read:** at a desk, from about 50 cm, often by someone who glances over from other work.
- **Input:** the knob turns (next, previous), its click, and the 12864's reset button as Back. No long press, no double click, and no hint on screen teaching the controls: nothing hidden.

## Rules

1. **Three kinds of screen, each with its type (ADR-002).** The pager's own screens (the hello, the message, the list) show what agents write, in Fusion Pixel below. The menu's pages follow OpenTrickler's: helvR08 for text, helvB08 for titles, its grid (a title band with its baseline at 9 and a rule at 11, content from 13, rows of 13 px, dense cards of 11 px lines, softkeys on the bottom row), drawn by `tools/ui_mock/menu_12864.py`; a character Helvetica lacks (a Chinese network's name) is taken from Fusion Pixel 10 px. The idle clock is seven-segment digits drawn by `clock_12864.py`, the line under them in the menu's faces, on the negative glass. **The pager's screens: one family, Fusion Pixel, in two sizes.** It has Chinese and Latin in one face, so a line that mixes them sits on one baseline.
   - 12 px for what a message says, and the rows of the list.
   - 10 px for the title band and small words.
   - Bold is a second strike a pixel to the right (the family has no bold): for the sender's name only.
   - Check a glyph before relying on it: `venv\Scripts\python tools\ui_mock\panel.py glyphs <font> <characters>`.
2. **The pager's grid.**
   - The title band: its baseline at 8, a rule at 11. Content from 12.
   - Lines and rows of 13 px, four a screen, the text 1 px clear of the line above.
   - No text nearer than 1 px to a rule or another text, and 1 to 3 px from the panel's sides.
3. **Every text has a width.** A name and a preview share a row: the name is cut first (at 44 px), the preview fills the rest, each ending in an ellipsis where it was cut. Never let two texts overlap.
4. **Wrapping.** Latin breaks at spaces, a word longer than a line at a character. Chinese breaks at any character. Closing punctuation (，。！？ and the like) never starts a line: it takes the character before it along. A newline in a message is kept.
5. **A scroll bar on everything that runs on.** At the right edge: a 1 px track and a 3 px thumb, as long as the share shown. Content keeps 2 px from it, and a screen never shows half a line.
6. **Make the state visible.** A screen that will change by itself says so: the rule under the band shortens as the message's time runs out, and a message opened from the list has the whole rule (it stays until Back).
7. **A row in reverse means a click does something.** The focused row of the list is lit with its text dark. The list's title is a row too: turned up past the newest message it is focused, and a click opens the menu (the owner, 2026-11-23 and 2026-11-29: settings from the title, not a row of their own at the end of the list). With no message, the title is focused from the start. On the menu's pages a turn up past the first row focuses the "<" title; a click on it, or Back, goes up a level.
8. **Characters the font lacks** (emoji, rare characters) are drawn as a box the size of a digit, never dropped: the reader sees that something was there.
9. **Words.** Short, in the one language the UI uses (ADR-001 decides which). What the unit does is a state; what the person does is an imperative.
10. **Animation only where it means something, and slow.** A passive LCD smears fast motion: a few frames a second, about 200 ms a step, as OpenTrickler's hello.
11. **Mock first.** A new or changed screen is drawn in `tools/ui_mock/pager_12864.py` and seen on the sheet before it is built; the firmware draws it from the same fonts and the same grid.
