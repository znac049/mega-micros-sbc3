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


#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <limits.h>
#include <dirent.h>
#include <sys/stat.h>
#include <extras.h>
#include <machine.h>

#include "micromon.h"
#include "console.h"
#include "pit.h"
#include "env.h"
#include "filesystems.h"

/*
 * The prompt's line editor and command history.
 *
 * Keys (as a VT100 or xterm sends them, and as the keyboard controller's
 * keys are turned into: ikbd.c):
 *
 *   Left, Right, Ctrl-B, Ctrl-F        move a character
 *   Alt-B, Alt-F (ESC b, ESC f)        move a word
 *   Home, End, Ctrl-A, Ctrl-E          go to the start or end
 *   Backspace (BS or DEL)              delete the character before the cursor
 *   Delete, Ctrl-D                     delete the one under it
 *   Ctrl-W                             delete the word before it
 *   Ctrl-K, Ctrl-U                     delete to the end, or to the start
 *   Up, Down, Ctrl-P, Ctrl-N           go through the history
 *   Tab                                complete a command or file name
 *   Ctrl-C                             give up on the line
 *   Return (CR, LF or CR LF)           run it
 *
 * The terminal is only sent what every VT100 understands: the characters,
 * ESC [ n D and ESC [ n C to move, and ESC [ K. A line longer than the
 * screen is wide wraps, and the cursor can't be moved back past the wrap
 * (that needs to know the screen's width), so editing a long line works
 * only on its last screen line.
 */

#define HISTORY_MAX     50      // lines kept
#define ESC_WAIT_MS     100     // after an ESC, how long to wait for the rest of a sequence

#define CTRL(c)         ((c) & 0x1f)
#define ESC             0x1b
#define DEL             0x7f
#define KEY_WORD_LEFT   0x101   // Alt-B: not a character, so above them
#define KEY_WORD_RIGHT  0x102   // Alt-F

static char *history[HISTORY_MAX];      // [0] the oldest
static int history_count = 0;

// The line being edited, and the prompt it's after
static char *buf;
static int size, len, pos;
static const char *prompt;

static void put(int c) {
    kputchar(c);
}

static void left(int n) {
    if (n > 0) {
        kprintf("\033[%dD", n);
    }
}

static void right(int n) {
    if (n > 0) {
        kprintf("\033[%dC", n);
    }
}

// Write the line from the cursor to the end, clear what was after it, and put the cursor back
static void redraw_tail(void) {
    for (int i=pos; i<len; i++) {
        put(buf[i]);
    }
    kputs("\033[K");
    left(len - pos);
}

// Show s instead of the line
static void replace_line(const char *s) {
    left(pos);
    strncpy(buf, s, size - 1);
    buf[size - 1] = EOS;
    len = strlen(buf);
    pos = 0;
    redraw_tail();
    right(len);
    pos = len;
}

static void insert(int c) {
    if (len >= size - 1) {
        return;
    }
    memmove(buf + pos + 1, buf + pos, len - pos);
    buf[pos] = c;
    len++;
    put(c);
    pos++;
    if (pos < len) {
        redraw_tail();
    }
}

// Delete n characters from the cursor on
static void delete_at(int n) {
    if (n > len - pos) {
        n = len - pos;
    }
    if (n <= 0) {
        return;
    }
    memmove(buf + pos, buf + pos + n, len - pos - n);
    len -= n;
    redraw_tail();
}

static void move_to(int to) {
    if (to < pos) {
        left(pos - to);
    }
    else {
        right(to - pos);
    }
    pos = to;
}

// Delete the n characters before the cursor
static void delete_before(int n) {
    if (n > pos) {
        n = pos;
    }
    move_to(pos - n);
    delete_at(n);
}

static int word_start(void) {
    int i = pos;

    while ((i > 0) && (buf[i - 1] == ' ')) {
        i--;
    }
    while ((i > 0) && (buf[i - 1] != ' ')) {
        i--;
    }
    return i;
}

static int word_end(void) {
    int i = pos;

    while ((i < len) && (buf[i] == ' ')) {
        i++;
    }
    while ((i < len) && (buf[i] != ' ')) {
        i++;
    }
    return i;
}

// The next key, noticing CF cards going in or out while there isn't one
static int get_key(void) {
    while (kchar_available() == 0) {
        console_idle();
        cf_hotplug_poll();
    }
    return kgetchar();
}

// The next key if it comes soon (the rest of an escape sequence), or -1
static int get_key_soon(void) {
    const uint32_t start = bios_ticks();

    while (kchar_available() == 0) {
        if ((bios_ticks() - start) >= ESC_WAIT_MS) {
            return -1;
        }
    }
    return kgetchar();
}

/*
 * After an ESC: the rest of the sequence, turned into the control key that
 * does the same (or KEY_WORD_LEFT/RIGHT), or 0 for one that does nothing here
 */
static int escape_sequence(void) {
    int c = get_key_soon();
    int n = 0;

    if (c == 'b') return KEY_WORD_LEFT;
    if (c == 'f') return KEY_WORD_RIGHT;
    if ((c != '[') && (c != 'O')) {
        return 0;
    }

    // ESC [ <digits> [; <digits>] <final>, or ESC O <final>
    while (((c = get_key_soon()) >= '0') && (c <= '9')) {
        n = (n * 10) + (c - '0');
    }
    while (c == ';') {
        while (((c = get_key_soon()) >= '0') && (c <= '9')) {
        }
    }

    switch (c) {
        case 'A': return CTRL('P');
        case 'B': return CTRL('N');
        case 'C': return CTRL('F');
        case 'D': return CTRL('B');
        case 'H': return CTRL('A');
        case 'F': return CTRL('E');
        case '~':
            switch (n) {
                case 1: case 7: return CTRL('A');       // Home
                case 4: case 8: return CTRL('E');       // End
                case 3:         return CTRL('D');       // Delete
                default:        return 0;
            }
        default:
            return 0;
    }
}

/*
 * Tab completion.
 *
 * The word before the cursor is completed: in the first word, as the name of
 * a built-in command or of a program in a directory on PATH; anywhere else
 * (or with a '/' in it), as the name of a file, a directory (given a '/' on
 * the end) or a device (//con). As much is added as all the names that fit
 * have in common, and with only one, a space after it. A second Tab, when
 * the first could add nothing, lists them.
 *
 * Names are matched ignoring case (FAT's are in either), and what's added is
 * quoted as the command line needs: with a backslash before a space, a
 * quote, a backslash or a wildcard, or inside a quote the word began with.
 */

#define LIST_ASK        100     // more names than this to list: ask first
#define SCREEN_WIDTH    80

static const char *devices[] = {"con", "ser1", "ser2"};     // as //con, ...

typedef struct {
    char **names;               // each with a '/' on the end for a directory
    int count, room;
} names_t;

static void add_candidate(names_t *n, const char *name, bool_t dir) {
    char *copy = malloc(strlen(name) + 2);

    if (copy == NULL) {
        return;
    }
    strcpy(copy, name);
    if (dir == YES) {
        strcat(copy, "/");
    }
    for (int i=0; i<n->count; i++) {
        if (strcmp(n->names[i], copy) == 0) {
            free(copy);         // already got (a command and a program, say)
            return;
        }
    }
    if (n->count == n->room) {
        int room = (n->room == 0) ? 32 : (n->room * 2);
        char **bigger = realloc(n->names, room * sizeof(char *));

        if (bigger == NULL) {
            free(copy);
            return;
        }
        n->names = bigger;
        n->room = room;
    }
    n->names[n->count++] = copy;
}

static void free_candidates(names_t *n) {
    for (int i=0; i<n->count; i++) {
        free(n->names[i]);
    }
    free(n->names);
}

// The names in directory dir starting with leaf (plain files only, for programs)
static void add_from_dir(names_t *n, const char *dir, const char *leaf, bool_t programs) {
    const size_t leaf_len = strlen(leaf);
    struct dirent *ent;
    DIR *d = opendir((*dir == EOS) ? "." : dir);

    if (d == NULL) {
        return;
    }
    while ((ent = readdir(d)) != NULL) {
        bool_t is_dir;

        if ((strcmp(ent->d_name, ".") == 0) || (strcmp(ent->d_name, "..") == 0) ||
            ((ent->d_name[0] == '.') && (leaf[0] != '.')) ||
            (strncasecmp(ent->d_name, leaf, leaf_len) != 0)) {
            continue;
        }

        if (ent->d_type == DT_UNKNOWN) {
            char full[PATH_MAX];
            struct stat st;

            snprintf(full, sizeof(full), "%s%s", (*dir == EOS) ? "./" : dir, ent->d_name);
            is_dir = ((stat(full, &st) == 0) && S_ISDIR(st.st_mode)) ? YES : NO;
        }
        else {
            is_dir = (ent->d_type == DT_DIR) ? YES : NO;
        }

        if (programs == NO) {
            add_candidate(n, ent->d_name, is_dir);
        }
        else if (is_dir == NO) {
            add_candidate(n, ent->d_name, NO);
        }
    }
    closedir(d);
}

// Built-in commands, and programs on PATH (as search_path in main.c looks)
static void add_commands(names_t *n, const char *prefix) {
    const size_t prefix_len = strlen(prefix);
    const char *path = env_get("PATH");
    const char *name;

    for (unsigned int i=0; (name = command_name(i)) != NULL; i++) {
        if ((*name != EOS) && (strncasecmp(name, prefix, prefix_len) == 0)) {
            add_candidate(n, name, NO);
        }
    }

    if (path == NULL) {
        path = DEFAULT_PATH;
    }
    for (const char *p = path; ; ) {
        const size_t plen = strcspn(p, ":");
        char dir[PATH_MAX];

        if ((plen >= 2) && (p[0] == '/') && (p[1] == '*') && ((plen == 2) || (p[2] == '/'))) {
            // "/*/bin": each mounted disk's bin
            for (int i=0; i<MAX_MOUNTS; i++) {
                vmp_t *mp = vfs_get_mount(i);

                if ((mp != NULL) && (mp->mounted == YES)) {
                    snprintf(dir, sizeof(dir), "/%s%.*s/", mp->name, (int)(plen - 2), p + 2);
                    add_from_dir(n, dir, prefix, YES);
                }
            }
        }
        else if ((plen == 0) || ((plen == 1) && (p[0] == '.'))) {
            add_from_dir(n, "", prefix, YES);
        }
        else if (plen < sizeof(dir) - 1) {
            snprintf(dir, sizeof(dir), "%.*s/", (int)plen, p);
            add_from_dir(n, dir, prefix, YES);
        }

        if (p[plen] == EOS) {
            break;
        }
        p += plen + 1;
    }
}

static int compare_names(const void *a, const void *b) {
    return strcasecmp(*(char * const *)a, *(char * const *)b);
}

// Write the prompt and the line again, with the cursor where it was
static void redraw_line(void) {
    kprintf("\r%s", prompt);
    for (int i=0; i<len; i++) {
        put(buf[i]);
    }
    kputs("\033[K");
    left(len - pos);
}

static void list_candidates(names_t *n) {
    int width = 0, columns, rows;

    put('\n');
    if (n->count > LIST_ASK) {
        int c;

        kprintf("Show all %d? (y or n) ", n->count);
        c = get_key();
        put('\n');
        if ((c != 'y') && (c != 'Y')) {
            redraw_line();
            return;
        }
    }

    qsort(n->names, n->count, sizeof(char *), compare_names);
    for (int i=0; i<n->count; i++) {
        int w = strlen(n->names[i]);

        if (w > width) {
            width = w;
        }
    }
    width += 2;
    columns = SCREEN_WIDTH / width;
    if (columns < 1) {
        columns = 1;
    }
    rows = (n->count + columns - 1) / columns;

    for (int r=0; r<rows; r++) {
        for (int c=0; c<columns; c++) {
            const int i = (c * rows) + r;

            if (i < n->count) {
                kprintf("%-*s", ((c == columns - 1) || (i + rows >= n->count)) ? 0 : width, n->names[i]);
            }
        }
        put('\n');
    }
    redraw_line();
}

// Add c to the line, with a backslash before it if the command line needs one
static void insert_quoted(int c, char quote) {
    if (quote == EOS) {
        if (strchr(" \"'\\*?[", c) != NULL) {
            insert('\\');
        }
    }
    else if ((quote == '"') && ((c == '"') || (c == '\\'))) {
        insert('\\');
    }
    insert(c);
}

/*
 * Tab: complete the word before the cursor. again: the key before was a Tab
 * too. YES if it added something.
 */
static bool_t complete(bool_t again) {
    char word[PATH_MAX];
    char dir[PATH_MAX];
    const char *leaf;
    names_t n = {NULL, 0, 0};
    int start = 0, wlen = 0;
    char quote = EOS;
    bool_t first_word = YES;
    bool_t added = NO;
    size_t leaf_len, common;

    // Where the word starts, and what it is with its quotes and backslashes taken out
    for (int i=0; i<pos; i++) {
        const char c = buf[i];

        if ((c == '\\') && (quote != '\'') && (i + 1 < pos)) {
            i++;
            if (wlen < (int)sizeof(word) - 1) word[wlen++] = buf[i];
        }
        else if (quote != EOS) {
            if (c == quote) quote = EOS;
            else if (wlen < (int)sizeof(word) - 1) word[wlen++] = c;
        }
        else if ((c == '"') || (c == '\'')) {
            quote = c;
        }
        else if (c == ' ') {
            start = i + 1;
            wlen = 0;
        }
        else if (wlen < (int)sizeof(word) - 1) {
            word[wlen++] = c;
        }
    }
    word[wlen] = EOS;
    for (int i=0; i<start; i++) {
        if (buf[i] != ' ') {
            first_word = NO;
        }
    }

    // What could it be?
    if ((first_word == YES) && (strchr(word, '/') == NULL)) {
        add_commands(&n, word);
        leaf = word;
    }
    else if ((strncmp(word, "//", 2) == 0) && (strchr(word + 2, '/') == NULL)) {
        leaf = word + 2;
        for (unsigned int i=0; i<(sizeof(devices) / sizeof(devices[0])); i++) {
            if (strncasecmp(devices[i], leaf, strlen(leaf)) == 0) {
                add_candidate(&n, devices[i], NO);
            }
        }
    }
    else {
        const char *slash = strrchr(word, '/');

        if (slash == NULL) {
            dir[0] = EOS;
            leaf = word;
        }
        else {
            snprintf(dir, sizeof(dir), "%.*s", (int)(slash - word + 1), word);
            leaf = slash + 1;
        }
        add_from_dir(&n, dir, leaf, NO);
    }

    if (n.count == 0) {
        put(BELL);
        free_candidates(&n);
        return NO;
    }

    // As much as they all have in common
    leaf_len = strlen(leaf);
    common = strlen(n.names[0]);
    for (int i=1; i<n.count; i++) {
        size_t j = leaf_len;

        while ((j < common) && (tolower((unsigned char)n.names[i][j]) == tolower((unsigned char)n.names[0][j]))) {
            j++;
        }
        common = j;
    }

    for (size_t i=leaf_len; i<common; i++) {
        insert_quoted((unsigned char)n.names[0][i], quote);
        added = YES;
    }

    if (n.count == 1) {
        // The whole name: end the word, unless it's a directory to go on into
        if (n.names[0][common - 1] != '/') {
            if (quote != EOS) {
                insert(quote);
            }
            if ((pos < len) && (buf[pos] == ' ')) {
                move_to(pos + 1);       // there's a space already
            }
            else {
                insert(' ');
            }
        }
        added = YES;
    }
    else if (added == NO) {
        if (again == YES) {
            list_candidates(&n);
        }
        else {
            put(BELL);
        }
    }

    free_candidates(&n);
    return added;
}

static void add_to_history(const char *line) {
    char *copy;
    const char *s;

    for (s = line; *s == ' '; s++) {
    }
    if (*s == EOS) {
        return;
    }
    if ((history_count > 0) && (strcmp(history[history_count - 1], line) == 0)) {
        return;
    }

    copy = malloc(strlen(line) + 1);
    if (copy == NULL) {
        return;
    }
    strcpy(copy, line);

    if (history_count == HISTORY_MAX) {
        free(history[0]);
        memmove(&history[0], &history[1], (HISTORY_MAX - 1) * sizeof(history[0]));
        history_count--;
    }
    history[history_count++] = copy;
}

/*
 * Write the prompt, then read a line from the console into line (room
 * bytes), with editing. NULL if the console's input gave out.
 */
char *edit_line(const char *prompt_text, char *line, int room) {
    static bool_t after_cr = NO;    // to take CR LF as one Return
    char *saved = NULL;             // the new line, while looking through the history
    int shown = history_count;      // which history line is showing (history_count: the new one)
    bool_t tabbed = NO;             // the key before was a Tab that added nothing

    prompt = prompt_text;
    kprintf("\r%s", prompt);
    buf = line;
    size = room;
    len = pos = 0;
    buf[0] = EOS;

    while (1) {
        int c = get_key();

        if (c < 0) {
            put('\n');
            free(saved);
            return NULL;
        }

        if ((c == '\n') && (after_cr == YES)) {
            after_cr = NO;
            continue;
        }
        after_cr = (c == '\r') ? YES : NO;

        if (c == ESC) {
            c = escape_sequence();
        }

        if (c == '\t') {
            tabbed = (complete(tabbed) == YES) ? NO : YES;
            continue;
        }
        tabbed = NO;

        switch (c) {
            case '\r': case '\n':
                buf[len] = EOS;
                put('\n');
                add_to_history(buf);
                free(saved);
                return buf;

            case CTRL('C'):
                kputs("^C\n");
                buf[0] = EOS;
                free(saved);
                return buf;

            case CTRL('A'): move_to(0); break;
            case CTRL('E'): move_to(len); break;
            case CTRL('B'): if (pos > 0) move_to(pos - 1); break;
            case CTRL('F'): if (pos < len) move_to(pos + 1); break;
            case KEY_WORD_LEFT: move_to(word_start()); break;
            case KEY_WORD_RIGHT: move_to(word_end()); break;

            case BS: case DEL: delete_before(1); break;
            case CTRL('D'): delete_at(1); break;
            case CTRL('W'): delete_before(pos - word_start()); break;
            case CTRL('K'): delete_at(len - pos); break;
            case CTRL('U'): delete_before(pos); break;

            case CTRL('P'):
                if (shown > 0) {
                    if (shown == history_count) {
                        // Keep the new line, to come back to
                        buf[len] = EOS;
                        free(saved);
                        saved = malloc(len + 1);
                        if (saved != NULL) {
                            strcpy(saved, buf);
                        }
                    }
                    shown--;
                    replace_line(history[shown]);
                }
                break;

            case CTRL('N'):
                if (shown < history_count) {
                    shown++;
                    replace_line((shown < history_count) ? history[shown] : ((saved != NULL) ? saved : ""));
                }
                break;

            default:
                // Printable ASCII, and Latin-1 (the UK keyboard's £)
                if (((c >= ' ') && (c < DEL)) || ((c >= 0xa0) && (c <= 0xff))) {
                    insert(c);
                }
                break;
        }
    }
}

/*
 * history: list the lines typed (the oldest first), or forget them
 */
void handle_history_command(int argc, char *argv[]) {
    if ((argc == 2) && (strcmp(argv[1], "-c") == 0)) {
        for (int i=0; i<history_count; i++) {
            free(history[i]);
        }
        history_count = 0;
        return;
    }

    if (argc != 1) {
        command_failed();
        printk("usage: %s [-c]\n", argv[0]);
        return;
    }

    for (int i=0; i<history_count; i++) {
        printk("%4d  %s\n", i + 1, history[i]);
    }
}
