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
 * Markdown to formatted lines, for a terminal: headings, paragraphs
 * (wrapped), **bold**, *emphasis* (underlined), `code` (bold), links, lists
 * (nested), block quotes, code blocks, tables and rules.
 *
 * Blocks are rendered recursively: a list item or a quote is rendered as a
 * small document, further in, and then its bullet, number or '|' is put in
 * the space left at the start of its lines.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "man.h"

#define BODY_INDENT     4       // where text starts; headings are left of it
#define CODE_INDENT     4       // code blocks, further in than their text
#define TAB_STOP        4
#define MAX_COLS        16      // table columns

// A growing run of cells
typedef struct cells {
    chtype *c;
    int n;
    int room;
} cells_t;

static page_t *pg;
static int width;
static bool pending_blank;      // a blank line before the next block
static int list_depth;

static void *xrealloc(void *p, size_t n) {
    void *q = realloc(p, n);

    if (q == NULL) {
        fprintf(stderr, "man: out of memory\n");
        exit(1);
    }
    return q;
}

static void put(cells_t *out, chtype c) {
    if (out->n == out->room) {
        out->room = (out->room == 0) ? 64 : out->room * 2;
        out->c = xrealloc(out->c, (size_t)out->room * sizeof(chtype));
    }
    out->c[out->n++] = c;
}

// --- Lines of the page

static void add_line(const chtype *c, int n) {
    line_t *l;

    while ((n > 0) && ((c[n - 1] & A_CHARTEXT) == ' ')) {
        n--;                            // no trailing blanks
    }

    if (pg->count == pg->room) {
        pg->room = (pg->room == 0) ? 256 : pg->room * 2;
        pg->lines = xrealloc(pg->lines, (size_t)pg->room * sizeof(line_t));
    }
    l = &pg->lines[pg->count++];
    l->len = n;
    l->cells = NULL;
    if (n > 0) {
        l->cells = xrealloc(NULL, (size_t)n * sizeof(chtype));
        memcpy(l->cells, c, (size_t)n * sizeof(chtype));
    }
}

// A blank line first, if one is due (not at the top, nor after another)
static void flush_blank(void) {
    if (pending_blank && (pg->count > 0) && (pg->lines[pg->count - 1].len > 0)) {
        add_line(NULL, 0);
    }
    pending_blank = FALSE;
}

// Emit cells as a line, indent columns in
static void emit(const chtype *c, int n, int indent) {
    cells_t line = { NULL, 0, 0 };

    flush_blank();
    for (int i = 0; i < indent; i++) {
        put(&line, ' ');
    }
    for (int i = 0; i < n; i++) {
        put(&line, c[i]);
    }
    add_line(line.c, line.n);
    free(line.c);
}

// Put ch at column col of line l, making the line long enough
static void put_mark(int l, int col, chtype ch) {
    line_t *line = &pg->lines[l];

    if (line->len <= col) {
        line->cells = xrealloc(line->cells, (size_t)(col + 1) * sizeof(chtype));
        for (int i = line->len; i < col; i++) {
            line->cells[i] = ' ';
        }
        line->len = col + 1;
    }
    line->cells[col] = ch;
}

// --- Characters

/*
 * One character from UTF-8 at *s, as the terminal can show it: ASCII, or
 * Latin-1 (which the ACRTC-3's font has), or the nearest in ASCII for
 * common punctuation. Appends it (or a few) to out.
 */
static int put_utf8(cells_t *out, const unsigned char *s, int len, attr_t a) {
    unsigned int cp;
    int k;
    const char *ascii = NULL;

    if (s[0] < 0x80) {
        put(out, s[0] | a);
        return 1;
    }
    if (((s[0] & 0xe0) == 0xc0) && (len >= 2)) {
        cp = ((s[0] & 0x1fU) << 6) | (s[1] & 0x3fU);
        k = 2;
    }
    else if (((s[0] & 0xf0) == 0xe0) && (len >= 3)) {
        cp = ((s[0] & 0x0fU) << 12) | ((s[1] & 0x3fU) << 6) | (s[2] & 0x3fU);
        k = 3;
    }
    else if (((s[0] & 0xf8) == 0xf0) && (len >= 4)) {
        cp = 0x10000;
        k = 4;
    }
    else {
        put(out, '?' | a);              // not UTF-8: show it's there
        return 1;
    }

    switch (cp) {
        case 0x2013: ascii = "-"; break;
        case 0x2014: ascii = "--"; break;
        case 0x2018: case 0x2019: case 0x2032: ascii = "'"; break;
        case 0x201c: case 0x201d: case 0x2033: ascii = "\""; break;
        case 0x2022: case 0x00b7: ascii = "*"; break;
        case 0x2026: ascii = "..."; break;
        case 0x2190: ascii = "<-"; break;
        case 0x2192: ascii = "->"; break;
        case 0x2264: ascii = "<="; break;
        case 0x2265: ascii = ">="; break;
        case 0x2260: ascii = "!="; break;
        case 0x2248: ascii = "~"; break;
        case 0x2122: ascii = "(TM)"; break;
        case 0x2500: case 0x2501: ascii = "-"; break;
        case 0x2502: case 0x2503: ascii = "|"; break;
        case 0x2713: case 0x2714: ascii = "v"; break;
        case 0x2717: case 0x2718: ascii = "x"; break;
        case 0x00a0: ascii = " "; break;
    }

    if (ascii != NULL) {
        while (*ascii) {
            put(out, (unsigned char)*ascii++ | a);
        }
    }
    else if ((cp >= 0xa1) && (cp <= 0xff)) {
        put(out, cp | a);               // Latin-1
    }
    else {
        put(out, '?' | a);
    }
    return k;
}

static void put_text(cells_t *out, const char *s, int len, attr_t a) {
    int i = 0;

    while (i < len) {
        i += put_utf8(out, (const unsigned char *)s + i, len - i, a);
    }
}

// --- Inline markup

static bool is_space_at(const char *s, int len, int i) {
    return (i < 0) || (i >= len) || isspace((unsigned char)s[i]);
}

// Where the ']' matching the '[' at s[i] is, or -1
static int match_bracket(const char *s, int len, int i) {
    int depth = 0;

    for (; i < len; i++) {
        if ((s[i] == '\\') && (i + 1 < len)) {
            i++;
        }
        else if (s[i] == '[') {
            depth++;
        }
        else if (s[i] == ']') {
            if (--depth == 0) {
                return i;
            }
        }
    }
    return -1;
}

static void inline_md(cells_t *out, const char *s, int len, attr_t base) {
    attr_t bold = 0, under = 0;
    int i = 0;

    while (i < len) {
        char c = s[i];
        attr_t a = base | bold | under;

        // \* and the like: the character itself
        if ((c == '\\') && (i + 1 < len) && ispunct((unsigned char)s[i + 1])) {
            put(out, (unsigned char)s[i + 1] | a);
            i += 2;
            continue;
        }

        // A hard line break, from the paragraph's lines
        if (c == '\n') {
            put(out, '\n');
            i++;
            continue;
        }

        // `code`: as it is, in bold
        if (c == '`') {
            int k = 0, j;

            while ((i + k < len) && (s[i + k] == '`')) {
                k++;
            }
            for (j = i + k; j < len; j++) {
                int m = 0;

                while ((j + m < len) && (s[j + m] == '`')) {
                    m++;
                }
                if (m == k) {
                    break;
                }
                if (m > 0) {
                    j += m - 1;
                }
            }
            if (j < len) {
                int from = i + k, to = j;

                if ((to - from >= 2) && (s[from] == ' ') && (s[to - 1] == ' ')) {
                    from++;
                    to--;
                }
                put_text(out, s + from, to - from, a | A_BOLD);
                i = j + k;
            }
            else {
                for (int m = 0; m < k; m++) {
                    put(out, '`' | a);
                }
                i += k;
            }
            continue;
        }

        // **bold**, *emphasis*, and the same with _
        if ((c == '*') || (c == '_')) {
            int k = 0;
            bool opens, closes;

            while ((i + k < len) && (s[i + k] == c)) {
                k++;
            }
            opens = !is_space_at(s, len, i + k);
            closes = !is_space_at(s, len, i - 1);
            if ((c == '_') && (i > 0) && isalnum((unsigned char)s[i - 1]) &&
                (i + k < len) && isalnum((unsigned char)s[i + k])) {
                opens = closes = FALSE;     // snake_case
            }

            if (k >= 2) {
                if (bold && closes) {
                    bold = 0;
                    i += 2;
                    continue;
                }
                if (!bold && opens) {
                    bold = A_BOLD;
                    i += 2;
                    continue;
                }
            }
            else {
                if (under && closes) {
                    under = 0;
                    i++;
                    continue;
                }
                if (!under && opens) {
                    under = A_UNDERLINE;
                    i++;
                    continue;
                }
            }
            for (int m = 0; m < k; m++) {
                put(out, (unsigned char)c | a);
            }
            i += k;
            continue;
        }

        // [text](url), and ![alt](image)
        if ((c == '[') || ((c == '!') && (i + 1 < len) && (s[i + 1] == '['))) {
            int open = (c == '!') ? i + 1 : i;
            int close = match_bracket(s, len, open);

            if ((close > 0) && (close + 1 < len) && (s[close + 1] == '(')) {
                int end = close + 2;
                int url_end;

                while ((end < len) && (s[end] != ')')) {
                    end++;
                }
                if (end < len) {
                    const char *url = s + close + 2;
                    int url_len;

                    // Not the "title" part
                    for (url_end = close + 2; (url_end < end) && (s[url_end] != ' '); url_end++) {
                    }
                    url_len = url_end - (close + 2);

                    if (c == '!') {
                        put(out, '[' | a);
                        inline_md(out, s + open + 1, close - open - 1, a);
                        put(out, ']' | a);
                    }
                    else {
                        inline_md(out, s + open + 1, close - open - 1, a | A_UNDERLINE);
                        // Where it goes, unless it's in this page or the same text
                        if ((url_len > 0) && (url[0] != '#') &&
                            !((url_len == close - open - 1) && (strncmp(url, s + open + 1, (size_t)url_len) == 0))) {
                            put(out, ' ' | a);
                            put(out, '<' | a);
                            put_text(out, url, url_len, a);
                            put(out, '>' | a);
                        }
                    }
                    i = end + 1;
                    continue;
                }
            }
        }

        // <http://...> and <someone@somewhere>
        if (c == '<') {
            int end = i + 1;

            while ((end < len) && (s[end] != '>') && (s[end] != ' ') && (s[end] != '<')) {
                end++;
            }
            if ((end < len) && (s[end] == '>')) {
                bool link = FALSE;

                for (int m = i + 1; m < end; m++) {
                    if ((s[m] == ':') || (s[m] == '@')) {
                        link = TRUE;
                    }
                }
                if (link) {
                    put_text(out, s + i + 1, end - i - 1, a | A_UNDERLINE);
                    i = end + 1;
                    continue;
                }
            }
        }

        // &amp; and friends
        if (c == '&') {
            static const struct { const char *name; char ch; } entities[] = {
                { "&amp;", '&' }, { "&lt;", '<' }, { "&gt;", '>' }, { "&quot;", '"' },
                { "&#39;", '\'' }, { "&apos;", '\'' }, { "&nbsp;", ' ' },
            };
            bool done = FALSE;

            for (size_t e = 0; e < sizeof(entities) / sizeof(entities[0]); e++) {
                int el = (int)strlen(entities[e].name);

                if ((i + el <= len) && (strncmp(s + i, entities[e].name, (size_t)el) == 0)) {
                    put(out, (unsigned char)entities[e].ch | a);
                    i += el;
                    done = TRUE;
                    break;
                }
            }
            if (done) {
                continue;
            }
        }

        i += put_utf8(out, (const unsigned char *)s + i, len - i, a);
    }
}

// --- Wrapping

/*
 * Emit cells as lines no wider than the page: the first indent1 in, the
 * rest indent2. They break at spaces, and at '\n' cells (hard breaks).
 */
static void wrap(const cells_t *in, int indent1, int indent2) {
    cells_t line = { NULL, 0, 0 };
    int indent = indent1;
    int i = 0;

    while (i <= in->n) {
        int start, end;

        // The next word
        while ((i < in->n) && ((in->c[i] & A_CHARTEXT) == ' ')) {
            i++;
        }
        if ((i < in->n) && ((in->c[i] & A_CHARTEXT) == '\n')) {
            emit(line.c, line.n, indent);
            line.n = 0;
            indent = indent2;
            i++;
            continue;
        }
        if (i == in->n) {
            break;
        }
        start = i;
        while ((i < in->n) && ((in->c[i] & A_CHARTEXT) != ' ') && ((in->c[i] & A_CHARTEXT) != '\n')) {
            i++;
        }
        end = i;

        // Doesn't fit: a new line (or, for a word too long for any, split it)
        while ((end - start) > 0) {
            int room = width - indent - line.n - ((line.n > 0) ? 1 : 0);
            int wlen = end - start;

            if (wlen <= room) {
                if (line.n > 0) {
                    // The space keeps the attributes around it (underlined links)
                    put(&line, ' ' | (in->c[start - 1] & A_ATTRIBUTES & in->c[start] & A_ATTRIBUTES));
                }
                for (int k = start; k < end; k++) {
                    put(&line, in->c[k]);
                }
                start = end;
            }
            else if (line.n > 0) {
                emit(line.c, line.n, indent);
                line.n = 0;
                indent = indent2;
            }
            else {
                int fit = width - indent;

                if (fit < 1) {
                    fit = 1;
                }
                for (int k = 0; k < fit; k++) {
                    put(&line, in->c[start + k]);
                }
                emit(line.c, line.n, indent);
                line.n = 0;
                indent = indent2;
                start += fit;
            }
        }
    }

    if (line.n > 0) {
        emit(line.c, line.n, indent);
    }
    free(line.c);
}

/*
 * Split cells into lines of at most w for a table cell: the start and
 * length of each. Returns how many (at least 1).
 */
static int split_cells(const cells_t *in, int w, int *starts, int *lens, int max) {
    int count = 0, i = 0;

    if (w < 1) {
        w = 1;
    }
    while ((i < in->n) && (count < max)) {
        int line_start, line_end, last_space = -1;

        while ((i < in->n) && ((in->c[i] & A_CHARTEXT) == ' ')) {
            i++;
        }
        if (i >= in->n) {
            break;
        }
        line_start = i;
        while ((i < in->n) && (i - line_start < w)) {
            if ((in->c[i] & A_CHARTEXT) == ' ') {
                last_space = i;
            }
            i++;
        }
        line_end = i;
        if ((i < in->n) && ((in->c[i] & A_CHARTEXT) != ' ') && (last_space > line_start)) {
            line_end = last_space;
            i = last_space;
        }
        starts[count] = line_start;
        lens[count] = line_end - line_start;
        count++;
    }
    if (count == 0) {
        starts[0] = 0;
        lens[0] = 0;
        count = 1;
    }
    return count;
}

// --- Blocks

static int leading_spaces(const char *l) {
    int n = 0;

    while (l[n] == ' ') {
        n++;
    }
    return n;
}

static bool is_blank(const char *l) {
    while (*l) {
        if (!isspace((unsigned char)*l)) {
            return FALSE;
        }
        l++;
    }
    return TRUE;
}

static bool is_fence(const char *t, char *fch, int *flen) {
    int k = 0;

    if ((t[0] != '`') && (t[0] != '~')) {
        return FALSE;
    }
    while (t[k] == t[0]) {
        k++;
    }
    if (k < 3) {
        return FALSE;
    }
    *fch = t[0];
    *flen = k;
    return TRUE;
}

static bool is_hr(const char *t) {
    char c = t[0];
    int count = 0;

    if ((c != '-') && (c != '*') && (c != '_')) {
        return FALSE;
    }
    for (; *t; t++) {
        if (*t == c) {
            count++;
        }
        else if (*t != ' ') {
            return FALSE;
        }
    }
    return count >= 3;
}

static int heading_level(const char *t) {
    int k = 0;

    while (t[k] == '#') {
        k++;
    }
    return ((k >= 1) && (k <= 6) && ((t[k] == ' ') || (t[k] == '\0'))) ? k : 0;
}

/*
 * A list item's marker: returns its length (with the space after it), or
 * 0. *num is its number, or -1 for a bullet.
 */
static int list_marker(const char *t, int *num) {
    if (((t[0] == '-') || (t[0] == '*') || (t[0] == '+')) && ((t[1] == ' ') || (t[1] == '\0'))) {
        *num = -1;
        return (t[1] == ' ') ? 2 : 1;
    }
    if (isdigit((unsigned char)t[0])) {
        int k = 0;

        while (isdigit((unsigned char)t[k]) && (k < 9)) {
            k++;
        }
        if (((t[k] == '.') || (t[k] == ')')) && ((t[k + 1] == ' ') || (t[k + 1] == '\0'))) {
            *num = atoi(t);
            return (t[k + 1] == ' ') ? k + 2 : k + 1;
        }
    }
    return 0;
}

static bool is_table_sep(const char *l) {
    bool dash = FALSE, bar = FALSE;

    for (; *l; l++) {
        if (*l == '-') {
            dash = TRUE;
        }
        else if (*l == '|') {
            bar = TRUE;
        }
        else if ((*l != ':') && (*l != ' ')) {
            return FALSE;
        }
    }
    return dash && bar;
}

// Does this line start a block of its own (so it ends a paragraph)?
static bool starts_block(const char *l) {
    int sp = leading_spaces(l);
    const char *t = l + sp;
    char fch;
    int flen, num;

    if (sp >= 4) {
        return FALSE;
    }
    return (heading_level(t) > 0) || is_fence(t, &fch, &flen) || is_hr(t) ||
           (t[0] == '>') || (list_marker(t, &num) > 0) || (strncmp(t, "<!--", 4) == 0);
}

static void render_blocks(char **ls, int n, int indent, bool tight);

static void code_line(const char *s, int indent) {
    cells_t c = { NULL, 0, 0 };
    int room = width - indent;

    put_text(&c, s, (int)strlen(s), A_NORMAL);
    if (room < 1) {
        room = 1;
    }
    // Long lines go on, as they are, on the next
    for (int at = 0; (at < c.n) || (at == 0); at += room) {
        emit(c.c + at, ((c.n - at) < room) ? (c.n - at) : room, indent);
        if (c.n == 0) {
            break;
        }
    }
    free(c.c);
}

static void heading(const char *text, int len, int level, int indent) {
    cells_t c = { NULL, 0, 0 };
    int at = indent - BODY_INDENT;

    if (at < 0) {
        at = 0;
    }
    at += (level <= 2) ? 0 : ((level == 3) ? 2 : 3);

    // Without trailing #s
    while ((len > 0) && (text[len - 1] == ' ')) {
        len--;
    }
    while ((len > 0) && (text[len - 1] == '#')) {
        len--;
    }

    inline_md(&c, text, len, A_BOLD);
    if (level == 1) {
        for (int i = 0; i < c.n; i++) {
            chtype ch = c.c[i] & A_CHARTEXT;

            if ((ch < 0x80) && islower((int)ch)) {
                c.c[i] = (chtype)toupper((int)ch) | (c.c[i] & A_ATTRIBUTES);
            }
        }
    }

    // Always a blank line before, and the text straight after
    pending_blank = TRUE;
    wrap(&c, at, at);
    free(c.c);
    pending_blank = FALSE;
}

// Split a table row into its cells' text: where each starts, and its length
static int table_cells(const char *l, const char **starts, int *lens) {
    int count = 0;
    const char *p = l + leading_spaces(l);

    if (*p == '|') {
        p++;
    }
    while (*p && (count < MAX_COLS)) {
        const char *q = p;
        bool code = FALSE;

        // A | ends the cell, unless it's \| or in `code`
        while (*q && (code || (*q != '|'))) {
            if ((*q == '\\') && (q[1] == '|')) {
                q++;
            }
            else if (*q == '`') {
                code = !code;
            }
            q++;
        }
        if ((*q == '\0') && is_blank(p)) {
            break;                      // after the last |
        }
        while (*p == ' ') {
            p++;
        }
        starts[count] = p;
        lens[count] = (int)(q - p);
        while ((lens[count] > 0) && (p[lens[count] - 1] == ' ')) {
            lens[count]--;
        }
        count++;
        if (*q == '\0') {
            break;
        }
        p = q + 1;
    }
    return count;
}

static void table(char **ls, int n, int indent) {
    cells_t (*cells)[MAX_COLS];
    int widths[MAX_COLS] = { 0 }, cols = 0;
    int avail = width - indent;
    int gap = 2;
    bool header = FALSE;

    cells = calloc((size_t)n, sizeof(*cells));
    if (cells == NULL) {
        return;
    }

    // The rows (ls[1] is the |---| line), as cells, and the columns' widths
    for (int r = 0; r < n; r++) {
        const char *starts[MAX_COLS];
        int lens[MAX_COLS], k;

        if (r == 1) {
            continue;
        }
        k = table_cells(ls[r], starts, lens);
        for (int c = 0; c < k; c++) {
            char *text = xrealloc(NULL, (size_t)lens[c] + 1);
            int tl = 0;

            // \| is a | in the cell (in `code` too)
            for (int m = 0; m < lens[c]; m++) {
                if ((starts[c][m] == '\\') && (m + 1 < lens[c]) && (starts[c][m + 1] == '|')) {
                    m++;
                }
                text[tl++] = starts[c][m];
            }
            inline_md(&cells[r][c], text, tl, (r == 0) ? A_BOLD : A_NORMAL);
            free(text);
            if (cells[r][c].n > widths[c]) {
                widths[c] = cells[r][c].n;
            }
            if ((r == 0) && (lens[c] > 0)) {
                header = TRUE;
            }
        }
        if (k > cols) {
            cols = k;
        }
    }

    // Too wide: share out the room, the narrow columns keeping theirs
    {
        int total = gap * (cols - 1);

        for (int c = 0; c < cols; c++) {
            total += widths[c];
        }
        if ((total > avail) && (cols > 0)) {
            int room = avail - gap * (cols - 1);
            int fair, left = cols;

            for (bool changed = TRUE; changed; ) {
                changed = FALSE;
                fair = (left > 0) ? (room / left) : room;
                for (int c = 0; c < cols; c++) {
                    if ((widths[c] > 0) && (widths[c] <= fair)) {
                        room -= widths[c];
                        widths[c] = -widths[c];     // settled
                        left--;
                        changed = TRUE;
                    }
                }
            }
            fair = (left > 0) ? (room / left) : 1;
            for (int c = 0; c < cols; c++) {
                widths[c] = (widths[c] < 0) ? -widths[c] : ((fair > 3) ? fair : 3);
            }
        }
    }

    for (int r = 0; r < n; r++) {
        int starts[MAX_COLS][32], lens[MAX_COLS][32], rows[MAX_COLS], height = 1;

        if ((r == 1) || ((r == 0) && !header)) {
            continue;
        }
        for (int c = 0; c < cols; c++) {
            rows[c] = split_cells(&cells[r][c], widths[c], starts[c], lens[c], 32);
            if (rows[c] > height) {
                height = rows[c];
            }
        }
        for (int h = 0; h < height; h++) {
            cells_t line = { NULL, 0, 0 };

            for (int c = 0; c < cols; c++) {
                int used = 0;

                if (h < rows[c]) {
                    for (int k = 0; k < lens[c][h]; k++) {
                        put(&line, cells[r][c].c[starts[c][h] + k]);
                    }
                    used = lens[c][h];
                }
                if (c < cols - 1) {
                    for (; used < widths[c] + gap; used++) {
                        put(&line, ' ');
                    }
                }
            }
            emit(line.c, line.n, indent);
            free(line.c);
        }
        if (r == 0) {
            cells_t rule = { NULL, 0, 0 };

            for (int c = 0; c < cols; c++) {
                for (int k = 0; k < widths[c]; k++) {
                    put(&rule, '-');
                }
                if (c < cols - 1) {
                    for (int k = 0; k < gap; k++) {
                        put(&rule, ' ');
                    }
                }
            }
            emit(rule.c, rule.n, indent);
            free(rule.c);
        }
    }

    for (int r = 0; r < n; r++) {
        for (int c = 0; c < MAX_COLS; c++) {
            free(cells[r][c].c);
        }
    }
    free(cells);
}

// Lines from ls[from..to), with the first strip characters of each taken off
static char **sub_lines(char **ls, int from, int to, int strip) {
    char **sub = xrealloc(NULL, sizeof(char *) * (size_t)((to - from) + 1));

    for (int i = from; i < to; i++) {
        int sp = leading_spaces(ls[i]);

        sub[i - from] = ls[i] + ((sp < strip) ? sp : strip);
    }
    return sub;
}

#define MAX_ITEMS   256

/*
 * A list, from ls[*at]: its items (each a marker and what's indented under
 * it), rendered mw further in with the marker put in front. It's loose -
 * blank lines between its items - if there are blank lines between them,
 * or between the blocks in one.
 */
static void list(char **ls, int n, int *at, int indent) {
    int starts[MAX_ITEMS], ends[MAX_ITEMS], contents[MAX_ITEMS];
    int items = 0;
    int sp0 = leading_spaces(ls[*at]);
    int first_num, number;
    bool ordered, loose = FALSE;
    int i = *at;

    (void)list_marker(ls[i] + sp0, &first_num);
    ordered = (first_num >= 0);
    number = ordered ? first_num : 0;

    while ((i < n) && (items < MAX_ITEMS)) {
        int s = leading_spaces(ls[i]);
        int num, mlen = list_marker(ls[i] + s, &num);
        int content, j, e;

        if ((mlen == 0) || (s > sp0 + 3) || ((num >= 0) != ordered) || (s >= 4 + sp0)) {
            break;
        }
        content = s + mlen;

        // Its lines: indented under it, blank, or a paragraph carrying on
        for (j = i + 1; j < n; j++) {
            if (is_blank(ls[j]) || (leading_spaces(ls[j]) >= content)) {
                continue;
            }
            if (!is_blank(ls[j - 1]) && !starts_block(ls[j])) {
                continue;
            }
            break;
        }
        for (e = j; (e > i + 1) && is_blank(ls[e - 1]); e--) {
        }

        // A blank line between blocks in it (not in a list inside it)
        for (int k = i + 1; k < e; k++) {
            if (is_blank(ls[k]) && (k + 1 < e) && !is_blank(ls[k + 1])) {
                int ind = leading_spaces(ls[k + 1]);
                int num2;

                if ((ind < content + 2) || (list_marker(ls[k + 1] + ind, &num2) == 0)) {
                    loose = TRUE;
                }
            }
        }

        starts[items] = i;
        ends[items] = e;
        contents[items] = content;
        items++;

        // A blank line before the next item
        if ((e < j) && (j < n)) {
            int s2 = leading_spaces(ls[j]);
            int num2;

            if ((s2 <= sp0 + 3) && (list_marker(ls[j] + s2, &num2) > 0) && ((num2 >= 0) == ordered)) {
                loose = TRUE;
            }
        }
        i = j;
    }

    list_depth++;
    for (int it = 0; it < items; it++) {
        int from = starts[it], to = ends[it];
        int first_line, mw;
        char marker[16];
        char **sub;

        if (ordered) {
            snprintf(marker, sizeof(marker), "%d.", number++);
        }
        else {
            const char *bullets = "*-+";

            marker[0] = bullets[(list_depth - 1) % 3];
            marker[1] = '\0';
        }
        mw = (int)strlen(marker) + 1;
        if (ordered && (mw < 3)) {
            mw = 3;
        }

        // The item, as a document of its own, mw further in
        sub = sub_lines(ls, from, to, contents[it]);
        sub[0] = ls[from] + contents[it];
        if ((int)strlen(ls[from]) < contents[it]) {
            sub[0] = ls[from] + strlen(ls[from]);
        }
        if (it > 0) {
            pending_blank = loose;
        }
        flush_blank();
        first_line = pg->count;
        render_blocks(sub, to - from, indent + mw, !loose);
        free(sub);
        if (pg->count == first_line) {
            emit(NULL, 0, 0);
        }
        for (int k = 0; marker[k]; k++) {
            put_mark(first_line, indent + k, (chtype)(unsigned char)marker[k]);
        }
    }
    list_depth--;

    *at = i;
    pending_blank = TRUE;
}

static void render_blocks(char **ls, int n, int indent, bool tight) {
    int i = 0;

    while (i < n) {
        char *l = ls[i];
        int sp = leading_spaces(l);
        char *t = l + sp;
        char fch;
        int flen, num, level;

        if (is_blank(l)) {
            i++;
            continue;
        }

        // ```code```
        if ((sp < 4) && is_fence(t, &fch, &flen)) {
            int j;

            flush_blank();
            for (j = i + 1; j < n; j++) {
                const char *u = ls[j] + leading_spaces(ls[j]);
                char f2;
                int l2;

                if (is_fence(u, &f2, &l2) && (f2 == fch) && (l2 >= flen) && is_blank(u + l2)) {
                    break;
                }
                code_line(ls[j] + ((leading_spaces(ls[j]) < sp) ? leading_spaces(ls[j]) : sp), indent + CODE_INDENT);
            }
            i = (j < n) ? j + 1 : j;
            pending_blank = TRUE;
            continue;
        }

        // Indented code
        if (sp >= 4) {
            int j, last;

            flush_blank();
            for (last = j = i; (j < n) && (is_blank(ls[j]) || (leading_spaces(ls[j]) >= 4)); j++) {
                if (!is_blank(ls[j])) {
                    last = j;
                }
            }
            for (int k = i; k <= last; k++) {
                code_line(is_blank(ls[k]) ? "" : ls[k] + 4, indent + CODE_INDENT);
            }
            i = last + 1;
            pending_blank = TRUE;
            continue;
        }

        // <!-- comments -->
        if (strncmp(t, "<!--", 4) == 0) {
            while ((i < n) && (strstr(ls[i], "-->") == NULL)) {
                i++;
            }
            i++;
            continue;
        }

        // # Heading
        if ((level = heading_level(t)) > 0) {
            const char *text = t + level;

            while (*text == ' ') {
                text++;
            }
            heading(text, (int)strlen(text), level, indent);
            i++;
            continue;
        }

        // ---
        if (is_hr(t)) {
            cells_t rule = { NULL, 0, 0 };

            flush_blank();
            for (int k = indent; k < width; k++) {
                put(&rule, '-');
            }
            emit(rule.c, rule.n, indent);
            free(rule.c);
            pending_blank = TRUE;
            i++;
            continue;
        }

        // > quote: rendered further in, with a | down the left
        if (*t == '>') {
            int j, first_line;
            char **sub;

            for (j = i; j < n; j++) {
                const char *u = ls[j] + leading_spaces(ls[j]);

                if (*u == '>') {
                    continue;
                }
                if (is_blank(ls[j]) || starts_block(ls[j])) {
                    break;
                }
            }
            sub = xrealloc(NULL, sizeof(char *) * (size_t)(j - i + 1));
            for (int k = i; k < j; k++) {
                char *u = ls[k] + leading_spaces(ls[k]);

                if (*u == '>') {
                    u++;
                    if (*u == ' ') {
                        u++;
                    }
                }
                sub[k - i] = u;
            }
            flush_blank();
            first_line = pg->count;
            render_blocks(sub, j - i, indent + 2, FALSE);
            free(sub);
            for (int k = first_line; k < pg->count; k++) {
                put_mark(k, indent, '|');
            }
            pending_blank = TRUE;
            i = j;
            continue;
        }

        // - list, 1. list
        if (list_marker(t, &num) > 0) {
            flush_blank();
            list(ls, n, &i, indent);
            continue;
        }

        // | table |
        if ((*t == '|') && (i + 1 < n) && is_table_sep(ls[i + 1])) {
            int j = i + 2;

            while ((j < n) && (*(ls[j] + leading_spaces(ls[j])) == '|')) {
                j++;
            }
            flush_blank();
            table(ls + i, j - i, indent);
            pending_blank = TRUE;
            i = j;
            continue;
        }

        // A paragraph: lines up to a blank or another block (or a setext
        // underline, which makes it a heading)
        {
            cells_t c = { NULL, 0, 0 };
            char *text;
            size_t total = 0;
            int j, setext = 0;

            for (j = i; j < n; j++) {
                if (j > i) {
                    const char *u = ls[j] + leading_spaces(ls[j]);
                    int k = 0;

                    if (is_blank(ls[j]) || starts_block(ls[j]) ||
                        ((*u == '|') && (j + 1 < n) && is_table_sep(ls[j + 1]))) {
                        // === or --- under it: a heading, not a rule
                        if ((*u == '-') || (*u == '=')) {
                            while (u[k] == *u) {
                                k++;
                            }
                            if (is_blank(u + k) && !is_blank(ls[j])) {
                                setext = (*u == '=') ? 1 : 2;
                            }
                        }
                        break;
                    }
                    if (*u == '=') {
                        while (u[k] == '=') {
                            k++;
                        }
                        if (is_blank(u + k)) {
                            setext = 1;
                            break;
                        }
                    }
                }
                total += strlen(ls[j]) + 1;
            }

            text = xrealloc(NULL, total + 1);
            text[0] = '\0';
            for (int k = i; k < j; k++) {
                char *u = ls[k] + leading_spaces(ls[k]);
                size_t ul = strlen(u);
                bool hard = (ul >= 2) && (u[ul - 1] == ' ') && (u[ul - 2] == ' ');

                if ((ul >= 1) && (u[ul - 1] == '\\')) {
                    hard = TRUE;
                    ul--;
                }
                while ((ul > 0) && (u[ul - 1] == ' ')) {
                    ul--;
                }
                strncat(text, u, ul);
                if (k < j - 1) {
                    strcat(text, hard ? "\n" : " ");
                }
            }

            if (setext) {
                heading(text, (int)strlen(text), setext, indent);
                i = j + 1;
            }
            else {
                inline_md(&c, text, (int)strlen(text), A_NORMAL);
                flush_blank();
                wrap(&c, indent, indent);
                pending_blank = !tight;
                i = j;
            }
            free(text);
            free(c.c);
        }
    }
}

void render_markdown(const char *text, int w, page_t *page) {
    char *copy, *p;
    char **ls = NULL;
    int n = 0, room = 0;

    pg = page;
    width = (w > BODY_INDENT + 20) ? w : (BODY_INDENT + 20);
    pending_blank = FALSE;
    list_depth = 0;

    // Into lines, with tabs as spaces
    copy = xrealloc(NULL, strlen(text) * 4 + 1);
    p = copy;
    for (const char *s = text; ; ) {
        const char *eol = strchr(s, '\n');
        size_t len = (eol != NULL) ? (size_t)(eol - s) : strlen(s);
        int col = 0;

        if (n == room) {
            room = (room == 0) ? 256 : room * 2;
            ls = xrealloc(ls, sizeof(char *) * (size_t)room);
        }
        ls[n++] = p;
        for (size_t k = 0; k < len; k++) {
            if (s[k] == '\t') {
                do {
                    *p++ = ' ';
                } while (++col % TAB_STOP);
            }
            else if (s[k] != '\r') {
                *p++ = s[k];
                col++;
            }
        }
        *p++ = '\0';
        if (eol == NULL) {
            break;
        }
        s = eol + 1;
    }

    render_blocks(ls, n, BODY_INDENT, FALSE);

    // No blank lines at the end
    while ((pg->count > 0) && (pg->lines[pg->count - 1].len == 0)) {
        pg->count--;
    }

    free(ls);
    free(copy);
}

void free_page(page_t *page) {
    for (int i = 0; i < page->count; i++) {
        free(page->lines[i].cells);
    }
    free(page->lines);
    page->lines = NULL;
    page->count = page->room = 0;
}
