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
