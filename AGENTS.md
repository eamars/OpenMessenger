# Working on this repository

Firmware for the Open Messenger: a pager on which AI agents post messages, shown on a mini 12864 with a knob. A Waveshare ESP32-S3-Pico in the Pico socket of the OpenTrickler controller board (see [README](README.md) and the [technical brief](docs/technical_brief.md)). This page is for anyone, person or agent, about to change it.

**Where it stands (2026-12-02):** [ADR-001](docs/developments_plans/ADR-001-pager/README.md), the pager, is Built: the board, the screens and the store, Wi-Fi with its set-up and QR code, the API, the clock, and the skill agents page the owner with. [ADR-002](docs/developments_plans/ADR-002-idle_and_menu/README.md) is Built: the menu from the list's title (Wi-Fi, Idle after, About, in OpenTrickler's faces) and the idle clock. [ADR-003](docs/developments_plans/ADR-003-grey_driver/README.md) is Built: grey on the panel through a driver component other projects import (`components/mini12864`, gate 1, with its calibration page under the menu's Display), every screen on LVGL 9.6.0 with OpenTrickler's menu system (`components/menu12864`, gate 2), and the hello animated in grey (gate 3). Its demos (`demo`, `clip` and `display` on the console, `tools/grey_probe/`) are on the unit. [ADR-004](docs/developments_plans/ADR-004-doom/README.md) is Built: DOOM beside the pager, a second firmware (`doom/`) in the second app slot with the shareware WAD, started from the menu's Doom row, every restart back to the pager; `rc_run.py doom` and `menu` prove it. [ADR-005](docs/developments_plans/ADR-005-colour_fields/README.md), colour by lighting the backlight red, green and blue in turn, is Stopped: the glass fuses the colours at 60 fields a second and flickers below; a whole-glass tint still works. [ADR-006](docs/developments_plans/ADR-006-doom_tints/README.md) is Built: Doom's flashes (damage red, pick-up gold, the radiation suit's green) light the backlight in Doom's own colours, the picture keeping its greys; `rc_run.py doom` proves it. [ADR-007](docs/developments_plans/ADR-007-doom_remote/README.md) is Built: Doom played with the owner's Xbox Wireless Controller over Bluetooth LE (`doom/main/doom_pad.c`, Doom its GATT client itself), paired by the controller's own button and kept through restarts; the HUD drawn over the game at a 30% shade; `rc_run.py pad` proves it with a person holding the controller. The backlight's WS2812 takes RGB, the knob's GRB (`components/board`). Agents post to `http://om-<id>.local/api/v1/messages`; `GET /api/v1` says how.

## Build, flash

- **Build:** ESP-IDF v6.1, the same as the Open Weapon Mount Computer's. On the owner's PC it is in `C:\workspace\esp`; `. .\scripts\idf_env.ps1` puts it on the path of a PowerShell session (it fixes the Python env that `export.ps1` would otherwise miss). Then `idf.py build`, and `idf.py -p <port> flash`.
  - `sdkconfig` is generated and not tracked. Change `sdkconfig.defaults` (the target) or `sdkconfig.defaults.esp32s3` (everything else), then delete `sdkconfig` and run `idf.py reconfigure` twice (the first misses LVGL for `components/mini12864`, whose need of it is a Kconfig option the component manager reads before Kconfig has run). Compare the old and new `sdkconfig`: only the change you meant should appear.
  - `main/` is built by a recursive glob: after adding or removing a source file, run `idf.py reconfigure`.
  - Once a managed component is added, `dependencies.lock` is tracked; a build must not change it.
- **Two COM ports on one USB-C:** the ESP32-S3's own USB (Espressif 303A:1001; COM14 on the owner's PC) for `idf.py -p <port> flash`, and the CH343 (1A86:55D3; COM15) for the console. Find them with `Get-CimInstance Win32_PnPEntity | Where-Object Name -match 'COM'`. Flashing resets the unit; `rc_run.py` opens the console with DTR and RTS released, which does not.
- **Doom's firmware (ADR-004):** its own project in `doom/`, beside the pager in the second app slot. `.\scripts\flash_doom.ps1 -Port <ESP32-S3's port> [-Wad doom\wad\doom1.wad]` builds it and writes `ota_1` (and the game's data into `wad`) by partition name, never touching the pager. The pager's console `doom`, or its menu, starts it; every restart from Doom comes back to the pager. The WAD is not in git (`*.wad`): the shareware `doom1.wad` v1.9 (MD5 `f0cefca49926d00903cf57551d901abe`, Debian's `doom-wad-shareware`).
- **Host tools:** Python from the venv at the repo root (`venv/`, built from `requirements.txt`). Never a second venv.

## Where code goes

`main/` is in folders by role, as the Open Weapon Mount Computer's:

| Folder | What belongs there |
|---|---|
| `app/` | `app_main`: start-up order and wiring. `app_cfg.h`: task sizes, priorities and periods |
| `common/` | Helpers with no UI: UTF-8 (`utf8`), the unit's id (`unit_id`) |
| `services/` | Each owns its state, and starts without the UI: the message store (`message_store`, the `messages` partition), Wi-Fi and its set-up (`wifi`), the HTTP API (`api`; its server shared with the set-up's endpoints), the clock (`clock`), Doom's firmware in the second slot (`doom_slot`) |
| `ui/` | The UI task and its flow (`ui`), its settings in NVS (`ui_settings`), the pager's screens (`views`, ported from `tools/ui_mock/pager_12864.py`), the menu's pages (`pages`, tables on `components/menu12864`, drawn as `menu_12864.py` draws them), the idle clock (`clock_face`, from `clock_12864.py`), text and wrapping (`text`), the fonts (`font`, blobs made from `fonts/*.bdf` at build time by `scripts/bdf2font.py`), the screens' drawing as LVGL objects on the driver, our fonts read by LVGL, and its glass (`frame`), Claude-chan (`figure`) |
| `tools/` | Console commands for device tests, and the driver's demos (`grey_demo`) |
| `components/board/` | Bring-up of the board, shared by the pager and Doom (ADR-004): the motors held off, the display (the driver given its pins) and its calibration in NVS (`display_settings`), the knob and Back, the LEDs. `board_cfg.h`: the pins, each named by the Pico GP the controller board wires it to |
| `doom/` | Doom's firmware (ADR-004), its own ESP-IDF project: `components/prboom` the engine as esp32-doom carried it (changes marked "Open Messenger (ADR-004)"; its warnings off), `main` the layer under it (the mapped WAD, the picture to grey, the console) |
| `components/mini12864/` | The panel's grey driver (ADR-003): a component other projects import by copying the folder, so nothing of the pager goes in it. Its README says how it works; `test/host` builds its core on the PC |
| `components/menu12864/` | OpenTrickler's menu system (ADR-003): a navigator and its LVGL view, kept free of the pager so OpenTrickler can take it back |

**The boundary between services and the UI:** a service never draws and never includes anything from `ui/`, `tools/` or `components/board`. It posts an event the UI takes, or calls a listener the UI registers. Only the UI task draws.

**Settings in NVS:** each module stores one struct in its own namespace, with a CRC. The struct's layout is the stored format: changing it resets that module's settings on every unit, so never change one without saying so in the ADR.

**The pin map:** the ESP32-S3-Pico's GPIO numbers are not the Pico's. A pin is added to `board_cfg.h` by its Pico GP (OpenTrickler's `targets/raspberrypi_pico_w_config.h`) and the brief's table, never by the Pico's number.

**A screen changes in the mock first.** `views.c` is a port of `pager_12864.py` (its grid, wrapping and Python's half-to-even rounding), `components/menu12864`'s view of `menu_12864.py`, `clock_face.c` of `clock_12864.py`, so `rc_run.py` can compare them pixel for pixel: change both together, or its runs fail.

**Warnings:** keep the build free of compiler warnings from `main/` and `components/`.

**Style:** the skills in `.agents/skills`:
- `c-style` for all C;
- `embedded-ui-design` for anything on the screen; mock-ups first, with `tools/ui_mock`;
- `esp32-debug` for work on a unit;
- `python-venv` for host tools;
- `page-owner` to page the owner on their unit (below).

## Screens without a unit

`venv\Scripts\python tools\ui_mock\pager_12864.py` draws the pager's screens with the unit's own fonts at the panel's 128 x 64 onto one sheet (`docs/developments_plans/ADR-001-pager/mockups/pager_12864.png`); `menu_12864.py` the menu's pages and `clock_12864.py` the idle clock (`docs/developments_plans/ADR-002-idle_and_menu/mockups/`). `tools\ui_mock\panel.py glyphs <font> <characters>` prints a font's glyphs. The panel code came from the OpenTrickler firmware's `tools/ui_mock`.

## Proving a change on a unit

Changes are proven on a real unit, not only built.
- **No contact with the hardware** (flashing, the serial port) until the owner says the unit is on the bench. Ask again in every new session.
- **`tools/remote_control/rc_run.py --port <CH343's port>`** (the venv's Python) drives the console, keeps each session in `logs/rc/` (not tracked), and ends with `VERDICT PASS` or `VERDICT FAIL <reasons>`:
  - `send <command>...`: commands and their replies (`help` lists them: `state`, `press <cw|ccw|click|back> [n]`, `snap`, `post <from> <text>`, `messages [clear]`, `torn`, `test <0|1>`, `idle [s]`, `wifi [reset]`, `clock`, `flip <0|1>`, `led <RRGGBB>...`, `pins`, `display [contrast <n>] [gamma <n>]`, `demo <s> <levels|picture|clip|ray>`, `clip`, `restart`, `doom`);
  - `snap`: the screen as a PNG, with what the unit says it shows (`@screen`);
  - `gate1`: on the test screen (`test 1`), presses of every kind, each state checked and each snap compared with `tools/ui_mock/test_12864.py`'s picture pixel for pixel;
  - `gate2`: **erases the unit's messages**, then the pager's flow, its limits, a restart, the 64 kept and a torn write, every screen compared with `tools/ui_mock/pager_12864.py`'s picture of what the unit says it shows, pixel for pixel. About two and a half minutes;
  - `gate3`: the unit set up and on this PC's network: the API over HTTP, every refusal, the screen's PNG, the message's time, the title, the menu, the Wi-Fi card and the confirmation (cancelled), a restart; every screen against its mock. It does not set the unit up again: that needs a phone;
  - `menu`: every page of the menu, each turn and click against `menu_12864.py`'s picture; "Idle after" changed, kept through a restart and set back. About a minute;
  - `doom`: Doom beside the pager (ADR-004), from the pager's console: into Doom until it draws, the WAD's three demos timed, E1M1 to E1M9 entered (frame rate and memory recorded), Doom's menu, Doom's HUD against `tools/ui_mock/doom_12864.py` on every level, Doom's menus as text against the same mock and walked by the knob (a save in three clicks), each flash's backlight tint against the WAD's palettes (ADR-006), a walk and shots by keys and by a terminal, a save loaded after a trip through the pager, out of Doom and back in by the knob alone (the menu's Doom row), `quit` and a forced crash each back to the pager with its messages kept. About six minutes. Doom's own console takes `key <down|up> <code>`, `press`, `stats` (with the palette and the backlight), `flash <damage|bonus|suit> <tics>`, `snap` (with `@hud` and `@menu`), `warp <e> <m>`, `timedemo <1-3>`, `save <0-7>`, `load <0-7>`, `term`, `quit`, `crash`, `shade <0-100>` (the game darkened under the HUD), and the controller's `pad`, `pad seen`, `pad forget`, `pad watch <0|1>`. To play from this PC: `venv\Scripts\python tools\doom_keys\doom_keys.py --port <CH343's port>`;
  - `pad`: Doom's Xbox controller (ADR-007), with a person holding it, as `setup`: into Doom, the pairing dropped and made again by the pair button, each control asked for in turn and the key Doom received checked, both sticks' walk and turn, the controller lost with the trigger held (every key let go), on again, a trip through the pager. About five minutes, most of it the person's. The controller needs batteries;
  - `demos`: the driver's demos, each timed: the 8 levels, the ray caster, a clip and a photo when one was sent (`tools/grey_probe`), the screen drawn again after them. Half a minute;
  - `idle`: the idle clock, the unit on this PC's network: "Idle after" timed, the clock and the API's PNG against `clock_12864.py`'s picture, every level of the LEDs, waking by a click, Back and a post, "Never", a restart; the settings set back. About four minutes. `gate2` and `gate3` set "Idle after" to never while they run;
  - `setup <s>`: a set-up a person does with the app, followed: the set-up screen against its mock, the Wi-Fi and provisioning log lines with their reasons, until the unit has joined. Start it before the person starts;
  - `watch <s>`: the state every half second while a person uses the knob;
  - `look [--photo <picture>]`: what only an eye can judge in grey (ADR-003), shown in turn, what to look for printed before each: the 8 levels, a photo and a pan over it, the ray caster, the hello twice (two messages posted), the Display page. About two minutes.
- **The console shares its port with the log.** Each reply line is written whole by one call; never build one from several `printf`s (another task's log lands between them). The Wi-Fi library writes its own log lines in two pieces, so a reply can follow `I (n) wifi:` on a line: `rc_run.py` reads a reply from its tag.
- **A snap is the picture presented to the driver** (one bit as `mono_rows`, with grey as `grey8`, a byte a pixel), not what the glass shows: the backlight, the contrast, how the greys look, the picture's way up and the idle clock's negative glass are checked by a person at the unit. That each pixel is lit in its level's share of frames is checked on the PC (`components/mini12864/test/host`).

## Paging the owner

The owner has one of these units on their desk. Page them with it, by the skill `page-owner` (`.agents/skills/page-owner`), when your work reaches something they must see or act on while they may be away: a run of `gate2` or `gate3` finished (its verdict), you are blocked on their decision or a hand at the unit, or the unit will not come back. Not for progress. The skill has the request, what a good page says on this screen, and what to do when the pager does not answer.

The skill is self-contained: another project's agents use it by copying the folder into their own skills.

## Decisions and ADRs

Work is planned and recorded as architecture decision records in [docs/developments_plans](docs/developments_plans/README.md). The process is in that README. The parts that trip people up:
- **Approval first:** an ADR is approved by the owner before work starts.
- **One at a time:** one ADR is open at a time; a functional change and a dependency update are never mixed in one.
- **Stage gates, not small ADRs:** a large ADR is built in gates inside it, each approved and proven on its own.
- **Plain form:** plain words. What we want, the owner's direction, what we know (measured or checked in the code), what we do, how the unit shows it works. `progress.md` records what was built and measured.
- **Close before the PR:** an ADR is closed (Built, in its README, its progress and the index) in its branch before its PR is opened.

## Do not

- **Do not turn a motor.** The board's two stepper drivers are still on it; their enable lines are held high (off).
- **Do not drive GPIO10.** It sits where a Pico has ADC_VREF (header pin 35).
- **Do not enable flash encryption.** This is an open-source project.
- **Do not edit the fonts.** They are copied unchanged from their sources (`fonts/README.md`); a face to try is added as its own file.
