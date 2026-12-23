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
 * debug: the Hex Display card
 *
 *   debug on | off          show / blank the display
 *   debug b b0,b1,b2,b3     bytes  (digits 0-1, 2-3, 4-5, 6-7)
 *   debug w w0,w1           words  (digits 0-3, 4-7)
 *   debug l l0              a long (all 8 digits)
 *
 * Each value is an expression, as eval takes them. One left out (nothing
 * between its commas) leaves those digits as they were, and so do the ones
 * after the last given: "debug b ,,3,4" sets just the last two bytes, and
 * "debug b 3,4" just the first two. Spaces around the values don't matter.
 */

#include <ctype.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <machine.h>
#include <extras.h>

#include "micromon.h"
#include "expr.h"

#define MAX_ITEMS   4

static void usage(void) {
    printk("Usage: debug on | off\n"
           "       debug b <byte>[,<byte>[,<byte>[,<byte>]]]\n"
           "       debug w <word>[,<word>]\n"
           "       debug l <long>\n"
           "Each value is an expression; one left out leaves its digits as they are.\n");
}

// The next word of s (to the next space), copied to word; s moved past it
static const char *next_word(const char *s, char *word, size_t size) {
    size_t n = 0;

    while (isspace((unsigned char)*s)) {
        s++;
    }
    while ((*s != EOS) && !isspace((unsigned char)*s)) {
        if (n < (size - 1)) {
            word[n++] = *s;
        }
        s++;
    }
    word[n] = EOS;

    return s;
}

/*
 * Split list at its commas (keeping empty items, unlike split_str()) and
 * work out each non-empty one. given[i] says whether item i was there.
 * The number of items, or -1 (and the reason printed).
 */
static int parse_items(char *list, int max_items, long values[], bool_t given[]) {
    int count = 0;
    char *item = list;

    for (;;) {
        char *comma = strchr(item, ',');

        if (count == max_items) {
            printk("debug: too many values (%d at most)\n", max_items);
            return -1;
        }
        if (comma != NULL) {
            *comma = EOS;
        }

        item = ltrim(rtrim(item));
        given[count] = (*item != EOS) ? YES : NO;
        values[count] = 0;
        if (given[count]) {
            int error_pos;
            const expr_error_t res = expr_evaluate(item, &values[count], &error_pos);

            if (res != EXPR_OK) {
                printk("debug: can't work out '%s': %s\n", item, expr_error_string(res));
                return -1;
            }
        }
        count++;

        if (comma == NULL) {
            return count;
        }
        item = comma + 1;
    }
}

// Does value fit in bits (as unsigned, or as a negative number)?
static bool_t fits(long value, int bits) {
    const long lowest = -(1L << (bits - 1));
    const long highest = (long)((1UL << bits) - 1);

    return ((value >= lowest) && (value <= highest)) ? YES : NO;
}

void handle_debug_command(char *cmdline) {
    char word[16];
    char list[MAX_LINE];
    long values[MAX_ITEMS];
    bool_t given[MAX_ITEMS];
    const char *s;
    int max_items;
    int bits;
    int count;

    s = next_word(cmdline, word, sizeof(word));      // "debug"
    s = next_word(s, word, sizeof(word));

    if (word[0] == EOS) {
        usage();
        command_failed();
        return;
    }

    if (!hex_display_present) {
        printk("debug: there's no Hex Display card\n");
        command_failed();
        return;
    }

    // Reading the card's first address blanks it, and its second shows it again
    if (strcmp(word, "off") == 0) {
        (void)*hex_byte_0;
        return;
    }
    if (strcmp(word, "on") == 0) {
        (void)*hex_byte_1;
        return;
    }

    if (strcmp(word, "b") == 0) {
        max_items = 4;
        bits = 8;
    }
    else if (strcmp(word, "w") == 0) {
        max_items = 2;
        bits = 16;
    }
    else if (strcmp(word, "l") == 0) {
        max_items = 1;
        bits = 32;
    }
    else {
        usage();
        command_failed();
        return;
    }

    strncpy(list, s, sizeof(list) - 1);
    list[sizeof(list) - 1] = EOS;
    if (*ltrim(rtrim(list)) == EOS) {
        usage();
        command_failed();
        return;
    }

    count = parse_items(list, max_items, values, given);
    if (count < 0) {
        command_failed();
        return;
    }

    // All of them checked before any's written, so a mistake changes nothing
    for (int i = 0; i < count; i++) {
        if (given[i] && (bits < 32) && !fits(values[i], bits)) {
            printk("debug: $%lx won't fit in a %s\n", (unsigned long)values[i],
                   (bits == 8) ? "byte" : "word");
            command_failed();
            return;
        }
    }

    for (int i = 0; i < count; i++) {
        if (!given[i]) {
            continue;
        }
        switch (bits) {
            case 8:
                hex_byte_0[i] = (uint8_t)values[i];
                break;

            case 16:
                hex_word_0[i] = (uint16_t)values[i];
                break;

            default:
                *hex_long_0 = (uint32_t)values[i];
                break;
        }
    }
}
