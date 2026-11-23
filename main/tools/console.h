#ifndef CONSOLE_H_
#define CONSOLE_H_

#include "esp_err.h"

/**
 * Start the console on the USB port's UART (the ESP32-S3-Pico's CH343): one command a line, each answered by lines
 * starting with '@', the last `@ok` or `@err <why>`. Everything else on the port is the firmware's log. `help` lists
 * the commands.
 */
esp_err_t console_start(void);

#endif  // CONSOLE_H_
