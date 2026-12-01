# ADR-004: DOOM on the mini 12864, beside the pager

Status: **Decided**, 2026-12-01. Drafted at the owner's word, after a check that a full port fits this unit, and their answer on where Doom lives; approved by the owner the same day as drafted ("Approve"), with the unit on the bench and the word to fetch the shareware WAD. Built through all three gates without stopping, delivered at the end. **Open**, 2026-12-01: gates 1, 2 and 3 built and proven on the unit by `rc_run.py doom` and `menu` ([progress.md](progress.md)): the full shareware game at Doom's 35 frames a second, beside the pager. **Built**, 2026-12-01, on the owner's word after playing it ("works pretty good"; the menus redrawn as text at their word, then "looks good"). Nothing left. ADR-003, which this ADR builds on, was merged into master (now `main`) while Open and closed Built the same day.

## What we want

DOOM on the Open Messenger: the real game, with its levels, monsters and menus, shown in grey on the mini 12864 and played from the PC's keyboard over the serial port. It is a second firmware built on the pager's stack (the board, the grey driver, the console), and it lives beside the pager on the same unit. The pager stays what the unit is for. Doom is a click away, and the unit always comes back to the pager.

## Owner's direction (2026-12-01)

1. A new target built on the Open Messenger's stack, above all the mini 12864: a port of Doom, with [esp32-doom](https://github.com/espressif/esp32-doom) as the reference.
2. A full port if it is feasible: check first. Trimming is acceptable, including downscaling the game data (the WAD) and other resources.
3. The controls mapped to the serial port. No sound.
4. The panel's colour depth is 8-bit grey: the game's full-colour assets are not needed.
5. **Where it lives** (the owner's answer, 2026-12-01): beside the pager, in the unit's unused second app slot, started from the menu; quitting, a crash or a power cut all come back to the pager. Chosen over a firmware flashed in place of the pager (room for the whole Ultimate Doom, but no pager while it is on the unit) and over Doom inside the pager (pages while playing, but Doom sharing RAM with Wi-Fi and LVGL, and the pager outgrowing its slot).

## What we know

**The check that a full port fits (2026-12-01).** It is drawn from the sources, the repository and the build; nothing has run on the unit yet:
- **Memory is not the risk.** esp32-doom is PrBoom 2.5.0 (its `config.h`). GBADoom, PrBoom on the Game Boy Advance, runs the shareware, registered and Ultimate Doom and Doom II, "renderer intact" (its README), in that console's 256 KB + 32 KB of RAM. This unit has 2 MB of PSRAM, 512 KB of SRAM and two cores at 240 MHz.
- **The game data costs no RAM.** esp32-doom keeps the WAD in a flash partition and reads it through the cache's map (`esp_partition_mmap` in its `I_Mmap`), so the engine uses each lump where it lies and never copies it. The original ESP32's window is small, so it maps lump by lump, with up to 128 maps. The ESP32-S3's data window is 32 MB (`0x3C000000` to `0x3E000000`, ESP-IDF's `soc` headers for the S3), so the whole WAD can be mapped once, beside the 2 MB of PSRAM and the app.
- **The flash has room for the shareware game, uncut.** The partition table uses 9 MB of the 16. The pager's app is 3.4 MB (`build/OpenMessenger.bin`, 2026-12-01) in its 4 MB slot. The second 4 MB slot (`ota_1`) is unused: nothing updates the code over the air. The last 7 MB are free. The shareware `doom1.wad` (Knee-Deep in the Dead, E1M1 to E1M9, with three demos) is 4.2 MB. The registered `DOOM.WAD` is 11.2 MB and Ultimate Doom 12.4 MB: neither fits beside the pager. esp32-doom's app fitted a 928 KB partition, so Doom's firmware fits the second slot with room to spare.
- **Grey needs no conversion of the game data.** Doom's pictures are already a byte a pixel, each byte an index into a palette of 256 colours. The colour lives only in the palettes (PLAYPAL, 14 of them, 10 KB) and the light tables (COLORMAP, 8.5 KB). A grey copy of the pictures would be the same size, so it saves nothing. Each frame is turned grey at the end instead, through a table of each palette colour's brightness. The red of damage and the gold of a pick-up come through as flashes of brightness, for free.
- **esp32-doom is a starting point, not a port to take as it is.** It is a 2017 proof of concept, "entirely unsupported" (its readme), for the original ESP32 with 4 MB of PSRAM, on ESP-IDF's old make system and APIs. Most of its menus crash, because PrBoom's own data file (`prboom.wad`) is missing; it saves no games; it draws 320 x 240 in colour for an SPI LCD. What we take: PrBoom 2.5.0 as it carries it (GPLv2 or later), and the mapped WAD. Its ESP32 layer (Apache 2.0) is rewritten for ESP-IDF 6.1, the S3 and our driver. Both licences can be combined into this GPLv3 repository. retro-go's PrBoom (maintained, on ESP-IDF 5, its menus working) is read for fixes but not copied: that repository's licence is GPLv2, and whether "or later" covers its changes is not clear.
- **PrBoom draws at a size set at build time** (`SCREENWIDTH`, `SCREENHEIGHT`, up to its maximum). Menus, the status bar and full-screen pictures are 320 x 200 pictures, scaled to the screen (`v_video.c`). Its projection assumes the frame fills a 4:3 screen (`projectiony` in `r_main.c`).
- **The panel already shows a 3D view in grey.** ADR-003's ray caster runs live at 60 frames a second through the driver. The owner judged it at the glass: its darks were "better now" with gamma 1.6. A camera pan with Bayer dither "looks pretty good". A present costs 2.1 ms with Bayer, a refresh 30 to 40 us of CPU (`components/mini12864/README.md`).
- **A second firmware on this board must hold the motors off from its first line**, and leave GPIO10 alone, as the pager does (`board_hold_motors_off()`). The board's bring-up is in `main/board`: its pins (`board_cfg.h`), the LEDs, the knob and Back. It depends on nothing of the pager's except the display's task settings (`app/app_cfg.h`).
- **The console** is the CH343's UART at 115200 baud, read a byte at a time by our own reader (`main/tools/console.c`). The CH343 is its own chip on the USB hub, so the port stays open across a restart of the ESP32-S3: `rc_run.py` can follow the unit from the pager into Doom and back.
- **Agents already handle a pager that does not answer.** With no answer in 5 s, the agent says the page did not go through, and carries on (`page-owner`). While Doom runs, that is what agents meet.
- **The menu** has four rows (Wi-Fi, Idle after, Display, About), one screen; a fifth makes it scroll, as the menu system already does past four rows.
- **The knob's rules** (`embedded-ui-design`): turn, click and Back; no long press, no double click.

**Not known until Doom runs on the unit** (gate 1 measures them):
- the frame rate at 256 x 128, by Doom's own benchmark (`-timedemo` on the WAD's three demos);
- the most memory any of the nine levels needs (the heap's least free, each level entered);
- whether PrBoom's menus, status bar and title pictures draw right when scaled down to 256 x 128;
- how Doom's dark palette reads in 8 levels, and how much the glass smears it at 35 frames a second: the owner, at the glass.

## What we propose

### The game

PrBoom 2.5.0 from esp32-doom, with the shareware `doom1.wad` uncut: no trimming is needed. PrBoom's own data (`prboom.wad`, GPL, part of PrBoom) is built into the app, so its menus work. No sound and no music: the sound calls do nothing, and the WAD's sounds stay unread.

The WAD is id Software's, not GPL, so it is not in this repository. The owner gives the file. The flash script takes its path and checks, before writing, that it is an IWAD with E1M1.

### Where it lives

One change to the partition table, at its end, so nothing moves: the pager's messages, settings and Wi-Fi survive its next flash.

```
0x000000  bootloader, partition table, nvs, phy, otadata, coredump   as now
0x040000  messages    256 KB                                         as now
0x100000  ota_0       4 MB     the pager                             as now
0x500000  ota_1       4 MB     Doom                                  unused now
0x900000  wad         5 MB     doom1.wad (4.2 MB)                    new
0xE00000  doomsave    1.5 MB   eight saved games                     new
0xF80000              512 KB   free
```

**Two firmwares, one board:**
- **`doom/`, its own ESP-IDF project in this repository:** `doom/components/prboom`, the engine as taken; `doom/main`, our layer (the system, the WAD's map, the picture, the keys, the saves, the console). It uses the repository's `components/` (the grey driver and the board) and the same partition table.
- **The board's bring-up becomes a component** that both firmwares use: `components/board`, moved from `main/board` unchanged except that the display's task settings are passed in instead of read from the pager's `app_cfg.h`. The motors are held off by the same line in both, before anything else.
- **No Wi-Fi in Doom.** Its internal RAM and its data cache go to the game: 64 KB of data cache instead of 32, which ADR-003 could not give the pager because Wi-Fi needs that internal RAM at its start.
- **Warnings:** PrBoom is built as taken, with its compiler warnings turned off in its own component only. Our code in `doom/main` keeps the repository's rule of no warnings. AGENTS.md's rule names `main/` and `components/`; this is the exception, stated, for an engine we do not own.

**Going there and back: the pager stays the default.**
- **From the pager:** a "Doom" row in the menu opens a dialog saying that the pager is offline while Doom runs. Yes sets the next boot to Doom's slot and restarts. The console command `doom` does the same, for tests. If Doom's slot is empty, the row says so and nothing restarts.
- **Doom's first act is to make the pager the next boot again**, before anything of its own. Any restart (a quit, a crash, the watchdog, a power cut) then comes back to the pager: the unit cannot be left in Doom.
- **Quitting:** Doom's own Quit Game, from the PC's keys or the unit's (below).
- **Flashing:** the pager as today (`idf.py flash`, which also leaves the unit booting the pager). Doom by `scripts\flash_doom.ps1 -Port <port> [-Wad <file>]`: it builds `doom/` and writes its app into `ota_1`, and the WAD into `wad` when one is given. It writes by partition name (ESP-IDF's `parttool.py`), so it never touches the pager's slot, settings, messages or saves.

### The picture

- **PrBoom draws at 256 x 128**, half the pixels of 320 x 200, into a frame in internal RAM. Each 2 x 2 block becomes one pixel of the driver's 128 x 64 grey framebuffer: its four colours through the brightness table, averaged. Four samples a pixel smooth the edges of walls and sprites, which a frame drawn at 128 x 64 would leave shimmering.
- **Presented as a moving picture** (Bayer, `MINI12864_MOTION`), at most at Doom's 35 frames a second. The driver shows it at 60 Hz in 8 levels, with the calibrated contrast and gamma. The conversion should cost under a millisecond, besides the present's 2.1 ms; gate 1 measures both.
- **The proportions:** PrBoom assumes a 4:3 screen, so on the 2:1 panel the world would look half again too wide. The projection is set for square pixels: 90° across, as Doom, and less above and below. Settled at the glass.
- **Brightness:** Doom's palette is dark. Doom's own gamma steps (F11) and a tone curve for the game are set at the glass with the owner. The driver's calibration stays the panel's.
- **A HUD in our fonts.** At this size Doom's status bar would be 10 pixels tall, its digits 4: unreadable. So the view takes the whole panel (Doom's full screen), and our own HUD shows health, armour, ammo and keys, and Doom's messages ("You got the shotgun!"), in the menu's faces. It is drawn on the grey frame after the downscale. Its layout is settled on a mock-up first (`tools/ui_mock`, drawn over a real frame snapped from the unit), as every screen is.
- **Doom's automap, intermission and title screens stay its own,** scaled down. **Its menus and questions are text** (the owner, after playing: "replace the in game menu with something that is more readable"): Doom's menu words are pictures, a blur at half size, so the menus a game is played from (the main menu, the episode, the skill, Options, Load and Save Game) and its questions ("are you sure?") are drawn in the HUD's faces, in the pager's menu grid, the glass on black over the whole screen; mock-up first (`doom_12864.py`). They keep only what the unit plays: no help pages, setup screens, screen size, mouse or sound. A save to an empty slot is named after the map, so the knob saves in three clicks.

### The controls

- **From the PC, over the console's serial port.** One line per key change, `key <down|up> <code>`, the code being Doom's own, so every key works as in the game. A small window on the PC, `tools/doom_keys/doom_keys.py` (tkinter, in Python's standard library: no new dependency), turns the keyboard's presses and releases into those lines. Doom's default keys: the arrows move and turn, Ctrl fires, Space uses, Shift runs, Alt strafes, 1 to 7 pick a weapon, Tab shows the map, Esc opens the menu. Holding a key to walk needs real presses and releases, which a terminal does not send. A plain serial terminal still works, roughly: each character is a short press, held while the terminal repeats it.
- **On the unit, so it needs no PC to come home.** Back opens Doom's menu (Esc), the knob moves in it, and its click chooses (and answers yes to Quit). Also proposed: in the game the knob turns the player and its click fires.
- **For tests,** the console also takes `snap` (the grey frame, as the pager's), `stats` (the frame rate, the heap, the level) and `quit`.

### Saved games

PrBoom's eight save slots (planned as six, Doom's; PrBoom has eight), each 192 KB of the raw `doomsave` partition (vanilla Doom's own save buffer is 180 KB), written and read by PrBoom's own save code. A saved game survives a restart and a trip through the pager. Doom's options are not kept: each start takes the defaults set at the glass.

## Built in three gates

Each built and proven on the unit before the next, and recorded in `progress.md`.

1. **Doom runs on the unit.** This is the real check that it fits. The partition table; the board moved into its component; `doom/` with PrBoom, the mapped WAD, the picture through the driver, the console, the one-way trip back to the pager; the console's `doom` in the pager; `flash_doom.ps1`.
   - *How the unit shows it:* the pager's `gate2`, `gate3`, `menu` and `idle` pass with the board moved and the new partition table, its messages and settings kept. A new `rc_run.py doom` run: `doom` from the pager's console; Doom's banner; the three demos timed (`-timedemo`), their frame rates recorded; each of E1M1 to E1M9 entered, the heap's least free recorded; snaps of the title, a demo and the menu; `quit`, and the pager back. A crash forced from the console also comes back to the pager. The run ends in its verdict.
   - The drawing size (256 x 128) is the setting to turn if the frame rate falls short; the measurements go to the owner with the snaps.
   - AGENTS.md learns `doom/`, `components/board` and `flash_doom.ps1`, so the next person finds them.
2. **Playable from the PC.** The keys over the serial port and `doom_keys.py`; the picture's proportions and tone; the HUD and Doom's messages, mock-up first; saved games.
   - *How the unit shows it:* `rc_run.py doom` drives a scripted walk through the first room of E1M1 by key lines, checks the HUD against its mock-up, and saves, restarts through the pager, and loads. The owner plays E1M1 from the PC to its exit.
3. **At home on the unit.** The menu's Doom row and its dialog, mock-up first (`menu_12864.py`); Back, the knob and its click in Doom's menu.
   - *How the unit shows it:* the `menu` run updated and passing with the fifth row; from the menu into Doom and back to the pager by the knob alone; an empty Doom slot shown as such, nothing restarted.

Assumed, unless the owner says otherwise:
- Doom is built as an MVP: playable end to end first, polished after the owner plays it.
- The pager's side (the board's component, the partition table, the menu's row and dialog) is built to product quality, since the pager is the product.

## Not in this ADR

- **Sound and music** (the owner: none).
- **A bigger game:** the registered or Ultimate Doom and Doom II do not fit beside the pager.
- **Pages while playing.** Doom has no Wi-Fi, so agents' pages are refused while it runs. An idea for later: Doom joins the network and shows a page as its message line, the pager's API on top of the game.
- Recorded demos; PWADs; multiplayer.
- The OpenTrickler controller.
