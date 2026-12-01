# ADR-006: progress

## The gate (2026-12-01)

**What was built:**
- **The backlight's channel order** (`components/board/board.c`): the chain is written as GRB, the knob's LEDs' order; the backlight's red and green are swapped as it is written, as ADR-005's probe showed it takes RGB (sent as red in GRB, it lit green). White is unchanged, so the pager is too; the knob's LEDs are not changed (white, unchecked).
- **Doom's palette lights the backlight** (`doom/main/i_video.c`, `I_SetPalette`): the backlight is the colour the palette gives the normal palette's white, read from the WAD's own `PLAYPAL`; palette 0 lights it white (`DOOM_BACKLIGHT_COLOUR`). It is written only when it changes. The picture's greys come from the normal palette always, so a flash no longer darkens it (question 1's answer).
- **For tests:** Doom's `stats` says the palette and the backlight (`palette=`, `backlight=`); `flash <damage|bonus|suit> <tics>` sets the player's damage, pick-up or suit count as if it happened (`DOOM_ASK_FLASH`, at the game's next tic). `rc_run.py doom` computes each palette's colour from the WAD on the PC (`doom/wad/doom1.wad`) and, in E1M1, sets each flash and checks every palette shown while it fades lights the backlight that colour, and white after.

**Measured on the unit:** `rc_run.py doom` (`logs/rc/20261201-234434`), VERDICT PASS:

| Flash | Palettes seen as it faded | The backlight |
|---|---|---|
| damage (64 tics) | 2 to 8 | `ffc7c7`, `ffaaaa`, `ff8e8e`, `ff7272`, `ff5555`, `ff3939`, `ff1d1d` |
| pick-up (32 tics) | 10 to 12 | `f5eed1`, `f0e6ba`, `ebdda2` |
| radiation suit | 13 | `e0ffe0` |

Each equal to the WAD's, white (`ffffff`) after each. The rest of the run as before: demos 56.9, 56.6, 54.3 frames a second, every level at 35, the HUD and the menus equal to their mocks. The pager's `menu` run (`logs/rc/20261201-235020`) PASS with the board's change, its LEDs `ffffff,0f0f0f,0f0f0f`.

## Closed, Built (2026-12-01)

The owner at the glass: "Looks right, close it and merge". The backlight's order (RGB) confirmed, Doom's own strength kept. Nothing left. `adr-006-doom-tints` merged into `main`.

## What was left before the owner's look

The owner at the glass, in Doom: red reads as red, gold as gold, green as green (if not, the backlight's order is not RGB, and `led` on the pager's console with `ff0000`, `00ff00`, `0000ff` finds it); whether the tints read, and whether Doom's own strength (a heavy hit lights the backlight `ff1d1d`) is right or wants scaling. To see them: E1M1 played (a hurt from the first imps, the armour and clips), or Doom's console `flash damage 64`, `flash bonus 32`, `flash suit 400`. That closes the ADR, or names what to change.
