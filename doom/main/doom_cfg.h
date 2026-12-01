#ifndef DOOM_CFG_H_
#define DOOM_CFG_H_

// Doom's firmware (ADR-004): task sizes, priorities and the LEDs, in one place, as the pager's app_cfg.h

// PrBoom's loop, alone on core 1: the renderer, the game and the conversion to grey. Its stack in internal RAM
#define DOOM_TASK_STACK 32768
#define DOOM_TASK_PRIORITY 5
#define DOOM_TASK_CORE 1

// The panel's refresh (components/mini12864): above everything that draws, on core 0 with the console
#define DOOM_DISPLAY_TASK_PRIORITY 8

// The console on the CH343's UART: keys from the PC and test commands
#define DOOM_CONSOLE_TASK_STACK 6144
#define DOOM_CONSOLE_TASK_PRIORITY 6

// Key changes waiting for the game's next tic: a burst larger than this is dropped and counted
#define DOOM_KEY_QUEUE_LENGTH 64

// The Xbox controller over Bluetooth LE (ADR-007): the task that looks for it and connects, on core 0 with the
// console; the HID host's event task, which reads its reports; the pairings NVS keeps (one is kept, the newest)
#define DOOM_PAD_TASK_STACK 4096
#define DOOM_PAD_TASK_PRIORITY 4
#define DOOM_PAD_TASK_CORE 0
#define DOOM_PAD_EVENT_STACK 4096
#define DOOM_PAD_BONDS_MAX 4

// The LEDs as the pager's: the backlight white, the knob's LEDs a dull white
#define DOOM_BACKLIGHT_COLOUR 0xffffff
#define DOOM_KNOB_LED_COLOUR 0x0f0f0f

#endif  // DOOM_CFG_H_
