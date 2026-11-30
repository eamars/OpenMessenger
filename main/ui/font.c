#include <string.h>

#include "esp_log.h"

#include "font.h"

#define TAG "Font"

#define FONT_INDEX_ENTRY 16

// Made from fonts/*.bdf at build time (main/CMakeLists.txt, scripts/bdf2font.py)
extern const uint8_t font_body_start[] asm("_binary_font_body_bin_start");
extern const uint8_t font_small_start[] asm("_binary_font_small_bin_start");
extern const uint8_t font_menu_start[] asm("_binary_font_menu_bin_start");
extern const uint8_t font_menu_bold_start[] asm("_binary_font_menu_bold_bin_start");

font_t font_body;
font_t font_small;
font_t font_menu;
font_t font_menu_bold;


static uint32_t font_u32(const uint8_t *at) {
    return (uint32_t) at[0] | ((uint32_t) at[1] << 8) | ((uint32_t) at[2] << 16) | ((uint32_t) at[3] << 24);
}


static void font_entry(const font_t *font, uint32_t idx, font_glyph_t *glyph) {
    const uint8_t *entry = font->index + (size_t) idx * FONT_INDEX_ENTRY;
    glyph->bits = font->bitmaps + font_u32(entry + 4);
    glyph->dx = entry[8];
    glyph->w = entry[9];
    glyph->h = entry[10];
    glyph->xoff = (int8_t) entry[11];
    glyph->yoff = (int8_t) entry[12];
}


static esp_err_t font_open(font_t *font, const uint8_t *blob, const char *name) {
    if (memcmp(blob, "OMF1", 4) != 0) {
        ESP_LOGE(TAG, "%s: not a font blob", name);
        return ESP_ERR_INVALID_STATE;
    }
    font->count = font_u32(blob + 4);
    font->index = blob + 8;
    font->bitmaps = font->index + (size_t) font->count * FONT_INDEX_ENTRY;
    font->fallback = NULL;
    if (!font_glyph(font, '0', &font->zero)) {
        ESP_LOGE(TAG, "%s: no \"0\"", name);
        return ESP_ERR_INVALID_STATE;
    }
    ESP_LOGI(TAG, "%s: %lu glyphs", name, (unsigned long) font->count);
    return ESP_OK;
}


esp_err_t font_init(void) {
    esp_err_t err = font_open(&font_body, font_body_start, "body");
    if (err == ESP_OK) {
        err = font_open(&font_small, font_small_start, "small");
    }
    if (err == ESP_OK) {
        err = font_open(&font_menu, font_menu_start, "menu");
    }
    if (err == ESP_OK) {
        err = font_open(&font_menu_bold, font_menu_bold_start, "menu bold");
    }
    font_menu.fallback = &font_small;
    font_menu_bold.fallback = &font_small;
    return err;
}


static bool font_lookup(const font_t *font, uint32_t code, font_glyph_t *glyph) {
    uint32_t lo = 0;
    uint32_t hi = font->count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        uint32_t at = font_u32(font->index + (size_t) mid * FONT_INDEX_ENTRY);
        if (at == code) {
            font_entry(font, mid, glyph);
            return true;
        }
        if (at < code) {
            lo = mid + 1;
        }
        else {
            hi = mid;
        }
    }
    if (font->fallback != NULL && font_lookup(font->fallback, code, glyph)) {
        return true;
    }
    *glyph = font->zero;
    glyph->bits = NULL;         // drawn as the box's outline
    return false;
}


// A glyph looked up once: a screen asks for a glyph several times (its width, its wrap, its clip, LVGL's size of the
// label and its drawing), and each lookup is a binary search through the font's index in flash
#define FONT_CACHE 256

typedef struct {
    const font_t *font;
    uint32_t code;
    bool found;
    font_glyph_t glyph;
} font_cached_t;

static font_cached_t font_cache[FONT_CACHE];


bool font_glyph(const font_t *font, uint32_t code, font_glyph_t *glyph) {
    font_cached_t *cached = &font_cache[(code * 2654435761u ^ (uint32_t) (uintptr_t) font) % FONT_CACHE];
    if (cached->font != font || cached->code != code) {
        cached->found = font_lookup(font, code, &cached->glyph);
        cached->font = font;
        cached->code = code;
    }
    *glyph = cached->glyph;
    return cached->found;
}
