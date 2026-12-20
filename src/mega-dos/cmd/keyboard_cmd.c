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
 * keyboard: the keyboard controller on SER2 (devices/ikbd.c)
 */

#include <stddef.h>
#include <string.h>
#include <extras.h>
#include <machine.h>

#include "micromon.h"

static void keyboard_status(void) {
    const char *name = (ikbd_layout() == KBD_UK) ? "UK" : "US";

    if (ikbd_present) {
        if (ikbd_version()) {
            printk("Keyboard controller on SER2 (it answered reset with $%02X), %s layout\n",
                   ikbd_version(), name);
        }
        else {
            printk("Keyboard controller on SER2 (turned on by hand), %s layout\n", name);
        }
    }
    else {
        printk("No keyboard controller: SER2 is a plain serial port (%s layout, if one is found)\n",
               name);
    }
}

void handle_keyboard_command(int argc, char *argv[]) {
    const char *cmd = argv[1];

    if (argc == 1) {
        keyboard_status();
        return;
    }

    if (argc != 2) {
        command_failed();
        printk("usage: %s [probe|reset|on|off|uk|us|help]\n", argv[0]);
        return;
    }

    if (is_command(cmd, "help", 2, ANY) == YES) {
        printk("%s on its own says whether the keyboard controller is on SER2.\n", argv[0]);
        printk("  probe       look for it again (SER2 changes speed while it looks)\n");
        printk("  reset       reset it (an SBC-4's, through the DUART's OP5), then look for it\n");
        printk("  on          treat SER2 as the keyboard controller, without asking\n");
        printk("  off         treat SER2 as a plain serial port\n");
        printk("  uk | us     the keyboard's layout\n");
        printk("Pause/Break on the keyboard is a break, when it's the console's input.\n");
        printk("Ctrl-Alt-Delete starts the board again (a reset).\n");
    }
    else if (is_command(cmd, "probe", 2, ANY) == YES) {
        if (ikbd_probe() == NO) {
            command_failed();
        }
        keyboard_status();
    }
    else if (is_command(cmd, "reset", 3, ANY) == YES) {
        ikbd_hardware_reset();
        if (ikbd_probe() == NO) {
            command_failed();
        }
        keyboard_status();
    }
    else if (strcasecmp(cmd, "on") == 0) {
        ikbd_enable(YES);
        keyboard_status();
    }
    else if (strcasecmp(cmd, "off") == 0) {
        ikbd_enable(NO);
        keyboard_status();
    }
    else if (strcasecmp(cmd, "uk") == 0) {
        ikbd_set_layout(KBD_UK);
    }
    else if (strcasecmp(cmd, "us") == 0) {
        ikbd_set_layout(KBD_US);
    }
    else {
        command_failed();
        printk("'%s' is not a valid sub-command.\n", cmd);
    }
}
