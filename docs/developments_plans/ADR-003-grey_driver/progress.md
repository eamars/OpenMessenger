# ADR-003: progress

## Before the ADR: the probes (2026-11-30)

The owner asked whether the panel's speed and its glass could show grey for any pixel. Probes were built on the unit to answer it before any design: `main/tools/grey_probe.c` (bars and still pictures) and `main/tools/anim_probe.c` (animation, a clip player, a ray caster, the calibration screen), run from the console (`grey`, `greyimg`, `anim`, `animgif`, `animtext`, `contrast`). The host's side is in `tools/grey_probe/`: `shrink.ps1` turns a photo into 128 x 64 grey with Windows' own image library (no Pillow), `gif2grey.ps1` a GIF's frames, `pan2grey.ps1` a camera pan over a photo, `grey_photo.py` sends a still, `anim_send.py` a clip and runs. Every verdict below is the owner's, at the glass.

**Frame-rate control works.** A pixel at level k of n is lit in k of every n frames, `(f * k + phase) % n < k`, an even spread.
- Eight bars of 0 to 7 sevenths, three ways: at 60 Hz with each pixel at its own phase; at the fastest rate the polled SPI reached (162 to 190 Hz) with its own phase; and at the fastest rate all pixels in step. The owner: 60 Hz best, "more stable"; the fastest in step had "the line pattern distorted". Faster is not better: the likely cause is beating with the controller's own scan, whose rate is not known (the UC1701's datasheet was not found).
- A photo (Windows' lake at sunset, `C:\Windows\Web\Screen\img102.jpg`), stretched to the full range and cut to 8 levels at 60 Hz: "Yes!", with visible bands between levels.

**Stills: error diffusion.** The photo as 8 levels, 16 levels, 8 levels with Floyd-Steinberg diffusion done on the PC, and 16 levels at 120 Hz. Alternating the two best, 16 levels and 8 with diffusion: "C works significantly better". The phase was then taken from an 8 x 8 Bayer matrix, so it spreads evenly for any number of steps.

**Animation.** Each pixel keeps a running remainder, lit when it passes 7, so a level that changes is followed at once. On the unit, a frame's grey to 8 levels by Bayer or diffusion.
- The ray caster, drawn live and turned by the knob: the darks "a bit too over saturated".
- **Calibration:** a sweep of contrast was replaced, at the owner's word, by a game's calibration screen: a circle one level off black and one off the glass, the 8 levels, a slider in the idle clock's cells, the knob setting the contrast live. The owner kept **61** (of 63). With so small a change, the darks' trouble is the glass's response, not its voltage: a tone curve of **gamma 1.6** before the dither, and the ray caster's darks were "better now".
- A text banner scrolling by fractions of a pixel: not a good demonstration, "I cannot see the colour contrast". Dropped.
- The camera-effects clip (a person talking, `StudioEffectsBackgroundBlur.gif`) looked inverted. **Cause:** it was uploaded with nobody touching the knob for over a minute; the pager went idle, and the idle clock's negative glass and dim backlight stayed under the probe. Since then a probe wakes the pager as a press does (`ui_probe_wake()`). The clip also barely moved.
- A 64-frame camera pan over the lake photo at 24 frames a second, Bayer then diffusion: "looks pretty good"; "the first one [Bayer] works better with less visible noise".

**Timings,** polled SPI at 4 MHz, 64 bytes a transfer:

| Run | Refresh | Drawing, dither and levels | Send |
|---|---|---|---|
| Bars, fastest | 162 to 190 Hz | | 3.2 to 3.4 ms |
| Photo, 8 or 16 levels | 60.0 Hz | | 3.5 ms |
| Banner | 60.0 Hz | 5.4 to 5.8 ms | 3.0 ms |
| Clip or pan, Bayer | 60.0 Hz | 4.8 to 5.1 ms | 3.4 ms |
| Clip or pan, diffusion | 60.0 Hz | 6.1 ms | 3.4 ms |
| Calibration screen | 60.0 Hz | 5.8 ms | 3.3 ms |
| Ray caster, 3 s at rest | 58.6 Hz | 12.6 ms | 3.5 ms |
| Ray caster, 2 min driven, gamma 1.6 | 53.3 Hz | 14.8 ms | 3.4 ms |

A clip is uploaded over the console at 115,200 baud: 50 frames in 70 s, 64 in 89 s; it is kept in PSRAM and lost at a restart.
