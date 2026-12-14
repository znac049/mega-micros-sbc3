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
 * The keyboard controller on SER2 (see ikbd.h).
 *
 * Its firmware is KEMOJO's (github.com/codesmythe/KEMOJO, firmware/), which
 * runs Hatari's IKBD emulation on the ATmega328 at 9600 baud. It speaks the
 * Atari "Intelligent Keyboard Protocol":
 *
 *   $01-$7F    a key went down (its scan code)
 *   $81-$FF    a key came up: its scan code + $80
 *   $F1        the answer to a reset ($80 $01), about 60ms later
 *   $F6-$FF    reports from the mouse, joysticks or clock
 *
 * The reports overlap the key-up codes (KEMOJO sends NumLock as $78, so it
 * comes up as $F8, a mouse report's first byte; Menu is $FF), so once it's
 * found we turn the mouse ($12) and the joysticks ($1A) off and never ask
 * for the rest. Then everything that arrives is a key going down or up.
 *
 * Scan codes are positions on the keyboard, not characters (KEMOJO maps
 * each PS/2 key to the ST key in the same place), so turning them into
 * characters needs a layout: UK (the default) or US. PS/2 keys the ST
 * doesn't have: F11 and F12 come as Help and Undo, Page Up, Page Down and
 * End as $49, $51 and $4F, and Pause/Break as $46 (the PC's code for Break;
 * KEMOJO's older firmware sends nothing for it). Menu sends nothing useful.
 */

#include <stddef.h>
#include <string.h>
#include <extras.h>
#include <machine.h>

#include "micromon.h"
#include "console.h"
#include "ikbd.h"

#define IKBD_BAUD       9600    // the SBC-3's ATmega328 (a real IKBD: 7812.5)
#define IKBD_PROBE_MS   400     // how long to wait for the answer to a reset
#define IKBD_TRIES      3
#define IKBD_SETTLE_MS  100     // after changing SER2's speed, before the reset

#define IKBD_RESET_1    0x80
#define IKBD_RESET_2    0x01
#define IKBD_MOUSE_OFF  0x12
#define IKBD_JOY_OFF    0x1a
#define IKBD_VERSION    0xf1    // its answer to a reset (some real ones: $F0)

volatile bool_t ikbd_present = NO;

static kbd_layout_t layout = KBD_UK;
static uint8_t version = 0;

// The decoder's state (changed only by the DUART's interrupt, or with it off)
static bool_t shift_l, shift_r, ctrl, alt, caps;

// Scan codes for the keys that aren't characters
#define SC_ESC          0x01
#define SC_BACKSPACE    0x0e
#define SC_RETURN       0x1c
#define SC_CTRL         0x1d
#define SC_LSHIFT       0x2a
#define SC_RSHIFT       0x36
#define SC_ALT          0x38
#define SC_CAPS         0x3a
#define SC_F1           0x3b
#define SC_F10          0x44
#define SC_HOME         0x47
#define SC_UP           0x48
#define SC_PGUP         0x49
#define SC_LEFT         0x4b
#define SC_RIGHT        0x4d
#define SC_END          0x4f
#define SC_DOWN         0x50
#define SC_PGDN         0x51
#define SC_INSERT       0x52
#define SC_DELETE       0x53
#define SC_BREAK        0x46    // Pause/Break on a PS/2 keyboard (KEMOJO)
#define SC_UNDO         0x61    // F12 on a PS/2 keyboard
#define SC_HELP         0x62    // F11
#define SC_LAST         0x72

#define NUM_CODES       (SC_LAST + 1)

/*
 * The characters, unshifted and shifted, for a US keyboard. 0 is no
 * character (or a key handled in ikbd_key()).
 */
static const uint8_t us_keys[NUM_CODES][2] = {
    [0x01] = {0x1b, 0x1b},
    [0x02] = {'1', '!'},  [0x03] = {'2', '@'},  [0x04] = {'3', '#'},
    [0x05] = {'4', '$'},  [0x06] = {'5', '%'},  [0x07] = {'6', '^'},
    [0x08] = {'7', '&'},  [0x09] = {'8', '*'},  [0x0a] = {'9', '('},
    [0x0b] = {'0', ')'},  [0x0c] = {'-', '_'},  [0x0d] = {'=', '+'},
    [0x0e] = {0x08, 0x08},
    [0x0f] = {'\t', '\t'},
    [0x10] = {'q', 'Q'},  [0x11] = {'w', 'W'},  [0x12] = {'e', 'E'},
    [0x13] = {'r', 'R'},  [0x14] = {'t', 'T'},  [0x15] = {'y', 'Y'},
    [0x16] = {'u', 'U'},  [0x17] = {'i', 'I'},  [0x18] = {'o', 'O'},
    [0x19] = {'p', 'P'},  [0x1a] = {'[', '{'},  [0x1b] = {']', '}'},
    [0x1c] = {'\r', '\r'},
    [0x1e] = {'a', 'A'},  [0x1f] = {'s', 'S'},  [0x20] = {'d', 'D'},
    [0x21] = {'f', 'F'},  [0x22] = {'g', 'G'},  [0x23] = {'h', 'H'},
    [0x24] = {'j', 'J'},  [0x25] = {'k', 'K'},  [0x26] = {'l', 'L'},
    [0x27] = {';', ':'},  [0x28] = {'\'', '"'}, [0x29] = {'`', '~'},
    [0x2b] = {'\\', '|'},
    [0x2c] = {'z', 'Z'},  [0x2d] = {'x', 'X'},  [0x2e] = {'c', 'C'},
    [0x2f] = {'v', 'V'},  [0x30] = {'b', 'B'},  [0x31] = {'n', 'N'},
    [0x32] = {'m', 'M'},  [0x33] = {',', '<'},  [0x34] = {'.', '>'},
    [0x35] = {'/', '?'},
    [0x39] = {' ', ' '},
    [0x4a] = {'-', '-'},  [0x4e] = {'+', '+'},          // keypad
    [0x60] = {'\\', '|'},                               // the ISO key
    [0x63] = {'(', '('},  [0x64] = {')', ')'},          // keypad
    [0x65] = {'/', '/'},  [0x66] = {'*', '*'},
    [0x67] = {'7', '7'},  [0x68] = {'8', '8'},  [0x69] = {'9', '9'},
    [0x6a] = {'4', '4'},  [0x6b] = {'5', '5'},  [0x6c] = {'6', '6'},
    [0x6d] = {'1', '1'},  [0x6e] = {'2', '2'},  [0x6f] = {'3', '3'},
    [0x70] = {'0', '0'},  [0x71] = {'.', '.'},  [0x72] = {'\r', '\r'},
};

// Where a UK keyboard differs (the font has Latin-1's pound and not signs)
static const struct {
    uint8_t code;
    uint8_t keys[2];
} uk_changes[] = {
    {0x03, {'2', '"'}},
    {0x04, {'3', 0xa3}},        // pound
    {0x28, {'\'', '@'}},
    {0x29, {'`', 0xac}},        // not
    {0x2b, {'#', '~'}},
};

#define NUM_UK_CHANGES  (sizeof(uk_changes) / sizeof(uk_changes[0]))

// VT100/xterm sequences, as a terminal on SER1 would send them
static const char *f_keys[10] = {
    "\033OP", "\033OQ", "\033OR", "\033OS", "\033[15~",
    "\033[17~", "\033[18~", "\033[19~", "\033[20~", "\033[21~",
};

static uint8_t key_char(uint8_t code, bool_t shifted) {
    if (layout == KBD_UK) {
        for (uint32_t i = 0; i < NUM_UK_CHANGES; i++) {
            if (uk_changes[i].code == code) {
                return uk_changes[i].keys[shifted ? 1 : 0];
            }
        }
    }

    return us_keys[code][shifted ? 1 : 0];
}

static void put(uint8_t c) {
    duart_rx_insert(1, c);
}

static void put_str(const char *s) {
    while (*s) {
        put((uint8_t)*s++);
    }
}

// A key went down
static void ikbd_key(uint8_t code) {
    bool_t shifted = (shift_l || shift_r) ? YES : NO;
    uint8_t c;

    switch (code) {
        case SC_LSHIFT: shift_l = YES; return;
        case SC_RSHIFT: shift_r = YES; return;
        case SC_CTRL:   ctrl = YES; return;
        case SC_ALT:    alt = YES; return;
        case SC_CAPS:   caps = !caps; return;

        case SC_UP:     put_str("\033[A"); return;
        case SC_DOWN:   put_str("\033[B"); return;
        case SC_RIGHT:  put_str("\033[C"); return;
        case SC_LEFT:   put_str("\033[D"); return;
        case SC_HOME:   put_str("\033[H"); return;
        case SC_END:    put_str("\033[F"); return;
        case SC_PGUP:   put_str("\033[5~"); return;
        case SC_PGDN:   put_str("\033[6~"); return;
        case SC_INSERT: put_str("\033[2~"); return;
        case SC_HELP:   put_str("\033[23~"); return;     // as F11
        case SC_UNDO:   put_str("\033[24~"); return;     // as F12

        case SC_BREAK:
            // Pause/Break, with or without Ctrl: a break, if the keyboard is the console
            if (console_in == CON_SER2) {
                break_received();
            }
            return;

        case SC_DELETE:
            // Ctrl-Alt-Delete: a break, if the keyboard is the console
            if (ctrl && alt) {
                if (console_in == CON_SER2) {
                    break_received();
                }
            }
            else {
                put_str("\033[3~");
            }
            return;

        default:
            break;
    }

    if ((code >= SC_F1) && (code <= SC_F10)) {
        put_str(f_keys[code - SC_F1]);
        return;
    }

    if (code > SC_LAST) {
        return;
    }

    c = key_char(code, shifted);
    if (c == 0) {
        return;
    }

    // Caps Lock: letters only, and Shift undoes it
    if (caps && (((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z')))) {
        c ^= 0x20;
    }

    if (ctrl) {
        if ((c >= '@') && (c <= 0x7e)) {
            c &= 0x1f;                  // ^A-^Z, ^[ ^\ ^] ^^ ^_
        }
        else if ((c == '2') || (c == ' ')) {
            c = 0x00;
        }
        else if (c == '6') {
            c = 0x1e;
        }
        else if ((c == '-') || (c == '/')) {
            c = 0x1f;
        }
        else if (c == 0x08) {
            c = 0x7f;
        }
    }

    // Alt (Meta) puts an escape in front, as xterm does
    if (alt) {
        put(0x1b);
    }

    put(c);
}

// A key came up: only the modifiers care
static void ikbd_key_up(uint8_t code) {
    switch (code) {
        case SC_LSHIFT: shift_l = NO; break;
        case SC_RSHIFT: shift_r = NO; break;
        case SC_CTRL:   ctrl = NO; break;
        case SC_ALT:    alt = NO; break;
        default: break;
    }
}

// No mouse or joystick reports (see the top of the file)
static void quieten(void) {
    duart_putc(1, IKBD_MOUSE_OFF);
    duart_putc(1, IKBD_JOY_OFF);
}

void ikbd_rx(uint8_t b) {
    if (b == IKBD_VERSION) {
        /*
         * It has reset itself (or keypad '.' came up), and so turned the
         * mouse and joysticks back on: turn them off again
         */
        quieten();
    }

    if (b & 0x80) {
        ikbd_key_up(b & 0x7f);
    }
    else if (b != 0) {
        ikbd_key(b);
    }
}

static void reset_decoder(void) {
    lock_state_t sr;

    LOCK(sr);
    shift_l = shift_r = ctrl = alt = caps = NO;
    UNLOCK(sr);
}

static void discard_input(void) {
    while (duart_avail(1) > 0) {
        (void)duart_getc(1);
    }
}

void ikbd_enable(bool_t on) {
    if (on) {
        if (!ikbd_present) {
            bios_set_baud(1, IKBD_BAUD);
            quieten();
            duart_flush(1);
            reset_decoder();
            discard_input();
            ikbd_present = YES;
        }
    }
    else if (ikbd_present) {
        ikbd_present = NO;
        duart_default_baud(1);
        discard_input();
    }
}

/*
 * Is the keyboard controller on SER2? Reset it, at its speed, and see if it
 * answers. If it doesn't, SER2 goes back to its usual speed. Something
 * else on SER2 (a terminal on USB2) will see a couple of stray characters.
 */
bool_t ikbd_probe(void) {
    bool_t found = NO;

    ikbd_enable(NO);
    version = 0;

    if (bios_set_baud(1, IKBD_BAUD) == NOT_OK) {
        duart_default_baud(1);
        return NO;
    }

    /*
     * Changing the speed (or SER2 starting up, at power-on) can put a glitch
     * on the line, which the controller takes as a byte. If that looks like
     * the start of a command with parameters, the reset that follows straight
     * after would be taken as them. KEMOJO drops a command left half-received
     * for 50 ms, so wait longer than that first.
     */
    for (uint32_t start = ticks(); (ticks() - start) < IKBD_SETTLE_MS; ) {
    }

    for (int tries = 0; (tries < IKBD_TRIES) && !found; tries++) {
        uint32_t start;

        discard_input();

        duart_putc(1, IKBD_RESET_1);
        duart_putc(1, IKBD_RESET_2);
        duart_flush(1);

        start = ticks();
        while (!found && ((ticks() - start) < IKBD_PROBE_MS)) {
            if (duart_avail(1) > 0) {
                int c = duart_getc(1);

                if ((c == IKBD_VERSION) || (c == 0xf0)) {
                    version = (uint8_t)c;
                    found = YES;
                }
            }
        }
    }

    if (!found) {
        duart_default_baud(1);
        discard_input();
        return NO;
    }

    quieten();
    duart_flush(1);

    reset_decoder();
    discard_input();
    ikbd_present = YES;

    return YES;
}

void ikbd_set_layout(kbd_layout_t l) {
    layout = l;
}

kbd_layout_t ikbd_layout(void) {
    return layout;
}

uint8_t ikbd_version(void) {
    return version;
}
