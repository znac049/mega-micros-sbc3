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

// Key presses and releases from the PS/2 keyboard (see keys.h)

#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <bios.h>
#include <keys.h>

static uint8_t held[KEY_LIMIT / 8];

static void track(const key_event_t *e) {
    if ((e->key >= 0) && (e->key < KEY_LIMIT)) {
        if (e->released) {
            held[e->key >> 3] &= (uint8_t)~(1 << (e->key & 7));
        }
        else {
            held[e->key >> 3] |= (uint8_t)(1 << (e->key & 7));
        }
    }
}

int keys_start(void) {
    memset(held, 0, sizeof(held));
    return (syscall(BIOS_KEYS, KEYS_ON, 0, 0) == 0) ? 0 : -1;
}

void keys_stop(void) {
    syscall(BIOS_KEYS, KEYS_OFF, 0, 0);
}

int key_event(key_event_t *e) {
    int ev = syscall(BIOS_KEYS, KEYS_GET, 0, 0);

    if (ev == -1) {
        return 0;
    }
    e->key = ev & 0xffff;
    e->released = (ev & KEYS_EV_RELEASED) ? 1 : 0;
    e->mods = (ev >> KEYS_EV_MODS_SHIFT) & 7;
    track(e);
    return 1;
}

void key_wait(key_event_t *e) {
    while (!key_event(e)) {
        ;
    }
}

int key_held(int key) {
    if ((key < 0) || (key >= KEY_LIMIT)) {
        return 0;
    }
    return (held[key >> 3] >> (key & 7)) & 1;
}

// The keys from 0x100 on: their names, and what they type (as Mega-DOS's keyboard does)
static const struct {
    int key;
    const char *name;
    const char *seq;
} specials[] = {
    {KEY_UP, "Up", "\033[A"},           {KEY_DOWN, "Down", "\033[B"},
    {KEY_RIGHT, "Right", "\033[C"},     {KEY_LEFT, "Left", "\033[D"},
    {KEY_HOME, "Home", "\033[H"},       {KEY_END, "End", "\033[F"},
    {KEY_PGUP, "PgUp", "\033[5~"},      {KEY_PGDN, "PgDn", "\033[6~"},
    {KEY_INSERT, "Insert", "\033[2~"},  {KEY_DELETE, "Delete", "\033[3~"},
    {KEY_F(1), "F1", "\033OP"},         {KEY_F(2), "F2", "\033OQ"},
    {KEY_F(3), "F3", "\033OR"},         {KEY_F(4), "F4", "\033OS"},
    {KEY_F(5), "F5", "\033[15~"},       {KEY_F(6), "F6", "\033[17~"},
    {KEY_F(7), "F7", "\033[18~"},       {KEY_F(8), "F8", "\033[19~"},
    {KEY_F(9), "F9", "\033[20~"},       {KEY_F(10), "F10", "\033[21~"},
    {KEY_F(11), "F11", "\033[23~"},     {KEY_F(12), "F12", "\033[24~"},
    {KEY_LSHIFT, "LShift", ""},         {KEY_RSHIFT, "RShift", ""},
    {KEY_CTRL, "Ctrl", ""},             {KEY_ALT, "Alt", ""},
    {KEY_CAPSLOCK, "CapsLock", ""},     {KEY_BREAK, "Break", ""},
    {KEY_KP(0), "KP0", "0"},            {KEY_KP(1), "KP1", "1"},
    {KEY_KP(2), "KP2", "2"},            {KEY_KP(3), "KP3", "3"},
    {KEY_KP(4), "KP4", "4"},            {KEY_KP(5), "KP5", "5"},
    {KEY_KP(6), "KP6", "6"},            {KEY_KP(7), "KP7", "7"},
    {KEY_KP(8), "KP8", "8"},            {KEY_KP(9), "KP9", "9"},
    {KEY_KPDOT, "KP.", "."},            {KEY_KPENTER, "KPEnter", "\r"},
    {KEY_KPPLUS, "KP+", "+"},           {KEY_KPMINUS, "KP-", "-"},
    {KEY_KPSTAR, "KP*", "*"},           {KEY_KPSLASH, "KP/", "/"},
    {KEY_KPLPAREN, "KP(", "("},         {KEY_KPRPAREN, "KP)", ")"},
};
#define NUM_SPECIALS    ((int)(sizeof(specials) / sizeof(specials[0])))

const char *key_name(int key) {
    static char buf[12];

    switch (key) {
        case KEY_ESCAPE:    return "Escape";
        case KEY_ENTER:     return "Enter";
        case KEY_BACKSPACE: return "Backspace";
        case KEY_TAB:       return "Tab";
        case KEY_SPACE:     return "Space";
        default:            break;
    }
    for (int i = 0; i < NUM_SPECIALS; i++) {
        if (specials[i].key == key) {
            return specials[i].name;
        }
    }
    if ((key > ' ') && (key < 0x7f)) {
        buf[0] = (char)key;
        buf[1] = '\0';
        return buf;
    }
    if ((key >= KEY_SCAN(0)) && (key < KEY_LIMIT)) {
        static const char hex[] = "0123456789abcdef";
        const int code = key - KEY_SCAN(0);

        strcpy(buf, "Scan$");
        buf[5] = hex[(code >> 4) & 15];
        buf[6] = hex[code & 15];
        buf[7] = '\0';
        return buf;
    }
    return "?";
}

const char *key_sequence(int key) {
    static char buf[2];

    for (int i = 0; i < NUM_SPECIALS; i++) {
        if (specials[i].key == key) {
            return specials[i].seq;
        }
    }
    if ((key > 0) && (key < 0x7f)) {
        buf[0] = (char)key;
        buf[1] = '\0';
        return buf;
    }
    return "";
}
