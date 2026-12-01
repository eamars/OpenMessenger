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

## Gate 1: the driver (2026-12-01)

Started on the owner's word the same morning ("start working on ADR-003 ... continue through the entire plan without my inspection"), the unit on the bench.

**Built:** `components/mini12864`, as the ADR lays it out: the portable core (`src/`: buffers and present, the tone curve and the two dithers, the 7 frames, the UC1701's commands, drawing, the calibration page), the ESP-IDF port (`port/esp_idf`: SPI by DMA, A0 set in the SPI driver's pre-transaction callback, the refresh in a task woken by an `esp_timer` 60 times a second), Kconfig for the opt-outs, one `CMakeLists.txt` registered by `ot_module()`, `idf_component_register()` or as a plain library, and a README for someone with none of our context. `test/host` builds the core on the PC with an emulated panel.

In the pager: `board/display.c` gives the driver this board's pins; `ui/frame.c` draws every screen through the driver (ink black, the glass 255) and presents; the idle clock's negative glass is the driver's negative; Display in the menu opens the calibration page, its values kept in the NVS namespace `display` (a new namespace: no stored setting changed); `snap` and `GET /api/v1/screen` give one bit as before, and 8 bits when a screen has grey; the probes became the driver's demos (`demo`, `clip`; `tools/grey_probe/` sends a photo or a clip); `display` on the console shows and sets the contrast and gamma, and the driver's counts.

**How it differs from the ADR's words, and why:**
- **A present converts in the task that presents**, 2 to 5 ms, instead of returning at once and leaving the work to the driver: that needs a worker task in the core, and the measured cost is small enough (the ray caster holds 60 frames a second with it). The two buffers are the framebuffer being drawn and the frames being sent; a copy of the picture as presented is kept too, for snaps and to skip a picture presented again unchanged.
- **The panel's own inversion is never used.** The framebuffer is the picture as the eye sees it, so the negative is part of presenting (the tone curve's table), and it changes with the picture it is presented with, never before it.
- **The calibration page has two steps:** the probes' page set the contrast only; the ADR names the gamma as calibrated too, so a second step shows 8 greys through the tone curve, turned until they look even. Its words are the app's font through a callback: the driver has no font. The probe's bottom line ("Turn: set  Click: keep  Back: undo", 152 px) did not fit the 128: it is "Click: next   Back: undo".
- **The refresh's timer always runs:** with no grey it finds nothing changed and sends nothing (30 us). A present is shown at the next refresh, so a one-bit screen reaches the glass up to 17 ms after it is drawn.
- **The contrast at the start is 61, not 63:** the owner's calibration on the probes' page.
- **Not tried: a faster SPI clock.** With DMA the bus's 2.6 ms a frame costs no CPU, so there is nothing to win.

**Measured on the unit** (ESP32-S3 at 160 MHz, SPI at 4 MHz; `rc_run.py demos`; the driver at -O2, the rest of the firmware at the build's -Og):

| | |
|---|---|
| A refresh, its own time | 28 to 40 us of CPU |
| A refresh, a whole frame on the bus (DMA, the CPU free) | 2.58 ms |
| The refresh's rate while a picture has grey | 59.8 to 60.1 Hz |
| A present, ordered (Bayer) | 2.1 ms (levels), 2.8 ms (ray caster) |
| A present, diffused | 4.4 to 5.7 ms |
| A one-bit screen's present | about 2 ms; a picture presented again unchanged, a compare |
| The ray caster drawn live | 60.0 frames a second (the probe: 53), its drawing 9.6 ms |
| The pan clip (24 frames, 24 a second) | 23.9 frames a second held, a present 2.1 ms ordered and 4.5 ms diffused; the refresh at 59.9 Hz |

The first version laid out the frames bit by bit and was built at -Og: a present took 8 to 10 ms and the ray caster fell to 46 frames a second. A table of each level's frames, spread a byte a frame, gives a column's byte in all 7 frames at once; with -O2 for the driver, 2 to 3 ms.

**Proven:**
- `rc_run.py gate1`, `gate2`, `gate3`, `menu`, `idle` and `demos` pass on the unit, every screen drawn through the driver equal to its mock pixel for pixel. `menu` now walks Display: both steps of the calibration page in grey, against `menu_12864.py`'s `display_view` byte for byte, Back undoing both, a change kept through a restart and set back. `gate3` fetches the Display page's PNG (8 bits of grey) over the API and compares it with the mock.
- `gate2` failed once on a timing, not a picture: after 70 posts it waited 18 s for the hellos queued, but 8 can wait while a ninth plays (9 x 2 s). The bound was one hello short; it is 20 s now, and `gate2` passes.
- On the PC (`test/host/run_host_tests.ps1`, MSVC at /W4 /WX): every pixel lit in exactly its level's share of 7 frames; a one-bit picture sends only its changed pages, once; the same picture presented again is not converted again; a uniform grey through the tone curve at gamma 1 is lit its share of the time within 1 %, ordered and diffused; the negative, the flip (all pages again, at the fifth column) and the contrast. The four builds: everything, a single buffer, no calibration page, and one bit.
- A fresh ESP-IDF project with the folder copied into its `components/` and nothing else builds. It found the port's header naming `tskNO_AFFINITY` without including FreeRTOS; fixed.
- The lake photo (`grey_photo.py`) and a 24-frame pan over it (`pan2grey.ps1`, `anim_send.py`) sent and shown by the demos.

**Waits for the owner at the glass** (no one saw the glass today): that the photo and the pan look as they did in the probes, and the calibration page used with the knob. `venv\Scripts\python tools\grey_probe\grey_photo.py COM15 <picture.txt> 30` shows the photo; `anim_send.py COM15 run "demo 30 clip bayer 24"` the pan once sent; Display in the menu the calibration.

The unit's 11 messages before `gate2` erased them are kept in `logs/messages_before_adr003.txt` (not tracked).

## Gate 2: every screen on LVGL, OpenTrickler's menu system (2026-12-01)

**Built,** in two steps, each proven on the unit and committed:
1. **LVGL 9.6.0** (the component manager's `lvgl/lvgl`, as OpenTrickler's submodule) in L8, drawing straight into the driver's framebuffer, its flush a present (`components/mini12864`, `mini12864_lvgl.h`). LVGL reads the font blobs the screens already used, through a font of its own kind (`ui/frame.c`): no second conversion, the Chinese face once. The screens keep their code: each drawing call (`frame_rect`, `frame_bits`, `text_draw`) is an LVGL object, a box, an A1 image or a label. A screen's calls are listed and laid against the last screen's item by item, so unchanged objects stay and LVGL draws again only what changed; a screen drawn again unchanged costs no drawing.
2. **OpenTrickler's menu system** in `components/menu12864`, nothing of the pager in it: its navigator (pages of rows, a stack, the four keys, a screen model; OpenTrickler's own pages, jobs, editor and settings left there) and its LVGL view in the menu's grid. The pager's menu is page tables (`ui/pages.c`); `ui/menu.c` is gone, and with it the `espressif/qrcode` dependency (the view uses LVGL's copy of Nayuki's encoder, as OpenTrickler's).

The driver's calibration page and the demos still write the framebuffer themselves (`frame_present()`), then have LVGL draw its whole screen again.

**How it differs from the ADR's words, and why:**
- **Wrapping stays ours, as planned; so does the screens' immediate drawing.** The pager's screens were not rewritten as LVGL object trees by hand: their drawing calls make the objects, so each screen keeps its mock-up's layout by construction, and the list's diff gives LVGL's partial redraw.
- **Where the pager's mock-ups and OpenTrickler's view differ, the mock-ups won** (the screens are compared with them pixel for pixel): a value too wide is cut with an ellipsis (OpenTrickler wraps it), the set-up's code page keeps its own layout, a click on notes before their end does nothing. Listed in the component's README.
- **The firmware is now built at -O2, the CPU at 240 MHz with a 32 KB instruction cache**, and LVGL on the C library's string functions, as the Open Weapon Mount Computer has them (the owner pointed to it). Measured, below. A 64 KB data cache as well left Wi-Fi without its internal RAM at the start (`ESP_ERR_NO_MEM`, a restart loop); it is 32 KB.
- **A first configure after deleting `sdkconfig` does not add LVGL to the driver's requirements** (the component manager reads `CONFIG_MINI12864_LVGL` before Kconfig has made it): `idf.py reconfigure` twice. Found, not fixed: the rule is ESP-IDF's own mechanism.

**Measured on the unit** (`display`'s `@lvgl` line):

| | 160 MHz, -Og, 16 KB I-cache, every object made again | 240 MHz, 32 KB I-cache | and the screen's list diffed, -O2, as the OWMC |
|---|---|---|---|
| The list, a turn: objects made | 24 ms | 7.5 ms | 3.4 ms (7 of 18 objects made again) |
| The list, a turn: LVGL's drawing | 34 ms | 10 ms | 6 ms (layout 2.2, render 3.9) |
| The test screen, a turn | 5 + 7 ms | 2.4 + 3.2 ms | 1.2 + 3.2 ms |
| A screen drawn again unchanged | as a turn | as a turn | 0.2 ms, nothing drawn |

The first build drew a screen in some 60 ms; 100 presses queued at once (`gate2`'s scroll through a 2,000-byte message) kept the UI task busy past the watchdog's 5 s. The font adapter's own share is small (55 glyphs a screen, 0.45 ms). LVGL's heap held 14.7 KB at most of its 32 KB through `menu`, `gate3` and `idle`; internal RAM after the start: 47 KB free.

**Proven:** `gate1`, `gate2`, `gate3`, `menu`, `idle` and `demos` pass, every screen drawn by LVGL equal to its mock pixel for pixel; after step 2, `menu`, `gate1`, `gate3` and `idle` again. The ray caster still holds 60 frames a second.

**Not run on the unit:** the set-up's code page. Showing it means `wifi reset`, which forgets the network until the owner sets it up again with a phone. Its drawing is the same geometry as before and the same encoder (Nayuki's) with the same settings; it waits for the next set-up (`rc_run.py setup`, a person at the phone).

## Gate 3: the figure that moves (2026-12-01)

**Chosen without the owner** (they asked for the whole plan without their inspection): the hello, from the ADR's ideas, as one scene inside its 2 s, so the pager's timing stays. The mock-up is the design's source, `tools/ui_mock/hello_12864.py`: a sheet of frames (`mockups/hello_12864.png`) and the whole hello as an animated PNG (`mockups/hello_12864_anim.png`, any browser plays it). 60 frames at 30 a second:
- 0 to 17: she rises from below the panel, eased out; between rows her edges are grey (a pixel's ink shared between the two rows it falls across), settled she is sharp;
- 18 to 26: the bubble fades in over her; 27 to 38: her name types itself, then "has a message!";
- she looks left, right, ahead and blinks (her four poses), breathes half a pixel through it, and dips, eased in, as the message comes (her own picture since, below: no left or right, two blinks).

Left out, for the owner to choose later: the soft shadow (she stands on the panel's edge, so there is nowhere for it), the bubble's words fading rather than appearing, and the dozing figure on the idle clock.

**Built:** `views_hello_frame()` in `ui/views.c`, the mock's integer arithmetic line for line, so a frame on the unit equals the mock's byte for byte; drawn as one grey image on LVGL (a new kind of the frame's items, L8), presented ordered (Bayer). The UI plays it by the time since the hello began (`hello id=<n> frame=<f>`), waking every 10 ms while it plays; a late frame is skipped, the hello never made longer. `rc_run.py` compares a hello's snap with `hello_frame()` of the frame it says it shows.

**Measured on the unit:** a frame 1.6 ms to draw, 1.4 ms for LVGL, 1.4 ms for the driver's present: some 13 % of the CPU while the hello plays; the refresh at 60 Hz throughout.

**Proven:** `gate2` (frames 9 and 51), `gate3` (frame 10) and `idle` (frame 13) pass, each hello's snap in grey equal to its mock byte for byte. `gate2`'s second hello check had waited 0.7 s after the first; a grey snap takes about a second over the console (8 KB at 115,200 baud), so the wait went.

**Waits for the owner at the glass:** how the animation looks on the slow glass (the rise's grey edges, the fade, the breath).

**Her picture, the owner's (2026-12-01, the same day):** the owner sent a picture of Claude-chan (627 x 627, orange hair, a flower and ribbon) to be made grey for the figure. Three ways were shown, each as the panel's 8 levels render it, alone and in the hello (`mockups/claude_chan_grey_options.png`); the owner chose the one recommended: grey weighted to blue, so her orange hair is a mid grey against her pale skin (the eye's own weights left the hair almost as light as the skin), her face cropped closer, scaled by averaging, sharpened. The picture has one pose: a blink was drawn (each eye covered with her skin and a closed lid drawn); looking left and right went, the hello blinks twice instead (frames 32 to 34 and 48 to 50). `tools/grey_probe/decode.ps1` reads the picture with Windows' own codecs (WebP included; no Pillow) and `figure_grey.py` makes `fonts/claude_chan_grey.txt`, two poses of 48 x 48 grey; the source picture is not in the repository. The test screen keeps the one-bit figure (`fonts/claude_chan.txt`), as `test_12864.py` draws it. `gate1`, `gate2` (frames 8, 51), `gate3` (frame 7) and `idle` (frame 13) pass, her frames equal to the mock byte for byte.

**Her picture again, the owner's verdict "it looks strange" (2026-12-01):** the owner asked for the picture to be changed first, for a more natural blink made from in-between pictures, and for the scaling tuned; they saw the 48 x 48 square's edge on the glass. Through the owner's own image service (ComfyUI, Qwen-Image-2.1's edit, on this PC at port 8191):
- the picture redrawn as a simpler icon, zoomed out so all her hair and her shoulders are in it with white around her (`logs/figure_sources/`, not tracked: the owner's picture and Qwen's);
- the same picture with her eyes half closed, and shut: Qwen moved almost nothing else (a few hundred pixels outside the eyes' band of 640 x 640), and only the eyes' band is taken from them, blended over 16 px, so nothing else moves between the poses.

The scaling, `tools/grey_probe/figure_grey.py` rewritten: the white joined to the picture's edge becomes exactly the glass, so she is cut out and no square shows; her square from her own extent, standing on her lowest pixel, the same for every pose; each pixel its square's average darkened toward its darkest (outlines survive); 56 x 56 (48 left her small, 64 put the bubble over her forehead: `mockups/claude_chan_grey_poses_x8.png`). The blink: half closed, shut for two frames, half closed, 133 ms, at frames 31 and 46. The mock and `views.c` take the figure's size and poses from the file.

Proven: `gate2`, `gate3` and `idle` pass; and her blink caught on the unit by snaps timed to it (frames 31 and 46 half closed, 32 and 47 shut, and 27, 28, 43 around them), each equal to the mock byte for byte.

## What closes it: the owner's look (2026-12-01)

Everything the gates could check is checked; what is left is for an eye at the glass, and the one screen not yet seen on the unit. Gathered so it is one sitting:

1. `venv\Scripts\python tools\remote_control\rc_run.py --port COM15 look --photo <a photo>` (the probes' was `IMG_8194.JPG`): the 8 levels both ways, the photo and a pan over it, the ray caster, the hello twice, the Display page, each with what to look for printed first. About two minutes; run once on the unit without anyone watching, `VERDICT PASS`.
2. The set-up's code page, with a phone: `rc_run.py --port COM15 setup 300` started, then Menu, Wi-Fi, Set up again, and the app scanning the code from the glass.

The owner's verdicts go here; a "looks wrong" goes back to its gate.

**Closed, Built (2026-12-01):** the owner used the screens on the unit beside ADR-004's work and closed it: "the UI works pretty well". The phone set-up (item 2) was not run; the owner closed it without it. Nothing left. The branch `adr-003-grey-driver` was merged into master and deleted.

**Merged into master while Open (2026-12-01, the owner's word):** the next plan, ADR-004, is built on this one, and the owner's look comes while it is in development. All three gates were merged as they stand (a fast-forward, `master` at `adr-003-grey-driver`); the branch is kept. A change the look asks for is made on `adr-003-grey-driver`, proven, and merged into master again; ADR-004's branch then takes it from master. ADR-003 is closed (Built, here, in its README and the index) on that branch once the look passes, and that closing is merged too (done, below).
