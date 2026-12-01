# ADR-004: progress

## Gate 1: Doom runs on the unit (2026-12-01)

**The game data.** The shareware `doom1.wad` v1.9 from Debian's `doom-wad-shareware` package (1.9.fixed-5, deb.debian.org, fetched at the owner's word): 4,196,020 bytes, MD5 `f0cefca49926d00903cf57551d901abe`, which is id's v1.9 shareware IWAD (DoomWiki's table). It lives in `doom/wad/`, kept out of git (`*.wad`). PrBoom's own data, `prboom.wad` (143,312 bytes, PrBoom 2.5.0's, GPL), is built into the firmware.

**What was built:**
- `components/board`: `main/board` moved unchanged, with the panel's stored calibration (`display_settings`); the display's task priority is passed in. Both firmwares hold the motors off by the same `board_hold_motors_off()`.
- The partition table: `wad` (5 MB at 0x900000) and `doomsave` (1.5 MB at 0xE00000) added at its end. Nothing before them moved: the pager's 64 messages were the same before and after its flash.
- `doom/`: its own ESP-IDF project. `components/prboom` is esp32-doom's PrBoom 2.5.0, committed as taken first (2f02712), then changed where marked "Open Messenger (ADR-004)": 256 x 128; the world's proportions on square pixels (`projectiony` = 1.2 times `centerx`, as Doom looked on a 4:3 screen); Quit Game leaves; `PRBOOM.WAD` loaded after the IWAD; a timed demo reports (`@timedemo`) and goes on instead of ending the game; the zone's blocks from PSRAM only, counted by tag.
- `doom/main`: the layer under PrBoom. The IWAD mapped whole once (`esp_partition_mmap`, 5 MB); the frame in internal RAM, each 2 x 2 block averaged through the palette's BT.601 brightness into the driver's framebuffer, presented with Bayer; a console (`key`, `stats`, `snap`, `warp`, `timedemo`, `quit`, `crash`); Doom pinned to core 1, the console and the panel's refresh on core 0.
- Doom's first act makes the pager the next boot again (`esp_ota_set_boot_partition`, written only when it is not already).
- The pager's console: `doom` restarts into the second slot when it holds an app built as `OpenMessengerDoom` (`services/doom_slot`), and refuses with the reason when it does not.
- `scripts\flash_doom.ps1`: builds `doom/`, writes `ota_1` and, with `-Wad`, `wad`, by name from the unit's own partition table (`parttool.py`); the WAD is checked first (an IWAD with E1M1).
- `rc_run.py doom`: the run below. Its console reader now keeps the bytes that arrive in the same read as a reply's `@ok` (Doom's `@doom leave` and a crash's report come milliseconds after their `@ok`, and were dropped).

**Two things the build taught:**
- ESP-IDF 6.1 compiles C as C23, where `true` and `false` are keywords; PrBoom declares its own. PrBoom and our layer build as C17, and our files include PrBoom's headers after ESP-IDF's, through `doom_engine.h`.
- PrBoom's zone is a cache that grows until an allocation fails. On the first run it took the internal RAM too (ESP-IDF serves blocks under 16 KB from it first): **68 bytes** of internal RAM were left at the least. The zone now allocates from PSRAM only (`I_ZoneAlloc`); internal RAM then kept **47.8 KB** at its least. The demos ran about 2% slower (below).

**Measured on the unit** (`rc_run.py doom`, `logs/rc/20261201-132404`, VERDICT PASS):

| What | Measured |
|---|---|
| From `doom` on the pager's console to Doom drawing | 3.5 s |
| Timed demos, uncapped (DEMO1, 2, 3) | 56.9, 56.9, 54.5 frames a second (58.0, 57.6, 55.6 before the zone moved to PSRAM) |
| Each of E1M1 to E1M9, played standing | 34.9 to 35.0 frames a second: Doom's full rate |
| The grey conversion, a frame | 0.79 to 0.81 ms |
| The present to the driver | 0.1 ms, or 1.4 to 1.6 ms when it waits for the refresh |
| The zone held for the game (all but its cache), at its most | 1.13 MB (E1M6); 0.72 to 1.06 MB on entering each level |
| Internal RAM at its least | 47.8 KB |
| PSRAM at its least | 6.9 KB: the zone's cache grows into the rest, and is purged when the game needs it |
| `quit` | back in the pager, its 64 messages as before |
| A forced crash (`crash`) | back in the pager |

So the full game fits, at full speed, with the WAD uncut: the game needs at most 1.13 MB of the 2 MB of PSRAM, and draws at about 55 frames a second when not held to Doom's 35.

**What the snaps show** (`doom.png` in the session): the title, the nine levels and the menu are recognisable at 128 x 64; the world's proportions look right. Doom's status bar is 10 rows of illegible grey, as expected (gate 2's HUD). The pictures sit mostly in the middle greys: the tone is gate 2's, at the glass.

**The pager's own runs** with the board moved and the new partition table: see below. `gate2` was not run: it erases the unit's messages, and the 64 on the unit include the agents' pages to the owner. What the change touched (the knob, the panel, the calibration, the menu, the network, a restart) is covered by `gate1`, `menu`, `idle` and `gate3`; the messages kept across the flash by the `doom` run.

| The pager's run | Session | Verdict |
|---|---|---|
| `gate1` (the test screen, the knob, the flip) | `logs/rc/20261201-132854` | PASS |
| `menu` (every page, Display's calibration kept through a restart) | `logs/rc/20261201-132900` | PASS |
| `idle` (the idle clock, the LEDs, waking) | `logs/rc/20261201-132953` | PASS |
| `gate3` (the API, the menu, the Wi-Fi card, a restart) | `logs/rc/20261201-133235` | PASS |

## Gate 2: playable from the PC (2026-12-01)

**What was built:**
- **The HUD** (`doom/main/doom_hud.c`, a port of `tools/ui_mock/doom_12864.py`; the sheet `mockups/doom_hud_12864.png`, drawn over five frames snapped from the unit, `mockups/doom_frames/`). The bottom 10 rows, where Doom's status bar is 20 of its 128: a black band with the held weapon's ammo, the health and the armour in helvB08 (8-pixel digits), each after an icon (a round, a cross, a shield), in the order Doom's own bar has them, and the key cards held as 5 x 8 cards with their letter cut out. Doom's message in a black band at the top in helvR08, one line or two, cut with "..." past that; a line break of Doom's is a space. Shown during a level while Doom shows its bar. The fonts are the pager's (`scripts/bdf2font.py` at build time), read by `doom_font.c`. The layout was chosen without the owner, as the ADR's build without stops allows; the owner judges it at the glass.
- **PrBoom changed in two more places**, marked: its message, when it is posted and when it ends (`hu_stuff.c`), goes to the HUD; its frame-rate display is off, as PrBoom has it (esp32-doom left it on: a "Frame rate" message every second).
- **The tone:** the palette's brightness now goes through Doom's own gamma table at its step (`usegamma`, F11; PrBoom's default 3), which our palette code first skipped. On the nine levels' frames, the median grey went from about 45 to about 90 of 255 (step 0: half the picture in the bottom eighth on most levels).
- **Keys:** `tools/doom_keys/doom_keys.py`, a tkinter window that sends each key's press and release (`key down|up <code>`), the keyboard's own repeat filtered out, every key let go when the window loses the focus. A plain terminal, roughly: `term` on Doom's console takes characters as short presses (arrows, Enter, Esc, Space, `f` to fire), Ctrl+] back to commands.
- **Saved games:** PrBoom's eight slots (it has eight, not Doom's six) of 192 KB in `doomsave`, by its own `M_WriteFile`, `M_ReadFile` and menu list (`doom_save.c`): the slot erased, the save written, then a header with its CRC-32 last, so a power cut part way leaves an empty slot. `save <slot>` and `load <slot>` on the console call PrBoom's own save and load.
- **A frame and its HUD's values are one frame's**: presented under one lock, which a snap also takes (`@hud` with each snap). The first run compared a HUD drawn for the next frame with the picture of the last.
- `main` is linked whole: the engine calls the layer's functions from its own library, read after `main`'s, and the save's were dropped by the linker.

**Measured on the unit** (`rc_run.py doom`, `logs/rc/20261201-134716`, VERDICT PASS), besides gate 1's, all as before (demos 57.0, 56.8, 54.5 frames a second; every level at 35):
- Every level's HUD against the mock's, drawn from the values the unit reported with the same frame: equal, pixel for pixel; and the band with "game saved.".
- E1M1 walked a second by `key down/up` of the up arrow: 6,731 of the 8,192 pixels changed.
- A shot by Ctrl: the ammo 50 to 49. A shot by a terminal's `f` (`term`): 49 to 48.
- Saved in slot 0 ("game saved."), quit to the pager, back into Doom, E1M5 entered, slot 0 loaded: E1M1 with 48 rounds and 100% health, as saved.

Not run by the script: the owner playing E1M1 to its exit with `doom_keys.py`; that is theirs, at the glass.

## Gate 3: at home on the unit (2026-12-01)

**What was built:**
- **The pager's menu** has a fifth row, Doom, between Display and About, mock-up first (`tools/ui_mock/menu_12864.py`, the sheet in ADR-002's `mockups/menu_12864.png`): the menu scrolls past four rows as the menu system already did. A click asks first, "Play Doom?", "The pager is offline / until Doom quits", opening on Cancel; Play restarts into Doom. On a unit whose second slot holds no Doom the row says "not installed" and a click opens Doom's card: "Installed: no", "flash_doom.ps1 writes it". The pager's `@screen` for the menu now says its first row and whether Doom is there (`menu focus= first= idle= doom= joined=`), and `doom` and `nodoom` for the two new pages.
- **The knob and Back in Doom** (`doom_port.c`, read at each tic): in Doom's menu a turn moves, a click chooses, and answers yes to a question (Quit Game's); Back is Esc. In the game a turn turns the player, a click fires, Back opens the menu. A detent is a press held a moment (40 ms in the menu, 90 ms a turn, 120 ms a shot), so it spans a tic. Doom's console takes `press` as the pager's does.

**Measured on the unit:**
- `rc_run.py menu` (`logs/rc/20261201-135825`), VERDICT PASS: every page against its mock, now with the fifth row: About at the end with the list scrolled (`first=1`), the Doom row, "Play Doom?" on Cancel and turned to Play, Cancel back to the menu on Doom; Idle after and Display kept through a restart and set back.
- `rc_run.py doom` (`logs/rc/20261201-140514`), VERDICT PASS: gates 1 and 2 as before (demos 57.0, 56.6, 54.4 frames a second), then out of Doom by the knob alone (Back, a turn up to Quit Game, a click, a click for yes: the pager back), and into Doom from the pager's menu by the knob alone (the row, the dialog, Play: drawing 3.8 s after the click); then a crash, back to the pager.
- A unit without Doom (`ota_1` erased by `parttool.py`; `logs/rc/20261201-141057-nodoom`), PASS: the console's `doom` refused ("no Doom in the second slot: scripts\flash_doom.ps1 writes it") and the pager kept answering; the row "not installed" and the card, each against its mock. Doom was written back after (`flash_doom.ps1`).

## After the owner played: Doom's menus as text (2026-12-01)

The owner, having played: "ADR-004 works pretty good, except for the in game menu... replace the in game menu with something that is more readable". Doom's menu words are pictures in the WAD, a blur at half size.

**What was built:**
- **The menus as text** (`doom/main/doom_menu.c`, a port of `doom_12864.py`'s `menu()` and `question()`; the sheet `mockups/doom_hud_12864.png`): PrBoom's `M_Drawer` gives the port the menu's title and rows, or the question waiting for a key, each frame (`I_MenuTitle`, `I_MenuRow`, `I_MenuQuestion`), and skips its own drawing of them. They are drawn in the HUD's faces in the pager's menu grid (a title, a rule, rows of 13, four a screen, a scroll bar), the glass on black over the whole screen, the focused row in reverse; Load Game's empty slots dim. A question's lines are Doom's joined and wrapped, centred. The main menu, the episode, the skill, Options and Load and Save Game are text; the help pages and PrBoom's setup screens keep Doom's drawing, and are no longer reachable from the menu.
- **The menus trimmed** to what the unit plays: no Read This! in the main menu; Options keeps End Game and Messages (General, Setup, Screen Size, Mouse and Sound gone).
- **A save by the knob:** an empty slot is named after the map (`E1M3`), so a click on Save Game, a click on a slot and a click save.
- `snap` on Doom's console says what the frame showed of the menu (`@menu`, `@menurow`); `rc_run.py doom` compares each menu with the mock, and walks the menus by the knob: Options, a new game's episode and skill (not started), a save to the last slot by three clicks, Load Game listing it.

**Measured on the unit:** `rc_run.py doom` (`logs/rc/20261201-215957`), VERDICT PASS: every menu and question equal to its mock (the main menu, Options, the episode, the skill, Save Game with the slot being named, Load Game, Quit Game's question); a save by the knob in slot 7 named `E1M1`, listed by Load Game; the rest as before (demos 56.9, 56.4, 54.3 frames a second; drawing 3.5 s after `doom`). Two runs before it failed on the run's own mistakes, not the firmware's: `rc_run.py` dropped the `@menu` lines (not among its reply tags), and turned to the last slot by its label, which every empty slot shares.

**Smaller faces, looked at and declined (2026-12-01):** the owner asked for each of Doom's faces a size smaller, the bars and the questions taking too much room. A mock-up sheet compared the HUD, the messages, the menus and a question in Adobe Helvetica 8 px (75 dpi) and X.Org's misc-fixed 5x8, 5x7 and 4x6, the layout shrinking with each (X.Org's 75-dpi Helvetica 10 px has the same 8 px capitals as now). The owner kept the current faces ("too bad... just keep the current font").

## Left

The owner, at the unit: E1M1 played from the PC with `tools/doom_keys/doom_keys.py` to its exit, and what only the glass shows judged: the tone (Doom's gamma step 3 and the driver's curve), the HUD, the world's proportions, how much the glass smears at 35 frames a second, and the menus as text. That closes the ADR, or names what to change.
