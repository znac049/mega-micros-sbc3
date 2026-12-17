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

/*
 * The console: where its input comes from, where its output and errors
 * go, and //con, the ACRTC-3's screen as a device. See console.h.
 */

#include <stddef.h>
#include <string.h>
#include <errno.h>

#include "micromon.h"
#include "console.h"

// Until console_route(), at startup, everything is on SER1
con_dev_t console_in = CON_SER1;
con_dev_t console_out = CON_SER1;
con_dev_t console_err = CON_SER1;      // always where console_out is

static bool_t screen_mode = NO;

static const char *paths[] = { "//ser1", "//ser2", "//con" };
static const char *names[] = { "SER1", "SER2", "the screen" };

const char *console_path(con_dev_t dev) {
    return paths[dev];
}

const char *console_name(con_dev_t dev) {
    return names[dev];
}

bool_t console_screen_mode(void) {
    return screen_mode;
}

// (Starting the screen's terminal, if the card's showing the test card)
static bool_t screen_ready(void) {
    return acrtc_screen_start();
}

/*
 * Set where the console is: want_screen is the ACRTC MODE jumper being
 * open (or "video console on"). The screen has to be working (acrtc_init() done)
 * for it to be used. Programs' stdin, stdout and stderr follow, from now
 * on.
 */
void console_route(bool_t want_screen) {
    con_dev_t in, out;

    // (With no card at all, the console's simply on SER1: that's not worth a word)
    if (want_screen && !screen_ready()) {
        if (acrtc3_present) {
            printk("The ACRTC-3's screen isn't working: the console stays on SER1\n");
        }
        want_screen = NO;
    }

    if (want_screen) {
        in = CON_SER2;
        out = CON_SCREEN;
    }
    else {
        in = CON_SER1;
        out = CON_SER1;
    }

    // Say so where the console was, as it may be about to go elsewhere
    if ((in != console_in) || (out != console_out)) {
        printk("Console: input from %s, output (and errors) to %s\n", names[in], names[out]);
    }

    console_flush();
    console_in = in;
    console_out = out;
    console_err = out;              // stderr goes with stdout
    screen_mode = want_screen;

    vfs_console_changed();
}

// --- One device each

static int dev_putc(con_dev_t dev, int c) {
    if (dev == CON_SCREEN) {
        acrtc_term_putc(c);
        return c;
    }
    return duart_putc((uint8_t)dev, c);
}

static int dev_flush(con_dev_t dev) {
    return (dev == CON_SCREEN) ? 0 : duart_flush((uint8_t)dev);
}

// --- The console

int console_putc(int c) {
    return dev_putc(console_out, c);
}

// About to wait for a key: show the cursor, if the console is on the screen
void console_idle(void) {
    if (console_out == CON_SCREEN) {
        acrtc_term_idle();
    }
}

// (duart_getc() shows the screen's cursor while it waits for the console's input)
int console_getc(void) {
    return duart_getc((uint8_t)console_in);
}

int console_avail(void) {
    return duart_avail((uint8_t)console_in);
}

int console_flush(void) {
    return dev_flush(console_out);
}

// --- //con: the screen as a device. Reading it reads the console's input

static int con_open(vfile_t *file, const char *pathname) {
    if ((strcasecmp(pathname, "//con") != 0) || !screen_ready()) {
        errno = ENOENT;
        return NOT_OK;
    }
    file->minor = CON_SCREEN;
    return OK;
}

static int con_handles_path(const char *pathname) {
    return (strcasecmp(pathname, "//con") == 0) ? YES : NO;
}

static int con_putchar(uint8_t minor, int c) {
    (void)minor;
    return dev_putc(CON_SCREEN, c);
}

static int con_getchar(uint8_t minor) {
    (void)minor;
    return console_getc();
}

static int con_char_available(uint8_t minor) {
    (void)minor;
    return console_avail();
}

static int con_flush(uint8_t minor) {
    (void)minor;
    return 0;
}

static int con_isatty(uint8_t minor) {
    (void)minor;
    return YES;
}

int setup_vfs_console_handler(vfs_fs_t *vfs) {
    if (vfs == NULL) {
        return NOT_OK;
    }

    vfs->type = VFS_TYPE_CHAR;
    vfs->handles_path = con_handles_path;
    vfs->name = "ACRTC-3 console";

    vfs->api.chardev.open = con_open;
    vfs->api.chardev.putchar = con_putchar;
    vfs->api.chardev.getchar = con_getchar;
    vfs->api.chardev.char_available = con_char_available;
    vfs->api.chardev.flush = con_flush;
    vfs->api.chardev.isatty = con_isatty;

    return OK;
}
