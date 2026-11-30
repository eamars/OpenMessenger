# ADR-003: grey on the mini 12864: a driver, every screen on LVGL, and a figure that moves

Status: **Open**. Decided 2026-11-30: approved by the owner the day it was drafted, with the word to write the ADR and not build yet ("Approve, but do not implement yet, just to write the ADR"). Gate 1 starts when the owner says so. Before it, the same day, probes on the unit showed that the one-bit panel shows grey; what they measured is in [progress.md](progress.md). Started 2026-12-01 on the owner's word, to be built through all three gates without their inspection. **Gate 1 Built** 2026-12-01: the driver and its calibration, every screen drawn through it ([progress.md](progress.md)); the owner's look at the glass waits for them. **Gate 2 Built** 2026-12-01: every screen on LVGL 9.6.0 through the driver, OpenTrickler's menu system ported (`components/menu12864`). **Gate 3 Built** 2026-12-01: the hello animated in grey, its design chosen without the owner. Left, the ADR's exit: the owner at the glass (the photo and the pan as in the probes, the calibration page with the knob, every screen, the hello), and a set-up by phone to run the code page (`rc_run.py setup`).

## What we want

The mini 12864 is a one-bit panel, but its glass is slow and responds to the average of what it is shown. Written fast enough, each pixel can be lit for part of the time, and the eye sees grey. We want that as a driver that any drawing can use: the pager's own screens, LVGL, and animation. The driver is ported back to the OpenTrickler controller later, to give its menu grey too, so it is built for that from the start.

## Owner's direction (2026-11-30)

1. **The driver first:** called by the generic draw functions, with a framebuffer as its interface "for any purposes". Its design is the core of this ADR: the driver, its interface, its own drawing functions, the two buffers, and the calibration of how dark the levels go.
2. **LVGL second:** OpenTrickler's LVGL is one-bit; add grey to it, proven on the Open Messenger with the same LVGL framework, and port OpenTrickler's menu system here.
3. **Animation third:** video and the ray caster have no use yet; "perhaps the animated figure would be a good start".
4. The driver goes back to the OpenTrickler controller later.
5. **The driver is a component** that other projects, OpenTrickler first, can import. No repository of its own yet, but kept well organized (at the approval, 2026-11-30).

The answers to this ADR's questions (2026-11-30):
- **Not built around the Pico W:** it may not be a target in the future, so RAM is not what to save; efficiency is. The design is modular, so a target can leave out what it cannot afford.
- **LVGL is proven here, on every screen:** the same LVGL as OpenTrickler, its menu system ported, and the pager's other screens (the list, a message, the hello, the idle clock) moved to LVGL too (chosen over the menu alone).
- **The figure's animation is ours to design** ("be creative"), shown as mock-ups first.

## What we know

**Measured on the unit with probes, 2026-11-30** (details in [progress.md](progress.md)); each judged by the owner at the glass:

| Question | Answer |
|---|---|
| How fast to write the panel | 60 times a second. 160 to 190 was worse: lines distorted, likely beating with the panel's own scan |
| How many levels | 8 (lit 0 to 7 frames of every 7), each pixel at its own phase in the cycle so a grey area shimmers finely instead of pulsing; 16 levels added little |
| A still picture | error diffusion: the levels' bands become fine grain ("significantly better") |
| A moving picture | ordered (Bayer) dither: "less visible noise"; diffusion's grain crawls as the picture moves |
| How dark the levels go | the top levels look alike at the start's contrast (63 of 63). The owner's calibration on a game-like screen chose 61; a tone curve of gamma 1.6 then gave the darks back ("better now") |
| The panel's state | grey must set the glass's polarity and the backlight itself: a clip played over the idle clock's negative glass looked inverted |
| The cost on this unit, polled SPI at 4 MHz | a frame's send 3.3 to 3.5 ms; a video frame's dither and levels about 5 ms, so 8.5 of every 16.7 ms; the ray caster drawn live 15 ms, 53 frames a second instead of 60 |

**This repository, checked in the code:**
- `board/display.c` sends the UC1701's pages by polled SPI, 64 bytes at a time (no DMA), and only the pages that changed. `ui/frame.c` is the one-bit frame every screen draws into; snaps and `GET /api/v1/screen` read it.
- **Every screen is checked against its mock-up pixel for pixel** (`rc_run.py gate2`, `gate3`, `menu`, `idle`): `views.c`, `menu.c` and `clock_face.c` are ports of `tools/ui_mock`'s Python. A move to LVGL keeps that proof only if LVGL draws the same pixels.
- **ADR-001 chose our own drawing over LVGL** because LVGL would need its own conversion of the Chinese font, and its heap ran out twice in OpenTrickler's hello. This ADR reverses that decision at the owner's word; the font is handled below.
- The ESP32-S3 has 512 KB of SRAM and 2 MB of PSRAM, both enabled; a grey frame is 8 KB.

**OpenTrickler, checked in its repository:**
- **Its LVGL is 9.6.0, one-bit** (`LV_COLOR_FORMAT_I1`, `src/ui/view_12864/lv_conf/lv_conf.h`), drawing straight into one frame (`LV_DISPLAY_RENDER_MODE_DIRECT`) with a 14 KB heap, its flush turning rows into the panel's pages for its own UC1701 driver, the one this repository ported.
- **Its menu system** is a navigator (`src/ui/menu/menu_nav.c`, 3,400 lines: pages, rows, focus, the knob and buttons as four keys, and OpenTrickler's own pages for charges and scales) and an LVGL view (`src/ui/view_12864/menu_view_12864.c`, 1,300 lines). Its fonts are C made from BDF files by `scripts/bdf2lvgl.py`.
- **It runs on the Pico W (RP2040), the Pico 2 W (RP2350) and the ESP32-S3** (its ADR-007), all under FreeRTOS.
- **Its modules are declared one way on every chip** (its ADR-006, `cmake/ot_module.cmake`): a folder whose build file makes one call, `ot_module(SRCS INCLUDE_DIRS PRIV_INCLUDE_DIRS REQUIRES PRIV_REQUIRES)`, the arguments those of ESP-IDF's `idf_component_register`. On the Pico SDK a module is a static library, under ESP-IDF a component, and on the PC part of the host tests' build. Its chip layer (`src/platform/rp2`, `esp32s3`) gives SPI and the rest to its drivers (`chip_spi_write()`).
- **Both repositories are GPLv3,** so the component moves between them as it is.
- **Its ADR-010 records two lessons this ADR keeps:** a layout is settled on a mock-up before it is built (its gate 3, built after the firmware, was dropped as a mistake); and the move to LVGL was proven by comparing every screen with a baseline taken before it.

Not known yet, measured in gate 1: the refresh's cost with DMA; whether a faster SPI clock lets the panel be written in less time without trouble; how the calibrated contrast and gamma differ between units (one unit is measured). Gate 1 measured the first (28 to 40 us of CPU a refresh, 2.6 ms on the bus); the second was not tried, since with DMA the bus's time costs no CPU; the third needs a second unit.

## What we propose

### The driver (gate 1)

A component, `components/mini12864/`, that another project imports by copying the folder: a portable core in plain C, the panel's commands, and a small port for each chip. It has no repository of its own yet; it is organized so that it can become one by moving the folder.

- **The interface is a framebuffer:** 128 x 64 bytes, a byte a pixel, 0 black to 255 the glass (LVGL's `L8`), rows from the top. Whatever draws, our functions or LVGL, writes bytes into it. One-bit screens are just 0 and 255.
- **Two buffers.** Drawing goes into the back buffer; `present()` hands it over and returns at once, and the driver shows it from the next refresh. A second `present()` before that waits for it, so a frame is never half one picture and half the next.
- **The work is done once a picture, not once a refresh.** At `present()` the driver applies the tone curve (the calibrated gamma), dithers to 8 levels (Bayer by default; diffusion when the caller says the picture is still), and lays out the 7 frames of the cycle in the panel's own page order, 1 KB each. Each refresh then sends one of them by DMA, 60 times a second from a timer, with almost nothing for the CPU to do. This is the efficiency the owner asked for, and what makes the driver fit a slower chip.
- **Black and white costs nothing more than today.** When a picture has only 0 and 255, it is one frame: only its changed pages are sent, once, and the refresh stops until a picture with grey comes. The pager's text screens stay as quiet as now.
- **Its own drawing functions** on the framebuffer: pixels, rectangles, lines, a one-bit glyph or picture in any grey, a grey picture, and filling with a level. The pager's text code draws through them.
- **The panel's state is the driver's:** contrast, the picture's way up, and the glass's polarity are set through it, so no screen inherits another's. The backlight stays the board's.
- **Calibration:** contrast (0 to 63) and gamma are the driver's settings. Its calibration page is the one the owner used today: two circles a level off black and off the glass ("both circles just visible"), the 8 levels, a slider in the idle clock's cells, the knob setting it live. The app stores the values: here a new NVS namespace of its own (no stored setting changes), on OpenTrickler its EEPROM. Reached from the menu, under About's neighbour "Display".
- **Opt-outs, at build time:** grey (left out, the driver is one-bit and sends changed pages as today), the second buffer, the calibration page, LVGL's glue.
- **Snaps carry grey:** `snap` and `GET /api/v1/screen` give the framebuffer as it was presented. `tools/ui_mock/panel.py` learns grey, so a mock-up can show it; a one-bit screen compares exactly as today.
- **The probes become the driver's demos:** `grey` and `anim` are rebuilt on it, so the owner's picture, the pan and the ray caster can be seen again and timed.

#### The component

```
components/mini12864/
├── README.md               what it is, how to import it, its options, how to write a port
├── LICENSE                 GPLv3, as both repositories
├── CMakeLists.txt          one list of files and requirements, registered three ways (below)
├── idf_component.yml       its name, version and description for ESP-IDF's component manager (not published)
├── Kconfig                 the opt-outs, in ESP-IDF's menuconfig
├── include/                what an importer may use, nothing else
│   ├── mini12864.h             start, the framebuffer, present, the panel's state, the settings, a copy for snaps
│   ├── mini12864_draw.h        drawing on the framebuffer
│   ├── mini12864_calibrate.h   the calibration page, fed the knob's keys by the app
│   ├── mini12864_lvgl.h        LVGL's display on the driver
│   ├── mini12864_config.h      the opt-outs and their defaults, for a build without Kconfig
│   └── mini12864_port.h        what a port gives the core
├── src/                    the core: no chip, no RTOS, no ESP-IDF
│   ├── mini12864.c             the two buffers, present, which frame the refresh sends
│   ├── tone.c                  the gamma table, Bayer and diffusion to 8 levels
│   ├── planes.c                the 7 frames of the cycle in the panel's page order
│   ├── uc1701.c                the panel's commands: set-up, contrast, polarity, the way up
│   ├── draw.c
│   ├── calibrate.c
│   └── lvgl_display.c          only when LVGL is on
└── port/
    └── esp_idf/                SPI with DMA (A0 set by the transaction's callback), the refresh's timer, a lock
```

- **One build file, three importers.** `CMakeLists.txt` names its sources and requirements once, in `idf_component_register`'s terms, and registers them with `ot_module()` when the importer has it (OpenTrickler, on every chip), with `idf_component_register()` under ESP-IDF (this repository), and as a plain static library otherwise (a PC build). LVGL is required only when its option is on.
- **The core needs nothing but C and its port.** What a chip does (send a page with A0 low then high, by DMA; call the core 60 times a second; a lock; the time in microseconds) is the port's: a few functions in `mini12864_port.h`. This repository uses `port/esp_idf/`; OpenTrickler may write one port on its own chip layer for all three of its chips. The core is also built on the PC, which proves nothing from a chip slipped into it.
- **The opt-outs are the same options everywhere:** `CONFIG_MINI12864_*` from Kconfig under ESP-IDF, or definitions before `mini12864_config.h` elsewhere: grey, the second buffer, the calibration page, LVGL.
- **What is not the driver's stays the app's:** the pins and the SPI bus (given to the port at the start), the knob (the app feeds its keys to the calibration page), the backlight, the fonts, and where the settings are stored.
- **Its README** is written for someone with none of our context: what the driver does, the interface, an import into a fresh ESP-IDF project and into OpenTrickler's build, the options, and a port's contract.

**How the unit shows it:** `gate2`, `gate3`, `menu` and `idle` pass pixel for pixel, every screen drawn through the driver; the lake photo and the pan look as they did in the probes, the owner at the glass; the refresh's CPU time and `present()`'s cost are measured and recorded; the owner calibrates on the page, and the values survive a restart; the core builds on the PC with no chip's headers; a fresh ESP-IDF project builds with the component copied in and nothing else.

### Every screen on LVGL, and OpenTrickler's menu system (gate 2)

- **LVGL 9.6.0, as OpenTrickler's,** in grey (`L8`), drawing straight into the driver's two buffers (`DIRECT`), its flush being `present()`. Its heap is its own, in internal RAM, sized by measurement as OpenTrickler's was.
- **The fonts without conversion:** a small LVGL font that reads the font files this repository already embeds (`scripts/bdf2font.py`'s), so LVGL draws the same pixels as today and the Chinese face needs no second copy. This answers ADR-001's reason for avoiding LVGL. OpenTrickler's `bdf2lvgl.py` stays its own; this font can go back with the driver if it is wanted there.
- **Wrapping stays ours:** `text_wrap` (Chinese, and closing punctuation never starting a line) gives LVGL lines, not paragraphs, so a message wraps as its mock-up does.
- **OpenTrickler's menu system, ported:** its navigator split into a framework (pages, rows, focus, the four keys, choices, cards, dialogs) and its own pages, and its LVGL view. The pager's menu (Wi-Fi and its card, Set up again and its dialog, Idle after, About, and the new Display) becomes pages of that framework. The split is made so OpenTrickler can take it back: the framework in a folder of its own, with nothing of the pager in it.
- **The list, a message, the hello, the set-up screen and the idle clock** become LVGL screens with the same layouts.
- **The mock-ups stay the design's source,** in `tools/ui_mock`, and LVGL must draw their pixels.

**How the unit shows it:** `gate2`, `gate3`, `menu` and `idle` pass unchanged, pixel for pixel against the mock-ups, now drawn by LVGL through the driver; LVGL's heap at its most and least free is recorded through every screen; the owner uses every screen.

### A figure that moves (gate 3)

Claude-chan keeps her drawing; grey brings her to life. Ideas for the mock-ups, the owner choosing:
- **She rises smoothly:** sub-pixel steps, eased, instead of the hello's 10 jumps of 200 ms; her edges soften while she moves and settle sharp.
- **A soft shadow** on the glass under her, growing as she lands.
- **The bubble fades in,** and the agent's name appears letter by letter.
- **A slow blink and a breath** while the hello holds: the eyelids half-way for a frame, a half-pixel rise and fall.
- **Asleep with the clock:** on the idle clock, a small dozing figure in a corner, a grey "z" drifting, woken by a page.

The mock-ups come first, as frame strips and a looping picture from `tools/ui_mock`, settled by the owner before anything is built (OpenTrickler's lesson).

**How the unit shows it:** the owner sees the chosen animation on the glass; it holds 60 refreshes a second, its drawing time recorded.

### Not in this ADR

- **Video and the ray caster** stay demos: the probes, rebuilt on the driver in gate 1, show they work.
- **The port to OpenTrickler** (the RP2040 and RP2350 ports, its menu on grey) is its own work there, later.
- **DOOM.**

## Built in three gates

Each approved, built and proven on the unit before the next, in the owner's order:
1. **The driver,** with its calibration, every current screen drawn through it unchanged.
2. **LVGL on every screen** and OpenTrickler's menu system.
3. **The figure,** mock-ups first.

Assumed, unless the owner says otherwise: built to product quality, not as a proof of concept, since it goes back to OpenTrickler; the probes' code and scripts are committed with this ADR as its evidence, and replaced by the driver's demos in gate 1.
