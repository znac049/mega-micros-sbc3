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
 * keys: shows the PS/2 keyboard's presses and releases as they happen, by
 * name, until Escape is pressed. An example of keys.h, for games:
 *
 *   keys [-q]
 *
 * -q leaves out what each key types.
 */

#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <keys.h>

// What a key types, as text: "\033[A" becomes "ESC [ A"
static void show_sequence(const char *s, char *out, size_t size) {
    out[0] = '\0';
    for (; *s; s++) {
        char one[8];

        if (*s == 0x1b) {
            strcpy(one, "ESC");
        }
        else if ((unsigned char)*s < ' ') {
            snprintf(one, sizeof(one), "^%c", *s + '@');
        }
        else if (*s == 0x7f) {
            strcpy(one, "DEL");
        }
        else {
            one[0] = *s;
            one[1] = '\0';
        }
        if (out[0]) {
            strncat(out, " ", size - strlen(out) - 1);
        }
        strncat(out, one, size - strlen(out) - 1);
    }
}

int main(int argc, char **argv) {
    int quiet = 0;
    key_event_t e;
    char seq[40];

    if ((argc == 2) && (strcmp(argv[1], "-q") == 0)) {
        quiet = 1;
    }
    else if (argc != 1) {
        fprintf(stderr, "Usage: keys [-q]\n");
        return 1;
    }

    if (keys_start() != 0) {
        fprintf(stderr, "keys: %s\n", (errno == ENOSYS) ? "this ROM doesn't have key events (BIOS_KEYS)"
                                                         : "no PS/2 keyboard (keyboard controller)");
        return 1;
    }

    printf("Press and release keys; Escape stops.\n");
    for (;;) {
        key_wait(&e);

        printf("%c%-10s", e.released ? '-' : '+', key_name(e.key));
        if (e.mods) {
            printf(" [%s%s%s]", (e.mods & KEYMOD_SHIFT) ? "Shift" : "",
                   ((e.mods & KEYMOD_SHIFT) && (e.mods & (KEYMOD_CTRL | KEYMOD_ALT))) ? "+" : "",
                   (e.mods & KEYMOD_CTRL) ? ((e.mods & KEYMOD_ALT) ? "Ctrl+Alt" : "Ctrl")
                                          : ((e.mods & KEYMOD_ALT) ? "Alt" : ""));
        }
        if (!quiet && !e.released && key_sequence(e.key)[0]) {
            show_sequence(key_sequence(e.key), seq, sizeof(seq));
            printf("  types %s", seq);
        }
        printf("\n");
        fflush(stdout);

        if ((e.key == KEY_ESCAPE) && !e.released) {
            break;
        }
    }

    keys_stop();
    return 0;
}
