#ifndef MINI12864_LVGL_H_
#define MINI12864_LVGL_H_

/*
 * LVGL's display on the driver (MINI12864_LVGL): LVGL 9 in L8, drawing straight into the driver's framebuffer
 * (LV_DISPLAY_RENDER_MODE_DIRECT), its flush a present. Call lv_init() first, and LVGL from the task that draws and
 * presents.
 *
 * Drawing into the framebuffer apart from LVGL (a demo, the calibration page) is fine: afterwards call
 * mini12864_lvgl_redraw(), so LVGL draws its whole screen again over it.
 */

#include "lvgl.h"

#include "mini12864_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The display, made once.
 *
 * @return LVGL's display, or NULL when LVGL could not make it.
 */
lv_display_t *mini12864_lvgl_create(void);

/**
 * How LVGL's frames are presented (mini12864_present()'s flags): MINI12864_MOTION at the start.
 */
void mini12864_lvgl_set_flags(unsigned flags);

/**
 * LVGL's whole screen marked to be drawn again, at its next refresh.
 */
void mini12864_lvgl_redraw(void);

/**
 * The present of the flushes since the last call, its wait for the refresh included, in microseconds: what of a frame's
 * time is not LVGL's. Read, it starts again from 0.
 */
uint32_t mini12864_lvgl_present_us(void);

#ifdef __cplusplus
}
#endif

#endif  // MINI12864_LVGL_H_
