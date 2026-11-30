/*
    LVGL's display on the driver: L8 is the driver's framebuffer as it is (a byte a pixel, rows from the top, 0 black),
    so LVGL draws straight into it and its flush is a present. With one buffer in DIRECT mode LVGL draws only what it
    invalidated; the driver's own copy of the picture keeps the refresh away from a picture half drawn.
*/
#include "mini12864.h"
#include "mini12864_lvgl.h"

#include "mini12864_port.h"

static lv_display_t *lvgl_display;
static unsigned lvgl_flags = MINI12864_MOTION;
static uint32_t lvgl_present_us;


static void lvgl_flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels) {
    (void) area;
    (void) pixels;
    // A frame may be flushed in parts: presented once, whole, after its last
    if (lv_display_flush_is_last(display)) {
        uint32_t start = mini12864_port_us();
        mini12864_present(lvgl_flags);
        lvgl_present_us = mini12864_port_us() - start;
    }
    lv_display_flush_ready(display);
}


lv_display_t *mini12864_lvgl_create(void) {
    if (lvgl_display != NULL) {
        return lvgl_display;
    }
    lv_display_t *display = lv_display_create(MINI12864_WIDTH, MINI12864_HEIGHT);
    if (display == NULL) {
        return NULL;
    }
    lv_display_set_color_format(display, LV_COLOR_FORMAT_L8);
    lv_display_set_buffers(display, mini12864_framebuffer(), NULL, MINI12864_PIXELS, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(display, lvgl_flush);
    lvgl_display = display;
    return display;
}


void mini12864_lvgl_set_flags(unsigned flags) {
    lvgl_flags = flags;
}


void mini12864_lvgl_redraw(void) {
    if (lvgl_display != NULL) {
        lv_obj_invalidate(lv_display_get_screen_active(lvgl_display));
    }
}


uint32_t mini12864_lvgl_present_us(void) {
    uint32_t us = lvgl_present_us;
    lvgl_present_us = 0;
    return us;
}
