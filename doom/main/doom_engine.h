#ifndef DOOM_ENGINE_H_
#define DOOM_ENGINE_H_

/*
 * Included after every ESP-IDF and C library header of a file, and before PrBoom's (ADR-004). PrBoom's doomtype.h
 * declares its own `boolean` as `enum {false, true}`; <stdbool.h> has made both words macros by then. They are handed
 * back to PrBoom here: the values are the same, 0 and 1, so the file's own `bool` code reads as before.
 */
#undef true
#undef false

#endif  // DOOM_ENGINE_H_
