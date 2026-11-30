# mini12864: grey on the mini 12864

A driver for the mini 12864 (128 x 64 pixels, a UC1701 on SPI, a one-bit negative STN glass, as on 3D printers and
the OpenTrickler controller) that shows grey. The glass is slow and shows the average of what it is shown, so a pixel
lit in 3 of every 7 frames, the frames sent 60 times a second, looks 3/7 bright. The driver hides that: you draw
greys into a framebuffer and present it.

Made for the Open Messenger (its ADR-003), to go back to the OpenTrickler controller. GPLv3, as both.

## What it does

- **A framebuffer of grey:** 128 x 64 bytes, a byte a pixel, rows from the top, 0 black to 255 the glass at its
  brightest, as the eye sees it (LVGL's `L8`). Black and white are 0 and 255.
- **Present, then the refresh shows it.** `mini12864_present()` turns the picture once into the panel's 8 levels and
  its 7 frames, laid out in the panel's own page order. A refresh, 60 times a second, sends a frame by DMA, only the
  pages that changed: a few tens of microseconds of CPU.
- **Black and white costs nothing more.** A picture with only 0 and 255 is one frame: its changed pages are sent once,
  then nothing until the next picture.
- **Two ways to dither:** ordered (Bayer, `MINI12864_MOTION`) for anything that moves, since a pixel keeps its pattern
  while its grey stays; error diffusion (`MINI12864_STILL`) for a still picture, finer grain, but it crawls in motion.
- **Calibrated:** the panel's contrast (its voltage, 0 to 63) and a tone curve's gamma, set on a calibration page with
  a knob. The defaults, 61 and 1.6, were set on one unit.
- **The panel's state is the driver's:** contrast, the picture's way up, and the negative (the picture shown inverted,
  part of each present) are set through it, so no screen inherits another's.
- **Two buffers:** you draw while the refresh sends the last picture; a present waits only when the one before has not
  been taken yet, so an animation is paced by the refresh and never tears.
- **Snaps:** `mini12864_copy()` gives the picture as presented, for a screenshot or a test.

Measured on an ESP32-S3 at 160 MHz, SPI at 4 MHz (the Open Messenger's ADR-003 `progress.md`): a refresh 30 to 40 us
of CPU and 2.6 ms on the bus for a whole frame; a present 2.1 ms ordered, 4.4 ms diffused; a ray caster drawn live at
60 frames a second.

## Using it

```c
#include "mini12864.h"
#include "mini12864_draw.h"
#include "mini12864_esp_idf.h"

mini12864_esp_idf_config_t port = {
    .host = SPI2_HOST, .sck = GPIO_NUM_1, .mosi = GPIO_NUM_2, .cs = GPIO_NUM_41, .a0 = GPIO_NUM_4,
    .reset = GPIO_NUM_5, .clock_hz = 0, .task_priority = 8, .task_core = tskNO_AFFINITY,
};
ESP_ERROR_CHECK(mini12864_esp_idf_init(&port));
mini12864_init(NULL, false);                         // the defaults; the panel cleared to the glass

mini12864_draw_fill(MINI12864_GLASS);
mini12864_draw_rect(10, 10, 40, 20, 128);            // a grey box
mini12864_present(MINI12864_STILL);
```

`mini12864_draw.h` has pixels, rectangles, outlines, lines, circles, one-bit pictures in any grey and grey pictures;
or write `mini12864_framebuffer()` yourself. Call the drawing and `mini12864_present()` from one task.

What the driver leaves to you: the pins and the SPI bus (given to the port), the backlight, fonts, the knob (fed to the
calibration page as keys), and where the settings are stored (`mini12864_get_settings()` after the page keeps them;
`mini12864_init()` takes them at the start).

### The calibration page

```c
mini12864_calibrate_begin(&my_text);                 // your font: a draw and a width function
unsigned flags = mini12864_calibrate_draw();
mini12864_present(flags);
// on each knob event:
switch (mini12864_calibrate_key(MINI12864_KEY_CW)) {
    case MINI12864_CALIBRATE_OPEN: mini12864_present(mini12864_calibrate_draw()); break;
    case MINI12864_CALIBRATE_KEPT: /* store mini12864_get_settings() */ break;
    case MINI12864_CALIBRATE_UNDONE: break;          // the values as before the page
}
```

Its first step shows a circle one level off black and one a level off the glass, over the panel's own 8 levels: the
contrast is turned until both circles are just visible. Its second shows 8 greys evenly spaced through the tone curve:
the gamma is turned until the steps look even.

## Importing it

Copy this folder; it needs nothing else.

- **ESP-IDF:** into the project's `components/`; `REQUIRES mini12864` in the component that uses it. The options are in
  menuconfig, "mini12864". The ESP-IDF port (`port/esp_idf`) is on by default.
- **OpenTrickler** (its ADR-006): `CMakeLists.txt` calls `ot_module()` when the build has it, on every chip. Its port
  is OpenTrickler's to write on its chip layer (`chip_spi_write()` and the like), with `MINI12864_PORT_ESP_IDF` off.
  Give the options as definitions (below).
- **Anything else, the PC included:** `add_subdirectory()` it; it is a static library `mini12864` with CMake options
  `MINI12864_GREY` and the rest. `test/host` builds it with an emulated panel and checks what the refresh leaves on
  the panel: `powershell -File test\host\run_host_tests.ps1` (MSVC), or any C compiler through its `CMakeLists.txt`.

## Options

The same everywhere: `CONFIG_MINI12864_*` from Kconfig under ESP-IDF, else `MINI12864_*` defined as 1 or 0 before
`mini12864_config.h` (CMake options in a plain build).

| Option | Default | Off |
|---|---|---|
| `GREY` | on | one bit: a pixel lit from 128 up, its changed pages sent once; no refresh 60 times a second, 2 KB of frames instead of 14 KB |
| `DOUBLE_BUFFER` | on | no copy of the picture presented: a snap reads the buffer being drawn, and a picture presented again unchanged is converted again |
| `CALIBRATE` | on | no calibration page (it needs `GREY`) |
| `LVGL` | off | LVGL's display on the driver (`mini12864_lvgl.h`), needs LVGL 9 |
| `PORT_ESP_IDF` | on | (ESP-IDF only) the importer gives its own port |

Memory with everything on: two framebuffers and the levels (8 KB each), two sets of 7 frames (7 KB each, where the
port's DMA can read them).

## Writing a port

A port is one C file that defines the functions in `include/mini12864_port.h`, plus its own init for its pins:

| Function | Does |
|---|---|
| `mini12864_port_reset()` | the reset line low, high, then 6 ms |
| `mini12864_port_send(chunks, n)` | each chunk's bytes with A0 low (commands) or high (data), in order; returns when all are out, and may sleep meanwhile |
| `mini12864_port_alloc(size, dma)` | memory kept for good; `dma` for the frames the send reads |
| `mini12864_port_lock()`, `unlock()` | a mutex, held for microseconds |
| `mini12864_port_wait()`, `wake()` | a binary signal; `wait` returns after at most a refresh's period too |
| `mini12864_port_us()` | microseconds, for timings |
| `mini12864_port_start()` | calls `mini12864_refresh()` 60 times a second from a task of its own |

`port/esp_idf` sends by DMA with A0 set in the SPI driver's pre-transaction callback, CS by the peripheral, the
refresh in a task woken by an `esp_timer`. `test/host` has a port with no chip at all.

## The panel, as the driver drives it

- The UC1701's set-up is OpenTrickler's (u8g2's): bias 1/9, booster 4x, regulator ratio 0x23; the panel's own
  inversion is never used (a 1 is a lit pixel), so the negative is the driver's, done when a picture is presented.
- 60 frames a second: faster beat with the panel's own scan (160 to 190 drew distorted lines on the one unit tried).
- 7 frames a cycle (8 levels): 7 is prime, so every level's lit frames spread evenly; each pixel starts at its own
  place in the cycle (a Bayer matrix), so a grey area shimmers finely instead of pulsing.
