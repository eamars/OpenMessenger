# ADR-005: Colour on the mini 12864 by fields

Status: **Stopped**, 2026-12-01. Not drafted as a plan: the owner asked whether the backlight's WS2812 could give colour by time slicing, as ADR-003 gives grey, and to verify it before any ADR ("Don't draft the ADR yet, let's verify it first"). Probed on the unit the same day; the owner's verdict: "the colour idea might not work... in the RB use case, the actual colour I can see is purple, exactly the mixed colour". Recorded at their word ("Yes, record it"). The probe's code is removed; it stays in the history (commit `bbda766`, `git show bbda766`).

## What we wanted

Colour on the one-bit panel: the backlight lit red, green and blue in turn (fields), the panel showing each field's own picture, so that each pixel is lit in the colours it should have. The way field-sequential colour displays work.

## What we knew

- The panel is lit by one WS2812 behind the glass; the knob has two more on the same chain (`components/board`). An LED takes 24-bit colour and the chain of three is written in about 0.1 ms, so the backlight can change colour at any field rate the panel can.
- ADR-003's grey works because the glass is slow: it shows the average of the frames sent 60 times a second. Colour by fields needs the opposite, a pixel that settles within a field.

## What was probed

A probe in the pager's demos (`demo <s> fields`, `demo <s> colour`, `rc_run.py fields` and `colour`): each field's picture sent, and only once the refresh had sent its pages, the backlight lit in that field's colour. A bar for each colour, lit in its colour's fields only. Then, at the owner's word, a page they set themselves with the knob: the fields' rate (2 to 60 a second), a dark gap after each picture (0 to 12 ms), the colours in turn (RB, RGB, RG, GB), the backlight's channel order, and each colour's own time (1 to 4 fields) and level.

## What the unit showed

- **The LED does switch each field:** a photo caught a single field, the whole glass one colour, and the probe changed the backlight 600 times in 10 s at 60 fields a second.
- **Slow fields separate the colours, but flicker:** below 60 fields a second the owner saw the bars in their own colours, but "too much flickering".
- **At 60 fields a second they fuse:** each bar shows the mixed colour, red and blue as "exactly" purple. A field is 16.7 ms, about as long as the glass and the panel's own row scan take to switch, so each bar passes nearly as much of the other colour as its own.
- **A dark gap** (the backlight off while the glass switches) is "unusable, too dark" at 60 fields a second.
- **Unequal times and levels** for the colours (the owner's idea, the eye and the LED's channels not being equal) did not separate them.
- The panel's row scan, not tied to the refresh, shows as a moving band where the halves swap at higher rates (the photo: the top and bottom of the glass in different fields' pictures).

## Why it stopped

On this glass, field-sequential colour lies between flicker and fusion: no rate is both steady and coloured, and the fix for fusion leaves it too dark. Nothing was built for the product.

## Kept for later

- **The whole glass in one colour works:** the backlight shows any colour cleanly. Tints (Doom's damage and pick-up flashes as the backlight's red and gold, the knob's LEDs, a pager's colours) are a plan of their own if wanted.
- **The backlight's channel order is not the code's:** sent as red, the backlight showed green. Harmless while the pager lights it white; any colour work checks the order first (the probe's page set it, GRB the likely one, not confirmed).
