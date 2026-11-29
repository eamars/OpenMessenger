#ifndef CLOCK_FACE_H_
#define CLOCK_FACE_H_

#include <stdbool.h>
#include <stddef.h>

/*
 * The idle clock (ADR-002), drawn as tools/ui_mock/clock_12864.py draws it: the time in seven-segment digits, and
 * under it the date, the messages waiting and the Wi-Fi mark, or the brightness while the knob sets it. Shown on the
 * negative glass: a 1 in the frame is a lit pixel.
 */

#define CLOCK_FACE_LEVELS 10

/**
 * The clock.
 *
 * @param hhmm "21:47", " 7:05" (the hour's leading zero blank) or "--:--".
 * @param date "Sun 29 Nov", "" before the clock is set.
 * @param unread messages not read yet.
 * @param level the brightness being set, 1 to CLOCK_FACE_LEVELS, shown in place of the date; 0 for the date.
 */
void clock_face_draw(const char *hhmm, const char *date, size_t unread, bool joined, int level);

#endif  // CLOCK_FACE_H_
