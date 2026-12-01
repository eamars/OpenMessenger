# ADR-007: Doom played with an Xbox controller

Status: **Built**, 2026-12-02, on the owner's word after playing it with the controller ("turning works now, feels better. You can close the ADR"); nothing left. Built and proven on the unit the same day it was approved, both gates in one sitting ([progress.md](progress.md)); what the unit taught on the way (Doom as the controller's GATT client itself, the data cache at 32 KB, the sticks as the mouse, the HUD over the game) is there. Decided 2026-12-02. Asked for by the owner after ADR-006 (2026-12-01): "the ADR for control over WiFi for DOOM, or any means of control. I want you to propose a solution." First drafted as a page served over Wi-Fi; rewritten the next day around a controller paired with the unit, at the owner's word, once they said they have an Xbox Wireless Controller (model 1914). Approved by the owner the same day ("Approve"), with both recommendations, after two lines were added at their question: the pairing is the unit's, and the controller in the pager is left for later.

## What we want

Doom played away from the PC's serial cable, with the feel of a game: walk, turn and fire at once, with sticks and triggers. The owner's Xbox controller pairs with the unit itself over Bluetooth: no PC, no phone, no network in between. The unit stays a pager first: every restart still comes back to the pager, and nothing of the pager changes.

## Owner's direction

1. (2026-12-01) Control over Wi-Fi, or any other means: the agent proposes.
2. (2026-12-02) The owner has an Xbox controller, model 1914, used today on the PC by USB without batteries. On the choice between pairing it with the unit and a page served over Wi-Fi: "Yes, rewrite it" around the controller.

## What we know

**How Doom is controlled today** (ADR-004, `doom/main`):
- **From the PC, over the CH343's serial port:** one line per key change, `key <down|up> <code>`, Doom's own codes, from `tools/doom_keys/doom_keys.py`. They go into one queue (`doom_port_key`, 64 deep), handed to the engine at each tic (`doom_port.c`).
- **On the unit:** the knob turns, its click fires, Back opens the menu; in Doom's menu the same three move, choose and leave (`doom_port_knob`, which picks by whether the menu is up). Enough to start a game, save and come home; no walking.
- So a controller only has to produce key changes into the same queue. The engine needs no change for that.
- **PrBoom's joystick is digital:** a stick pushed turns or walks at the key's speed, whatever how far (`joyxmove`, `g_game.c`). **Its mouse is analog:** the distance moved turns the player by as much (`mousex`, `g_game.c`). A stick turning smoothly is therefore the mouse's event, not the joystick's.

**The controller:**
- Model 1914 is the Xbox Wireless Controller of the Series X|S. It speaks Bluetooth LE, and has from the start; the Xbox One models needed a 2021 update for it.
- Over Bluetooth it runs on its own batteries (two AA, or the rechargeable pack); on USB it is a wired controller and its Bluetooth is not used. **The owner needs batteries in it.**
- It pairs when its pair button (on its top, by the USB port) is held until the Xbox logo flashes fast. It remembers one Bluetooth host, besides an Xbox console: paired with another computer or phone later, it forgets the unit.
- A library for Arduino pairs this controller with an ESP32 on NimBLE (asukiaaa's XboxSeriesXControllerESP32, by its README), so it is done elsewhere. Not tried here. Its report's layout (which byte is which stick and button) is read off the controller at its first pairing, from the HID descriptor it sends.

**The chip and ESP-IDF 6.1** (`C:\workspace\esp\frameworks\esp-idf-v6.1`):
- The ESP32-S3 has Bluetooth LE only, no Classic: the 1914 is the right kind of controller, a PlayStation or Switch pad would not be.
- ESP-IDF has a BLE HID host on NimBLE: `components/esp_hid` (`nimble_hidh.c`), with an example for the S3 (`examples/bluetooth/esp_hid_host`, `sdkconfig.ci.nimble`). NimBLE can keep its pairings in NVS (`BT_NIMBLE_NVS_PERSIST`); Doom shares the `nvs` partition with the pager, each in its own namespace.

**What Doom's firmware has to spare** (ADR-004's `progress.md`):
- Internal RAM at its least: **47.8 KB**, with PrBoom's zone in PSRAM. PSRAM is all used by the zone's cache, purged when something needs it.
- Doom spends the internal RAM a radio would take on a **64 KB data cache**. In the pager, a 64 KB data cache left Wi-Fi without the internal RAM it starts with (ADR-003), so the pager runs with 32 KB. What Bluetooth needs is not measured; it is a different stack from Wi-Fi.
- The timed demos run at **54.5 to 56.9 frames a second** uncapped, against Doom's 35: about 55% to spare. What a 32 KB data cache would cost Doom is not measured.

**Not known until it runs** (gate 1 measures them): whether Bluetooth starts in Doom's RAM with the 64 KB data cache, or needs it at 32 KB, and what either costs the frame rate; how often the controller reports (the connection's interval); whether the pairing holds through the trip to the pager and back.

## What we propose

### Pairing, without a screen

- **Doom starts Bluetooth at its own start** and looks for the controller it knows. Found, it connects; the HUD's message line says "Controller connected". The pager never starts Bluetooth.
- **To pair:** the owner holds the controller's pair button. Doom accepts the first gamepad it sees asking to pair, at any time while it runs, and keeps it in place of the one before. So a controller that was paired elsewhere since is paired again the same way, with no menu or step to learn.
- **Lost:** batteries out, the controller off or out of reach: every key it held is let go at once (otherwise the player walks on into the slime), the HUD says "Controller lost", and Doom looks for it again. The knob and the serial port play on meanwhile.
- **Kept through restarts:** the pairing in NVS, so Doom finds the controller again after a trip to the pager. The console's `pad` says the controller's state (connected, its name, the interval, its battery if it says, the last report); `pad forget` drops the pairing, for tests.
- Only gamepads are accepted (the HID descriptor says so); keyboards and others are ignored.
- **The pairing is the unit's, not Doom's alone.** It is kept in the `nvs` partition both firmwares share, and the unit's Bluetooth address comes from the chip, the same in both. So the pager could use the controller later without pairing it again (not tried: the pager starts no Bluetooth in this ADR).

### The controls

As Doom's own keys, into the same queue as the serial port's and the knob's. In the game:

| Control | Doom |
|---|---|
| Left stick | walk forward and back by how far it is pushed, up to Doom's walking speed; strafe left and right. As built: clicked in, run (pushed to the edge was the plan; too fast for the glass, the owner) |
| Right stick, sideways | turn by how far it is pushed (as built from the start: gate 2's turning came with gate 1) |
| Right trigger | fire |
| A | use (doors, switches) |
| Left and right bumpers | the previous and next weapon the player holds |
| View (the left of the two small buttons) | the map |
| Menu (the right one) | Doom's menu |

In Doom's menu and its questions: the left stick or the D-pad moves, A chooses, B goes back, and at a question A says yes and B no. Which the controller does is picked by whether the menu is up, as the knob's is. The Xbox button is the controller's own (on, off, pairing) and does nothing in Doom. The mapping is settled by the owner playing; this is the start.

### What it costs Doom

- **Memory:** NimBLE and the Bluetooth controller in internal RAM. Gate 1 tries the 64 KB data cache first and drops to 32 KB only if Bluetooth will not start, recording which.
- **Code:** `doom/main/doom_pad.c`: Bluetooth's start, the pairing, the report turned into keys, the keys let go when lost. The pager's code and its `sdkconfig` do not change; Doom's `sdkconfig.defaults` gains Bluetooth and NimBLE, each setting with its reason.

## Built in two gates

1. **The controller plays Doom.** Bluetooth in Doom, the pairing kept, the report read and mapped as keys (the right stick too), the keys let go when lost, `pad` on the console, the HUD's two messages.
   - *How the unit shows it:* `rc_run.py doom` passes as before with Bluetooth on: the three demos timed against today's 54.5 to 56.9, internal RAM and PSRAM at their least on every level. A new `rc_run.py pad`, with the owner at the unit and the controller in hand, as `setup` is: it asks them to pair, and checks that Doom paired; asks for each control in turn and checks the key Doom received; asks them to turn the controller off, and checks every key let go and "Controller lost"; on again, and times the reconnection; then Doom restarted through the pager and the controller found again without pairing. It records the interval and ends in its verdict.
   - **Verdict:** the demos at 35 frames a second or more, internal RAM never short, every control giving its key, nothing held after a loss, the controller found again after a restart. If Bluetooth does not fit, or costs the game its 35, the gate stops with the measurements and the owner decides.
2. **Turning by the stick.** The right stick as the mouse's event: the player turns as fast as the stick is pushed, with a dead zone at its centre. Its speed and dead zone, and the rest of the mapping, settled with the owner as they play.
   - *How the unit shows it:* `pad` reports the turn the stick gives; the owner plays E1M1 to its exit with the controller alone, and their word closes it.

## Questions for the owner

1. **Pairing by holding the controller's button, at any time, the newest kept?** Recommended: yes; there is nothing on the unit to learn. The cost: anyone near the unit with a controller in pairing mode takes it over, which at home does not matter.
2. **The controls above as the start?** Recommended: yes, as most games on Xbox have them, changed after you play.

## Not in this ADR

- **Wi-Fi in Doom** (this ADR's first draft): a page for the PC's keyboard and the phone, pages shown while playing, and the pager's API answering "Doom is running" instead of a timeout. Wi-Fi and Bluetooth together would need more RAM than either; the controller first.
- **The controller in the pager** (its screens and menu: the D-pad as the knob's turn, A as its click, B as Back, into the knob's queue). Wi-Fi and Bluetooth take turns on the chip's one radio, and the pager's Wi-Fi is what it is for; its RAM is already short beside Wi-Fi and LVGL (its data cache cut to 32 KB for Wi-Fi to start). It waits for a measurement of the two sharing the radio, which Wi-Fi in Doom (above) also needs.
- **Rumble** on damage and on firing (the controller takes it over Bluetooth): an idea once the controller plays.
- **The controller's battery on the HUD,** and its LED.
- Other controllers than the 1914 (others may work; none promised); the controller wired to the PC through `doom_keys.py`; multiplayer; sound.
