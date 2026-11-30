#ifndef MINI12864_CONFIG_H_
#define MINI12864_CONFIG_H_

/*
 * The driver's options, one set everywhere. Under ESP-IDF they come from menuconfig (Kconfig, CONFIG_MINI12864_*);
 * elsewhere define them before this header (the build's -D flags), or take the defaults below. Each is 1 or 0.
 *
 *   MINI12864_GREY            grey by frame-rate control: 8 levels, the panel written 60 times a second while a
 *                             picture has grey. Off: one bit, a pixel lit from 128 up, its changed pages sent once.
 *   MINI12864_DOUBLE_BUFFER   a copy of the picture as presented, for snaps, apart from the one being drawn. Off: a
 *                             snap reads the buffer being drawn, which may be half drawn.
 *   MINI12864_CALIBRATE       the calibration page (mini12864_calibrate.h).
 *   MINI12864_LVGL            LVGL's display on the driver (mini12864_lvgl.h); needs LVGL 9.
 */

#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#ifndef MINI12864_GREY
#ifdef CONFIG_MINI12864_GREY
#define MINI12864_GREY 1
#else
#define MINI12864_GREY 0
#endif
#endif
#ifndef MINI12864_DOUBLE_BUFFER
#ifdef CONFIG_MINI12864_DOUBLE_BUFFER
#define MINI12864_DOUBLE_BUFFER 1
#else
#define MINI12864_DOUBLE_BUFFER 0
#endif
#endif
#ifndef MINI12864_CALIBRATE
#ifdef CONFIG_MINI12864_CALIBRATE
#define MINI12864_CALIBRATE 1
#else
#define MINI12864_CALIBRATE 0
#endif
#endif
#ifndef MINI12864_LVGL
#ifdef CONFIG_MINI12864_LVGL
#define MINI12864_LVGL 1
#else
#define MINI12864_LVGL 0
#endif
#endif
#endif  // ESP_PLATFORM

#ifndef MINI12864_GREY
#define MINI12864_GREY 1
#endif
#ifndef MINI12864_DOUBLE_BUFFER
#define MINI12864_DOUBLE_BUFFER 1
#endif
#ifndef MINI12864_CALIBRATE
#define MINI12864_CALIBRATE 1
#endif
#ifndef MINI12864_LVGL
#define MINI12864_LVGL 0
#endif

#if MINI12864_CALIBRATE && !MINI12864_GREY
#error "MINI12864_CALIBRATE needs MINI12864_GREY: the calibration page shows levels of grey"
#endif

#endif  // MINI12864_CONFIG_H_
