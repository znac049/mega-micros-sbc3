/*
 * Text status display on an SH1107 128x128 OLED (I2C), as used on SBC-3.
 *
 * The screen is 8 lines of 16 characters (MegaMono 8x16). Setting a line
 * only updates a buffer, so it's cheap and safe from any task, event
 * handler or the lwIP thread; a background task sends the changes to the
 * display a few times a second.
 *
 * If there's no display, oled_status_init() says so and every other call
 * quietly does nothing, so the firmware runs fine without one.
 */
#pragma once

#include <stdbool.h>
#include "esp_err.h"

#define OLED_LINES      8
#define OLED_COLUMNS    16

/* I2C address and panel offsets: the same values as Mega-DOS
 * (src/mega-dos/devices/sh1107.h). Override them before including this
 * file, or with -D, if your card differs. */
#ifndef OLED_I2C_ADDR
#define OLED_I2C_ADDR           0x3C
#endif
#ifndef OLED_DISPLAY_OFFSET
#define OLED_DISPLAY_OFFSET     0x60
#endif
#ifndef OLED_COLUMN_OFFSET
#define OLED_COLUMN_OFFSET      0x60
#endif

/* Find the display on the given pins and start it. Returns ESP_ERR_NOT_FOUND
 * if nothing answers at OLED_I2C_ADDR. */
esp_err_t oled_status_init(int sda_gpio, int scl_gpio);

/* Set a line (0-7). Longer text is cut off at 16 characters. */
void oled_status_line(int line, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

/* Blank one line. */
void oled_status_blank(int line);

/* Show a line in inverse video, e.g. as a title bar. */
void oled_status_inverse(int line, bool inverse);

/* Blank every line. */
void oled_status_clear(void);
