# ADR-006: Doom's flashes as the backlight's colour

Status: **Built**, 2026-12-01, on the owner's word at the glass ("Looks right, close it and merge"); nothing left. Opened the same day. Asked for by the owner after ADR-005 ("Draft an ADR for the backlight tints in Doom"), which found that the glass cannot show colour pixel by pixel but that the backlight shows any one colour cleanly. Approved by the owner the day it was drafted ("Approve"), with both recommendations. Its gate built and proven on the unit the same day ([progress.md](progress.md)). The owner's look closed it: red reads as red (the backlight takes RGB), the tints at Doom's own strength.

## What we want

Doom tints the whole screen to say what happened: red when the player is hurt, gold for a pick-up, green in the radiation suit. On the mini 12864 those tints become greys and are lost as colour. The backlight is an RGB LED behind the whole glass: lit in Doom's own tint, the screen flashes red, gold and green as Doom's does.

## What we know

- **Doom's flashes are palettes** (PrBoom's `ST_doPaletteStuff`, `st_stuff.c`): palette 0 is normal; 1 to 8 are the damage (and berserk) red, stronger with more damage; 9 to 12 the pick-up gold; 13 the radiation suit's green. Each change reaches the port as `I_SetPalette(pal)` (`doom/main/i_video.c`), which today turns the palette into greys. PrBoom halves the red while a menu is up.
- **Each flash is the normal palette blended toward one colour,** measured from the shareware WAD's `PLAYPAL` (its black and white entries in each palette):

  | Palettes | Toward | Blended by |
  |---|---|---|
  | 1 to 8 (damage) | pure red (255, 0, 0) | 1/9 to 8/9 |
  | 9 to 12 (pick-up) | gold, about (215, 187, 68) | 1/8 to 4/8 |
  | 13 (radiation suit) | pure green | 1/8 |

- **The backlight is one WS2812 behind the glass,** the first of three on a chain with the knob's two (`components/board`). A colour is written in about 0.1 ms; Doom changes palette only a few times a second.
- **The backlight's channel order is not the code's** (ADR-005): sent as red, it showed green. The chain is written as GRB for all three LEDs; the backlight may take RGB. Not confirmed, and the knob's LEDs not checked. Harmless today, since the pager and Doom light it white.
- **Today a flash is a change of grey:** the red palette makes the picture's greys darker and flatter, the gold lighter. The picture is converted from the palette (BT.601's weights, Doom's gamma).

## What we will do

1. **The channel order, right first.** Each LED of the chain lit red, green and blue in turn and checked at the glass; `components/board` writes each LED in its own order, if they differ. White stays white, so the pager does not change.
2. **The backlight follows Doom's palette.** In `I_SetPalette`, the backlight is set to white blended toward the palette's colour by its amount: the table above, read from the WAD's own `PLAYPAL` at start (its black and white entries), so the colours are Doom's and any IWAD's own. Palette 0 lights it white, as now. The knob's LEDs stay as they are.
3. **The picture keeps the normal palette's greys during a flash** (recommended; question 1): the colour is the backlight's, so the picture stays as readable as without it, rather than also darkening.
4. **Back to white** whenever Doom leaves a level for the menu's title, the intermission or a quit; a crash or a restart comes back to the pager, which lights it white itself.

## How the unit shows it works

- `led` on the pager's console with red, green and blue on each LED, the owner saying what each shows: the order fixed, white still white.
- `rc_run.py doom` extended: Doom's `stats` says the palette and the backlight's colour; a console command for tests (`flash <damage|bonus|suit> <n>`) sets the player's damage, pick-up or suit count; each palette's backlight equal to what the run computes from the WAD; white again once the flash fades; the rest of the run as before.
- The owner at the glass: hurt, a pick-up, the suit (E1M3's, or by `flash`): whether the tint reads, and whether Doom's full strength (8/9 red at heavy damage, the screen nearly pure red and dim) is right or wants scaling down.

One gate: it is small.

## Questions for the owner

1. **Does the picture still flash in grey as well?** Recommended: no, the backlight carries the flash and the picture keeps its greys. The alternative keeps Doom's darkening too, a stronger flash but a harder picture to read while hurt.
2. **How strong?** Recommended: Doom's own amounts first, scaled at the glass if too much (a heavy hit lights the screen 8/9 red: red alone is much dimmer than white).

## Not in this ADR

- **The knob's LEDs** (health from green to red, a flash on a shot): an idea of their own.
- **Colours in the pager** (a sender's tint, an urgent page): the pager's own plan, if wanted.
- Invulnerability and the light-amplification visor: Doom shows them by colour maps, not palettes, so they already show in grey and need no tint.
