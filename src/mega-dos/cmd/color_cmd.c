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


#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <extras.h>
#include <machine.h>

#include "micromon.h"
#include "console.h"
#include "acrtc_term.h"

/*
 * color [<foreground> [<background>]]: the console's colours, as CGA
 * numbers 0-15. On the screen, everything on it is put in them, and they
 * stay the colours text goes back to (after ESC [ 0 m, say). On a serial
 * terminal they're only asked for (ESC [ 3x;4x m): a program, or the
 * terminal itself, can put its own back.
 */

static const char *names[16] = {
    "black", "blue", "green", "cyan", "red", "magenta", "brown", "light grey",
    "dark grey", "light blue", "light green", "light cyan", "light red",
    "light magenta", "yellow", "white"
};

// CGA numbers as ANSI ones (the same swap of red and blue, both ways)
static const uint8_t cga_to_ansi[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };

static uint8_t serial_fg = 7, serial_bg = 0;

static bool_t parse_colour(const char *s, uint8_t *colour) {
    char *end;
    long n = strtol(s, &end, 0);

    if ((*s == EOS) || (*end != EOS) || (n < 0) || (n > 15)) {
        printk("color: '%s' isn't a colour: 0 to 15\n", s);
        return NO;
    }
    *colour = (uint8_t)n;
    return YES;
}

static void usage(const char *cmd) {
    printk("usage: %s [<foreground> [<background>]]\n", cmd);
    printk("colours:");
    for (int i=0; i<16; i++) {
        printk("%s %d %s", (i % 4) ? "," : "\n ", i, names[i]);
    }
    printk("\n");
}

void handle_color_command(int argc, char *argv[]) {
    const bool_t screen = (console_out == CON_SCREEN) && acrtc_term_active();
    uint8_t fg, bg;

    if (screen) {
        acrtc_term_get_colours(&fg, &bg);
    }
    else {
        fg = serial_fg;
        bg = serial_bg;
    }

    if (argc == 1) {
        printk("%d (%s) on %d (%s)\n", fg, names[fg], bg, names[bg]);
        return;
    }

    if ((argc > 3) || (strcmp(argv[1], "-h") == 0)) {
        command_failed();
        usage(argv[0]);
        return;
    }

    if (!parse_colour(argv[1], &fg) || ((argc == 3) && !parse_colour(argv[2], &bg))) {
        command_failed();
        return;
    }

    if (fg == bg) {
        command_failed();
        printk("%s: the text wouldn't show, in %s on %s\n", argv[0], names[fg], names[bg]);
        return;
    }

    if (screen) {
        acrtc_term_set_colours(fg, bg);
    }
    else {
        serial_fg = fg;
        serial_bg = bg;
        printk("\033[%d;%dm", ((fg & 8) ? 90 : 30) + cga_to_ansi[fg & 7],
                              ((bg & 8) ? 100 : 40) + cga_to_ansi[bg & 7]);
    }
}
