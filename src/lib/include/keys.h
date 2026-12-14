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
 * Key presses and releases from the PS/2 keyboard (the keyboard controller
 * on SER2), for games and the like.
 *
 *   if (keys_start() != 0) { no keyboard controller (or an old ROM) }
 *   for (;;) {
 *       key_event_t e;
 *       while (key_event(&e)) {             // doesn't wait
 *           if ((e.key == KEY_ESCAPE) && !e.released) ...
 *       }
 *       if (key_held(KEY_LEFT)) ...         // held down now?
 *       ... move things, draw ...
 *   }
 *   keys_stop();
 *
 * While keys are on, the keyboard doesn't type: every key going down or up
 * is an event instead, the modifiers too. Holding a key gives one press
 * and, when it's let go, one release (the keyboard's auto-repeat is left
 * out). Pause/Break, or Ctrl-Alt-Delete, still stops the program, and keys
 * go off by themselves when the program ends.
 *
 * A key's code is what it types without Shift, for the keys that type a
 * character ('a', '1', ';', ' '; as the keyboard layout has it), the ASCII
 * control character for Escape, Tab, Backspace and Return, and KEY_...
 * (from 0x100) for the rest. key_name() gives a key's name, as VT100 and
 * ANSI terminals name them ("Up", "PgUp", "F1", "KP5"), and key_sequence()
 * what the key sends when it types ("\033[A" for Up).
 */

#ifndef _KEYS_H_
#define _KEYS_H_

#define KEY_BACKSPACE   0x08
#define KEY_TAB         0x09
#define KEY_ENTER       0x0d        // Return
#define KEY_ESCAPE      0x1b
#define KEY_SPACE       ' '

#define KEY_UP          0x100
#define KEY_DOWN        0x101
#define KEY_LEFT        0x102
#define KEY_RIGHT       0x103
#define KEY_HOME        0x104
#define KEY_END         0x105
#define KEY_PGUP        0x106
#define KEY_PGDN        0x107
#define KEY_INSERT      0x108
#define KEY_DELETE      0x109
#define KEY_F1          0x110       // to KEY_F12, 0x11b
#define KEY_F(n)        (KEY_F1 + (n) - 1)
#define KEY_F12         0x11b
#define KEY_LSHIFT      0x120
#define KEY_RSHIFT      0x121
#define KEY_CTRL        0x122
#define KEY_ALT         0x123
#define KEY_CAPSLOCK    0x124
#define KEY_BREAK       0x125       // Pause/Break (it stops the program, too)
#define KEY_KP0         0x130       // the keypad's 0 to 9: 0x130-0x139
#define KEY_KP(n)       (KEY_KP0 + (n))
#define KEY_KP9         0x139
#define KEY_KPDOT       0x13a
#define KEY_KPENTER     0x13b
#define KEY_KPPLUS      0x13c
#define KEY_KPMINUS     0x13d
#define KEY_KPSTAR      0x13e
#define KEY_KPSLASH     0x13f
#define KEY_KPLPAREN    0x140       // (the ST keypad's brackets)
#define KEY_KPRPAREN    0x141
#define KEY_SCAN(n)     (0x200 + (n))   // any other: its Atari scan code
#define KEY_LIMIT       0x280       // all codes are below this

// Event.mods: the modifiers held when it happened
#define KEYMOD_SHIFT    1
#define KEYMOD_CTRL     2
#define KEYMOD_ALT      4

typedef struct {
    int key;                        // KEY_..., or the character
    int released;                   // 0: it went down; 1: it came up
    int mods;                       // KEYMOD_...
} key_event_t;

/*
 * The BIOS call (BIOS_KEYS) packs an event into an int: the key in the low
 * 16 bits, then whether it was released, then the modifiers
 */
#define KEYS_OFF        0           // BIOS_KEYS' first argument
#define KEYS_ON         1
#define KEYS_GET        2           // the next event, or -1 if there isn't one
#define KEYS_EV_RELEASED    0x10000
#define KEYS_EV_MODS_SHIFT  17

int keys_start(void);               // 0, or -1 (errno: ENODEV, ENOSYS)
void keys_stop(void);
int key_event(key_event_t *e);      // 1 and the next event, or 0 if there isn't one
void key_wait(key_event_t *e);      // the next event, waiting for it
int key_held(int key);              // is it down now (from the events seen)?
const char *key_name(int key);      // "Up", "F1", "a", ...
const char *key_sequence(int key);  // what it types: "\033[A", "a", ...; "" if nothing

#endif
