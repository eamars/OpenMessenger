#ifndef CLOCK_H_
#define CLOCK_H_

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

/*
 * The clock (ADR-001): set by SNTP once the unit is on its network, in New Zealand time.
 */

/**
 * Start SNTP; it sets the clock whenever the network is there.
 */
esp_err_t clock_start(void);

/**
 * Seconds since 1970, or 0 while the clock is not set.
 */
int64_t clock_now(void);

/**
 * A message's time as the band shows it: "19:42" today, the weekday ("Mon") within the last six days, the date
 * ("21 Nov") before that; "" when it came before the clock was set, or the clock is not set.
 *
 * @param out at least 8 bytes.
 */
void clock_format(int64_t time, char *out, size_t size);

/**
 * The clock for the console: whether it is set, the local time, whether the NTP server answered.
 */
void clock_describe(char *out, size_t size);

#endif  // CLOCK_H_
