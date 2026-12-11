/* SPDX-License-Identifier: GPL-2.0-or-later */

/*
 * The screen showpcx draws on: 640 x 480 in 16 colours (acrtc.c, the
 * ACRTC-3 card).
 */

#ifndef SHOWPCX_SCREEN_H
#define SHOWPCX_SCREEN_H

#include <stdint.h>

#include "pcx.h"

#define SCREEN_WIDTH    640
#define SCREEN_HEIGHT   480

/*
 * Take the screen from the console (it keeps its text), and load the
 * palette (16 colours, 0-255). NULL, or what went wrong.
 */
const char *screen_begin(const PaletteEntry palette[16]);

/*
 * The next of the SCREEN_HEIGHT lines, top first: SCREEN_WIDTH colour
 * numbers, 0-15. reverse: the other order of the pixels in a word.
 * NULL, or what went wrong.
 */
const char *screen_line(const uint8_t *pixels, int reverse);

/* Wait for the drawing to finish. NULL, or what went wrong. */
const char *screen_finish(void);

/* Give the screen back to the console: its palette and text */
void screen_end(void);

#endif /* SHOWPCX_SCREEN_H */
