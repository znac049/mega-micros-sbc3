/*
MIT License

Copyright (c) 2026 Bob Green

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#pragma once

#include "hd63484_text.h"

/* The text terminal on the ACRTC-3 (acrtc_term.c) */

#define TERM_COLS       80
#define TERM_ROWS       30

/* The font: 8 x 16, from src/fonts (term_font.c) */
extern const hd63484_font_t megamono_8x16;
#define TERM_FONT       megamono_8x16

void acrtc_term_start(void);
void acrtc_term_stop(void);
bool_t acrtc_term_active(void);
void acrtc_term_putc(int ch);
void acrtc_term_idle(void);
bool_t acrtc_term_look_back(int pages);         // Shift+PgUp/PgDn (from an interrupt)
void acrtc_term_look_back_end(void);            // another key (from an interrupt)
void acrtc_term_program_ended(pid_t pid);
void acrtc_term_set_colours(uint8_t fg, uint8_t bg);
void acrtc_term_get_colours(uint8_t *fg, uint8_t *bg);
#define ACRTC_SPEED_WAYS 3
bool_t acrtc_term_speed_test(long ms[ACRTC_SPEED_WAYS], int *chars);
void acrtc_term_speed_parts(long *status_ns, long *word_ns);
