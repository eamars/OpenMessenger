#include "utf8.h"


// One UTF-8 sequence at *at: its code point, or 0 and false when it is not UTF-8 (overlong, surrogate, cut short)
static bool utf8_next(const uint8_t **at, const uint8_t *end, uint32_t *code) {
    const uint8_t *p = *at;
    uint8_t b = *p;
    int more;
    uint32_t c;
    uint32_t least;
    if (b < 0x80) {
        *code = b;
        *at = p + 1;
        return true;
    }
    if ((b & 0xe0) == 0xc0) {
        more = 1;
        c = b & 0x1f;
        least = 0x80;
    }
    else if ((b & 0xf0) == 0xe0) {
        more = 2;
        c = b & 0x0f;
        least = 0x800;
    }
    else if ((b & 0xf8) == 0xf0) {
        more = 3;
        c = b & 0x07;
        least = 0x10000;
    }
    else {
        *at = p + 1;
        return false;
    }
    if (end - p <= more) {
        *at = p + 1;
        return false;
    }
    for (int i = 1; i <= more; i += 1) {
        if ((p[i] & 0xc0) != 0x80) {
            *at = p + 1;
            return false;
        }
        c = (c << 6) | (p[i] & 0x3f);
    }
    *at = p + 1 + more;
    if (c < least || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff)) {
        return false;
    }
    *code = c;
    return true;
}


size_t utf8_decode(const char *utf8, size_t len, uint32_t *out, size_t max) {
    const uint8_t *at = (const uint8_t *) utf8;
    const uint8_t *end = at + len;
    size_t n = 0;
    while (at < end && n < max) {
        uint32_t code;
        out[n++] = utf8_next(&at, end, &code) ? code : 0xfffd;
    }
    return n;
}


bool utf8_valid(const char *utf8, size_t len) {
    const uint8_t *at = (const uint8_t *) utf8;
    const uint8_t *end = at + len;
    while (at < end) {
        uint32_t code;
        if (!utf8_next(&at, end, &code)) {
            return false;
        }
    }
    return true;
}
