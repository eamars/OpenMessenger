#ifndef APP_CFG_H_
#define APP_CFG_H_

// Task sizes, priorities and periods, in one place (ADR-001)

// The UI: the one task that draws. Above the console, so a press is drawn before the console answers
// LVGL draws in it (ADR-003, gate 2)
#define UI_TASK_STACK 10240
#define UI_TASK_PRIORITY 5
// Knob events and new messages waiting for the UI; a burst of turns larger than this is dropped and counted
#define UI_QUEUE_LENGTH 32
// Hellos waiting to play (ADR-001): more are dropped, their messages kept unread, so a runaway sender cannot hold the
// screen
#define UI_HELLOS_WAITING 8
// Lines of a message, rows of the list a screen at most (the grid gives 4)
#define UI_LINES_MAX 6

// The panel's refresh (components/mini12864, ADR-003): above the UI, so a frame of grey is never late for drawing
#define DISPLAY_TASK_PRIORITY 8

// Wi-Fi's task (ADR-001, gate 3): it calls esp_wifi_* and the provisioning manager, which write NVS
#define WIFI_TASK_STACK 4096
#define WIFI_TASK_PRIORITY 4

// The HTTP server's task: a post's JSON is parsed in it (cJSON, its nodes on the heap)
#define API_TASK_STACK 6144

// The test console on the USB port's UART
#define CONSOLE_TASK_STACK 6144
#define CONSOLE_TASK_PRIORITY 3

// The panel turned 180 degrees at the start; a stored setting when a unit needs one
#define APP_DISPLAY_FLIPPED false

// The whole UI shown bright, dark on the lit glass, by the panel's own inversion: the frame and its snaps keep a 1 as
// ink. The owner, 2026-11-23: Claude-chan looks strange the other way (she was drawn for OpenTrickler's hello, which
// is always bright)
#define APP_DISPLAY_BRIGHT true

// The LEDs at the start, as OpenTrickler's defaults: the backlight white, the knob's LEDs a dull white
#define APP_BACKLIGHT_COLOUR 0xffffff
#define APP_KNOB_LED_COLOUR 0x0f0f0f

// The idle clock (ADR-002): the pager goes idle after a minute untouched by default ("Idle after" in the menu); the
// clock's brightness at the start, a level of ten (ui.c's levels), until the knob sets it
#define APP_IDLE_AFTER_S 60
#define APP_CLOCK_LEVEL 5

#endif  // APP_CFG_H_
