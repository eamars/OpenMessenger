# ADR-007: progress

Approved 2026-12-02 ("Approve", with both recommendations). Both gates built and proven on the unit the same day, in one sitting with the owner holding the controller; closed Built on the owner's word after playing ("Paired, turning works now, feels better. You can close the ADR").

## What was built

- `doom/main/doom_pad.c`: Bluetooth LE on NimBLE, started after Doom's own memory is in place. It scans for the controller it knows, or any gamepad asking to pair (its appearance, the HID service, or a name of "Xbox..."), in its advertisement or its scan response. It connects, pairs ("just works", Secure Connections, bonded), keeps the newest pairing in NVS and drops the others. Then, as a GATT client of its own, it reads the HID information and the report map, reads each report's reference and turns the input report's notifications on, and reads the battery once. The report (id 1, 16 bytes) is read on NimBLE's task; the game's task turns it into Doom's keys and the mouse's movement at each tic. When the controller is lost, every key it held is let go at the next tic.
- The controls as built: the left stick walks forward and back by how far it is pushed (up to Doom's walking speed, 25 a tic; running, 50, while it is clicked in) and strafes as keys; the right stick turns by the square of its push past a 12% dead zone, up to 960 units of angle a tic. The right trigger fires, A uses, B goes back, the bumpers step through the weapons held, View shows the map, Menu opens Doom's menu. In a menu the left stick or the D-pad moves, A chooses and says yes, B goes back and says no.
- PrBoom changed in two places, marked "Open Messenger (ADR-007)": `g_game.c` turns and moves the player by the mouse again, as vanilla Doom does (esp32-doom summed the mouse but cut the lines that use it); `m_misc.c` makes the view take the whole screen (`screenblocks` 11).
- The HUD and Doom's messages are drawn over the game, darkened under them by a shade, 30% by default (the owner, after trying 0% and 50% at the glass). Doom's console takes `shade <0-100>`. The mock (`tools/ui_mock/doom_12864.py`) draws the same; `rc_run.py` compares the HUD's ink with it.
- Doom's console: `pad` (the controller's state in one line), `pad seen` (what the scan heard), `pad forget`, `pad watch <0|1>` (each key the controller presses or lets go, `@padkey`).
- `rc_run.py pad`: the controller's run, with a person holding it: pairing, every control in the game and in the menu, both sticks' walk and turn, the controller lost while the trigger is held, on again, and a trip through the pager.

## What the unit taught

- **ESP-IDF 6.1's HID host on NimBLE does not drive this controller.** It never subscribed to the input report: its walk of the HID service never reads the report map and never makes a report for a report characteristic (the branch is unreachable), and it stalled after turning on the battery's notifications. It also needed the GATT server and the peripheral role turned on. Doom is the controller's GATT client itself instead, in about 200 lines, and neither is turned on.
- **The controller waits for the report map.** With its input report subscribed but its report map not read, it kept blinking as if pairing (the owner saw it) and stopped reporting after its first 35 reports. Read as every HID host reads it, the reports flow: about 1,800 in a minute while the sticks moved, at a 15 ms interval.
- **The scan must keep every advertisement.** With duplicates filtered, a controller already heard once was never heard again when its pair button was held.
- **Bluetooth takes about 80 KB of internal RAM,** and leaves no block of 32 KB. Doom quit at once three ways before it ran: no room for its task's stack, then its frame not allocated, then both. Doom's stack and its frame are now static (reserved when the firmware is linked), so Bluetooth only takes what is left; and the data cache is 32 KB, not 64.
- **The keys printed for the run must be flushed** (`@padkey`): a printf from the game's task otherwise waits in the buffer.

## Measured on the unit (2026-12-02)

| | |
|---|---|
| `rc_run.py doom` with Bluetooth on, the data cache at 32 KB | PASS: every level E1M1 to E1M9 at 34.9 to 35.0 frames a second; the timed demos uncapped at 54.4, 54.1, 52.0 (ADR-004: 56.9, 56.9, 54.5); every flash's tint as before |
| Internal RAM at its least, in the `doom` run | 18.4 KB (ADR-004: 47.8 KB) |
| Pairing, the pair button held | 2.3 to 26.9 s, depending on when the button was held |
| The connection's interval | 15 ms once subscribed (50 ms while pairing) |
| Reports while the sticks move | about 30 a second |
| Doom quit to the pager and entered again | the controller found again 4.9 s after `doom`, its pairing kept, without pairing |

## What was not proven by a run

`rc_run.py pad` did not complete on the unit: its first runs met the faults above, and the owner then played and closed the ADR. Proven by hand or by the console instead: pairing, the reports, both sticks walking and turning (the owner, playing), the pairing kept through the pager. Not proven: that every key is let go when the controller is lost mid-press, and the "Controller connected" and "Controller lost" messages. `rc_run.py pad` checks both whenever it is next run.

The mock-up sheet `ADR-004-doom/mockups/doom_12864.png` still shows ADR-004's frames, with Doom's status bar under the HUD: its frames were snapped with the bar on. Drawn again from new frames when the HUD's mock next changes.
