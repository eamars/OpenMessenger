"""
Doom's keys from this PC's keyboard to the unit (ADR-004). A small window: while it has the focus, each key pressed
and released is sent to Doom's console on the CH343's port as `key down <code>` and `key up <code>`, Doom's own codes
(doom/components/prboom/include/doomdef.h), so holding a key walks and every Doom key works as in the game.

    venv\\Scripts\\python tools\\doom_keys\\doom_keys.py --port COM15

Doom's keys: the arrows move and turn, Ctrl fires, Space opens doors, Shift runs, Alt strafes (or , and .), 1 to 7
pick a weapon, Tab shows the map, Esc the menu, Enter chooses, Y answers yes; letters pass through for the cheats.
Leaving the window lets go of every key, so none is left held.

The port is opened with DTR and RTS released: on the ESP32-S3-Pico they drive the chip's reset and boot pins.
Standard library only (tkinter), and pyserial from the venv.
"""
import argparse
import threading
import tkinter as tk

import serial

# Doom's codes (doomdef.h's KEYD_)
RIGHTARROW, LEFTARROW, UPARROW, DOWNARROW = 0xae, 0xac, 0xad, 0xaf
RCTRL, RSHIFT, RALT = 0x80 + 0x1d, 0x80 + 0x36, 0x80 + 0x38
F1 = 0x80 + 0x3b

# Tk's key names to Doom's codes; a printable character not here is sent as itself, lower case
KEYS = {
    "Up": UPARROW, "Down": DOWNARROW, "Left": LEFTARROW, "Right": RIGHTARROW,
    "Control_L": RCTRL, "Control_R": RCTRL, "Shift_L": RSHIFT, "Shift_R": RSHIFT,
    "Alt_L": RALT, "Alt_R": RALT, "space": 0x20, "Escape": 27, "Return": 13, "KP_Enter": 13, "Tab": 9,
    "BackSpace": 127, "Pause": 0xff, "minus": ord("-"), "equal": ord("="), "comma": ord(","), "period": ord("."),
    **{f"F{n}": F1 + n - 1 for n in range(1, 11)}, "F11": 0x80 + 0x57, "F12": 0x80 + 0x58,
}
# A release followed by a press of the same key within this many ms is the keyboard's own repeat, not a release
REPEAT_MS = 40


def doom_code(event):
    """Doom's code for a Tk key event, or None for a key Doom has no use for."""
    if event.keysym in KEYS:
        return KEYS[event.keysym]
    if len(event.keysym) == 1 and event.keysym.isprintable():
        return ord(event.keysym.lower())
    return None


class Keys:
    """The window, the port, and the keys held."""

    def __init__(self, port):
        self.port = serial.Serial()
        self.port.port = port
        self.port.baudrate = 115200
        self.port.timeout = 0.1
        self.port.dtr = False
        self.port.rts = False
        self.port.open()
        self.held = set()
        self.releasing = {}             # code -> the Tk `after` id of a release not yet sent
        self.running = True
        threading.Thread(target=self.drain, daemon=True).start()

        self.root = tk.Tk()
        self.root.title("Doom's keys")
        self.status = tk.StringVar(value=f"{port}: click here, then play")
        tk.Label(self.root, text=__doc__.split("\n\n")[2], justify="left", padx=12, pady=8,
                 wraplength=460).pack()
        tk.Label(self.root, textvariable=self.status, padx=12, pady=8).pack()
        self.root.bind("<KeyPress>", self.press)
        self.root.bind("<KeyRelease>", self.release)
        self.root.bind("<FocusOut>", lambda event: self.let_go())
        self.root.protocol("WM_DELETE_WINDOW", self.close)

    def drain(self):
        """The console's replies and Doom's log, read and dropped, so they never fill the port's buffer."""
        while self.running:
            try:
                self.port.read(4096)
            except serial.SerialException:
                return

    def send(self, down, code):
        self.port.write(f"key {'down' if down else 'up'} {code}\n".encode("ascii"))
        self.status.set(f"{'down' if down else 'up'} {code}   held: {len(self.held)}")

    def press(self, event):
        code = doom_code(event)
        if code is None:
            return "break"
        pending = self.releasing.pop(code, None)
        if pending is not None:
            self.root.after_cancel(pending)     # the keyboard's repeat: the key was never let go
        if code not in self.held:
            self.held.add(code)
            self.send(True, code)
        return "break"

    def release(self, event):
        code = doom_code(event)
        if code is None or code not in self.held:
            return "break"
        self.releasing[code] = self.root.after(REPEAT_MS, self.released, code)
        return "break"

    def released(self, code):
        self.releasing.pop(code, None)
        if code in self.held:
            self.held.discard(code)
            self.send(False, code)

    def let_go(self):
        for pending in self.releasing.values():
            self.root.after_cancel(pending)
        self.releasing.clear()
        for code in sorted(self.held):
            self.send(False, code)
        self.held.clear()

    def close(self):
        self.let_go()
        self.running = False
        self.port.close()
        self.root.destroy()

    def run(self):
        self.root.mainloop()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", required=True, help="the CH343's COM port (the console)")
    Keys(parser.parse_args().port).run()


if __name__ == "__main__":
    main()
