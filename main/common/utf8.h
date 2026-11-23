#ifndef UTF8_H_
#define UTF8_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * UTF-8 to code points. Bytes that are not UTF-8 (overlong, surrogates, cut short) become U+FFFD.
 *
 * @return the code points written, at most max.
 */
size_t utf8_decode(const char *utf8, size_t len, uint32_t *out, size_t max);

/**
 * Whether bytes are UTF-8.
 */
bool utf8_valid(const char *utf8, size_t len);

#endif  // UTF8_H_
