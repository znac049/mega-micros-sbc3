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
 * A text terminal on the ACRTC-3: 80 x 30 characters of 8 x 16 (the
 * MegaMono font, from IBM Plex Mono), in the 16 CGA colours, understanding
 * the usual ANSI/VT100 escape sequences.
 *
 * With the ACRTC MODE jumper open ("console supported", as the original
 * ROM has it), this is the console's output, and its input comes from
 * SER2 (console.c).
 *
 * Characters are drawn by the ACRTC itself, the way Steve Crompton's
 * monitor does it: the glyph goes into the ACRTC's pattern RAM (WPTN, 8
 * words: one per column, the top row in bit 0), and a PTN command paints
 * it at the current position, in CL1 where the pattern has a 1 and CL0
 * where it has a 0. That's about 20 words through the FIFO a character.
 *
 * Scrolling moves the screen's start address down a text row in video
 * memory, rather than copying the picture: the new bottom row is cleared
 * with one CLR command, and the drawing origin (ORG) moves with the
 * screen, so the drawing coordinates stay the same. When the start address
 * reaches the end of video memory, the screen goes back to the start of it
 * and is redrawn from the copy of the text kept here.
 *
 * The cursor is a block (the character under it in reverse), drawn when
 * the console waits for input and taken away before anything is written.
 *
 * A program that wants the screen for itself (showpcx, to show a picture)
 * does what it would on an xterm: ESC [ ? 1049 h saves the text and the
 * cursor, and leaves a clear screen starting at the beginning of video
 * memory, with the console's palette; ESC [ ? 1049 l puts the palette, the
 * text and the cursor back. If the program ends without that (a break, or
 * a crash), the monitor puts them back itself (acrtc_term_program_ended).
 */

#include <stddef.h>
#include <string.h>

#include "micromon.h"
#include "acrtc.h"
#include "acrtc_term.h"
#include "console.h"

/* The screen, in characters, pixels and video memory words */
#define CELL_W          8
#define CELL_H          16
#define LINE_WORDS      160                     // a raster: 640 pixels, 4 bits each
#define CELL_WORDS      (CELL_W / 4)            // 2
#define ROW_WORDS       (LINE_WORDS * CELL_H)   // a text row
#define SCREEN_WORDS    (ROW_WORDS * TERM_ROWS)
#define VRAM_WORDS      0x40000UL               // 512KB

/* Default colours (CGA numbers): white on blue, until the color command changes them */
#define DEFAULT_FG      default_fg
#define DEFAULT_BG      default_bg
#define INITIAL_FG      15
#define INITIAL_BG      1
static uint8_t default_fg = INITIAL_FG, default_bg = INITIAL_BG;

/* The ACRTC's direct registers, commands and drawing parameter registers */
#define AR_FIFO         0x00
#define AR_SARH1        0xcc
#define AR_SARL1        0xce

#define CMD_ORG         0x0400
#define CMD_WPR         0x0800
#define CMD_WPTN        0x1800
#define CMD_CLR         0x5800
#define CMD_DWT         0x2800  // DMA write: a rectangle of words, through the FIFO
#define CMD_AMOVE       0x8000
#define CMD_PTN         0xd600  // the scan direction Steve's monitor uses
#define PTN_SIZE        0x070f  // with it: 8 wide, 16 high

#define PR_CL0          0x00
#define PR_CL1          0x01
#define PR_PATTERN_PTR  0x05
#define PR_PATTERN_START 0x06
#define PR_PATTERN_END  0x07
#define PR_RWPH         0x0c
#define PR_RWPL         0x0d

#define PATTERN_END     0x70f0  // as Steve's monitor

#define POLL_LIMIT      200000

/*
 * The colour registers: the pattern's 1s (the ink) are drawn in CL1 and
 * its 0s in CL0. If the text comes out in reverse, swap these.
 */
#define PR_INK          PR_CL1
#define PR_PAPER        PR_CL0

#ifndef TERM_FIFO_WRITE
#define TERM_STATUS()           ((uint8_t)(*acrtc_status & 0xff))
#define TERM_FIFO_WRITE(w)      (*acrtc_data = (w))
#define TERM_REG_WRITE(r, v)    (*acrtc_address = (r), *acrtc_data = (v), \
                                 *acrtc_address = AR_FIFO)
#endif

typedef struct {
    uint8_t ch;
    uint8_t attr;               // foreground in the low nibble, background high
} cell_t;

static cell_t cells[TERM_ROWS][TERM_COLS];

/* Each character's 8 columns, top row in bit 0 */
static uint16_t glyphs[256][CELL_W];

/*
 * For writing characters' pixels straight into video memory (DWT): each
 * character's 16 rows of 8 pixels (the leftmost in the top bit), and, for
 * each 4 pixels of a row, which nibbles of a word they are (the leftmost
 * pixel in the low nibble, as showpcx found)
 */
static uint8_t glyph_rows[256][CELL_H];
static uint16_t nibble_mask[16];

static bool_t active;           // the terminal is in use
static bool_t busy;             // drawing: don't come back in
static uint32_t base;           // video memory word address of the top row

static int cx, cy;              // the cursor
static bool_t wrap_pending;     // at the right margin: wrap before the next
static bool_t cursor_enabled = YES;
static bool_t cursor_drawn;

static uint8_t fg = INITIAL_FG, bg = INITIAL_BG;
static bool_t bold, reverse;
static uint8_t attr;            // the effective attribute for new characters

static int saved_x, saved_y;
static uint8_t saved_fg, saved_bg;
static bool_t saved_bold, saved_reverse;

/* The main screen, while a program has the alternate one (?1049) */
static bool_t alternate;
static pid_t alternate_owner;   // the program that asked for it, or 0
static cell_t main_cells[TERM_ROWS][TERM_COLS];
static int main_x, main_y;
static uint8_t main_fg, main_bg;
static bool_t main_bold, main_reverse, main_cursor_enabled;

/* The colours in the ACRTC's colour registers, or -1 if not known */
static int cur_ink = -1, cur_paper = -1;

/*
 * What's in the ACRTC for drawing characters: the glyph in its pattern
 * RAM (-1: not known), and whether its pattern start and end registers
 * are set (drawing moves only the pattern pointer). Forgotten whenever
 * someone else may have drawn on the card.
 */
static int loaded_glyph = -1;
static bool_t pattern_set;

/*
 * Looking back (Shift+Page Up and Page Down on the keyboard). Rows that
 * scroll off the top of the main screen are kept here, the newest at
 * history[history_next - 1]. Looking back draws a page of them (and the
 * top of the screen below them) in video memory away from the screen, and
 * shows that instead: the screen itself isn't touched, so going back to it
 * is just showing it again. Any output, or another key, goes back.
 *
 * The keys come from the keyboard's interrupt, which can't draw: they're
 * requests, carried out when the console's waiting for input.
 */
#define HISTORY_ROWS    240             // 8 screens: 37.5KB
#define VIEW_STEP       (TERM_ROWS - 1) // a page, less a row to keep your place

static cell_t history[HISTORY_ROWS][TERM_COLS];
static int history_next;                // where the next row goes
static int history_count;               // rows kept, up to HISTORY_ROWS
static int view_back;                   // rows back being shown, 0: the screen
static volatile int view_pages;         // requested: pages back (+) or forward (-)
static volatile bool_t view_return;     // requested: back to the screen

static void view_screen(void);

/* Escape sequences */
typedef enum { ST_NORMAL, ST_ESC, ST_CSI } parse_state_t;

#define MAX_PARAMS      8
static parse_state_t state = ST_NORMAL;
static int params[MAX_PARAMS];
static int num_params;
static bool_t private_seq;      // CSI ? ...

/* ------------------------------------------------------------------ */
/* Talking to the ACRTC                                                */
/* ------------------------------------------------------------------ */

static void fail(void) {
    active = NO;
    printk("\nACRTC3: the video card stopped responding: screen output off\n");
}

static bool_t wait_status(uint8_t mask) {
    for (long n = 0; n < POLL_LIMIT; n++) {
        if ((TERM_STATUS() & mask) == mask) {
            return YES;
        }
    }
    return NO;
}

/* One word into the write FIFO. Once one fails, the rest do nothing. */
static bool_t put(uint16_t w) {
    if (!active) {
        return NO;
    }
    if (!wait_status(ACRTC_SR_WFR)) {
        fail();
        return NO;
    }
    TERM_FIFO_WRITE(w);
    return YES;
}

static void wpr(uint16_t reg, uint16_t val) {
    put(CMD_WPR | reg);
    put(val);
}

/* An address in the ACRTC's pointer format, for the base screen */
static uint16_t ptr_hi(uint32_t addr) {
    return (1 << 14) | ((addr >> 12) & 0xff);
}

static uint16_t ptr_lo(uint32_t addr) {
    return (addr & 0xfff) << 4;
}

static void set_rwp(uint32_t addr) {
    wpr(PR_RWPH, ptr_hi(addr));
    wpr(PR_RWPL, ptr_lo(addr));
}

static void set_origin(uint32_t addr) {
    put(CMD_ORG);
    put(ptr_hi(addr));
    put(ptr_lo(addr));
}

static void set_start_address(uint32_t addr) {
    TERM_REG_WRITE(AR_SARH1, (addr >> 16) & 0x0f);
    TERM_REG_WRITE(AR_SARL1, addr & 0xffff);
}

static uint16_t solid(uint8_t colour) {
    return (colour & 0x0f) * 0x1111;
}

/* Fill whole text rows with a colour */
static void clear_rows(int row, int n, uint8_t colour) {
    set_rwp(base + (uint32_t)row * ROW_WORDS);
    put(CMD_CLR);
    put(solid(colour));
    put(LINE_WORDS - 1);
    put((uint16_t)-(n * CELL_H - 1));
}

/* Fill part of a text row, columns from..to-1 */
static void clear_span(int row, int from, int to, uint8_t colour) {
    if (to <= from) {
        return;
    }
    set_rwp(base + (uint32_t)row * ROW_WORDS + from * CELL_WORDS);
    put(CMD_CLR);
    put(solid(colour));
    put((to - from) * CELL_WORDS - 1);
    put((uint16_t)-(CELL_H - 1));
}

/* Forget what we know is in the ACRTC (someone else may have drawn) */
static void forget_card_state(void) {
    cur_ink = cur_paper = -1;
    loaded_glyph = -1;
    pattern_set = NO;
}

/*
 * Draw one character cell from the copy of the screen. A character is
 * the glyph in the pattern RAM drawn with PTN; a space is just the cell
 * filled with its background (CLR), which is far less work for the card.
 */
static void draw_cell(int row, int col, bool_t inverse) {
    cell_t *c = &cells[row][col];
    uint8_t ink = c->attr & 0x0f;
    uint8_t paper = c->attr >> 4;
    const uint16_t *g = glyphs[c->ch];

    if (inverse) {
        uint8_t t = ink;
        ink = paper;
        paper = t;
    }

    if (c->ch == ' ') {
        clear_span(row, col, col + 1, paper);
        return;
    }

    if (ink != cur_ink) {
        wpr(PR_INK, solid(ink));
        cur_ink = ink;
    }
    if (paper != cur_paper) {
        wpr(PR_PAPER, solid(paper));
        cur_paper = paper;
    }

    put(CMD_AMOVE);
    put(col * CELL_W);
    put((uint16_t)-(row * CELL_H));

    /*
     * The pattern pointers, as Steve's monitor sets them: drawing moves
     * the pointer, so that's set for each character; the start and end
     * stay as they are, so they're set once
     */
    wpr(PR_PATTERN_PTR, 0);
    if (!pattern_set) {
        wpr(PR_PATTERN_START, 0);
        wpr(PR_PATTERN_END, PATTERN_END);
        pattern_set = YES;
    }

    // The glyph, unless it's the one already in the pattern RAM
    if (loaded_glyph != c->ch) {
        put(CMD_WPTN);
        put(CELL_W);
        for (int i = 0; i < CELL_W; i++) {
            put(g[i]);
        }
        loaded_glyph = c->ch;
    }

    put(CMD_PTN);
    put(PTN_SIZE);
}

/*
 * Draw a row's cells from..end-1: characters one by one, but each run of
 * spaces in one background colour as one fill. Spaces in skip_bg (-1:
 * none) are left alone (the row's already that colour).
 */
static void draw_span(int row, int from, int end, int skip_bg) {
    int col = from;

    while (col < end) {
        if (cells[row][col].ch == ' ') {
            uint8_t run_bg = cells[row][col].attr >> 4;
            int run_end = col + 1;

            while ((run_end < end) && (cells[row][run_end].ch == ' ') &&
                   ((cells[row][run_end].attr >> 4) == run_bg)) {
                run_end++;
            }
            if (run_bg != skip_bg) {
                clear_span(row, col, run_end, run_bg);
            }
            col = run_end;
        }
        else {
            draw_cell(row, col, NO);
            col++;
        }
    }
}

/* Redraw a row from column `from` on (blank cells by clearing) */
static void redraw_row(int row, int from) {
    uint8_t row_bg = cells[row][TERM_COLS - 1].attr >> 4;
    int end = TERM_COLS;

    // Trailing blanks in one colour: one CLR
    while ((end > from) && (cells[row][end - 1].ch == ' ') &&
           ((cells[row][end - 1].attr >> 4) == row_bg)) {
        end--;
    }
    draw_span(row, from, end, -1);
    clear_span(row, end, TERM_COLS, row_bg);
}

static void redraw_all(void) {
    clear_rows(0, TERM_ROWS, DEFAULT_BG);
    for (int row = 0; row < TERM_ROWS; row++) {
        draw_span(row, 0, TERM_COLS, DEFAULT_BG);
    }
}

/* ------------------------------------------------------------------ */
/* The text                                                            */
/* ------------------------------------------------------------------ */

static void hide_cursor(void) {
    if (cursor_drawn) {
        cursor_drawn = NO;
        draw_cell(cy, cx, NO);
    }
}

static void update_attr(void) {
    uint8_t f = fg | (bold ? 8 : 0);
    uint8_t b = bg;

    if (reverse) {
        uint8_t t = f;
        f = b;
        b = t;
    }
    attr = (uint8_t)((b << 4) | f);
}

/* Blank cells take the current colours (the foreground shows the cursor) */
static void blank_cells(int row, int from, int to) {
    for (int col = from; col < to; col++) {
        cells[row][col].ch = ' ';
        cells[row][col].attr = attr;
    }
}

/* Move the whole screen up a row */
static void scroll_up(void) {
    // The top row's kept to look back at (not a program's alternate screen's)
    if (!alternate) {
        memcpy(history[history_next], cells[0], sizeof(cells[0]));
        history_next = (history_next + 1) % HISTORY_ROWS;
        if (history_count < HISTORY_ROWS) {
            history_count++;
        }
    }

    memmove(&cells[0], &cells[1], sizeof(cells[0]) * (TERM_ROWS - 1));
    blank_cells(TERM_ROWS - 1, 0, TERM_COLS);

    if (base + ROW_WORDS + SCREEN_WORDS > VRAM_WORDS) {
        /*
         * The end of video memory: back to the start. Redraw there first,
         * while the screen's still showing the end (they're far apart),
         * and only then show it, or what was left there long ago is seen
         * while it's redrawn.
         */
        base = 0;
        set_origin(base);
        redraw_all();
        if (active && !wait_status(ACRTC_SR_WFE | ACRTC_SR_CED)) {
            fail();
            return;
        }
        set_start_address(base);
        return;
    }

    // Clear the row about to appear, below the screen, then move down to it
    clear_rows(TERM_ROWS, 1, attr >> 4);
    base += ROW_WORDS;
    set_origin(base);

    // Show it once the clear (and everything before it) is done
    if (active && !wait_status(ACRTC_SR_WFE | ACRTC_SR_CED)) {
        fail();
        return;
    }
    set_start_address(base);
}

/* Down a row, scrolling at the bottom */
static void line_feed(void) {
    if (cy == TERM_ROWS - 1) {
        scroll_up();
    }
    else {
        cy++;
    }
}

/* Up a row, scrolling down at the top (rare: just redraw) */
static void reverse_line_feed(void) {
    if (cy > 0) {
        cy--;
        return;
    }
    memmove(&cells[1], &cells[0], sizeof(cells[0]) * (TERM_ROWS - 1));
    blank_cells(0, 0, TERM_COLS);
    redraw_all();
}

static void put_char(uint8_t ch) {
    if (wrap_pending) {
        wrap_pending = NO;
        cx = 0;
        line_feed();
    }

    // Already on the screen (a program redrawing what's there): nothing to do
    if ((cells[cy][cx].ch != ch) || (cells[cy][cx].attr != attr)) {
        cells[cy][cx].ch = ch;
        cells[cy][cx].attr = attr;
        draw_cell(cy, cx, NO);
    }

    if (cx == TERM_COLS - 1) {
        wrap_pending = YES;
    }
    else {
        cx++;
    }
}

static void clear_screen(void) {
    for (int row = 0; row < TERM_ROWS; row++) {
        blank_cells(row, 0, TERM_COLS);
    }
    clear_rows(0, TERM_ROWS, attr >> 4);
}

/* Lines n onwards move down (insert) or up (delete) by count */
static void insert_delete_lines(int count, bool_t insert) {
    int n = TERM_ROWS - cy;

    if (count > n) {
        count = n;
    }
    if (insert) {
        memmove(&cells[cy + count], &cells[cy], sizeof(cells[0]) * (n - count));
        for (int r = cy; r < cy + count; r++) {
            blank_cells(r, 0, TERM_COLS);
        }
    }
    else {
        memmove(&cells[cy], &cells[cy + count], sizeof(cells[0]) * (n - count));
        for (int r = TERM_ROWS - count; r < TERM_ROWS; r++) {
            blank_cells(r, 0, TERM_COLS);
        }
    }
    for (int r = cy; r < TERM_ROWS; r++) {
        redraw_row(r, 0);
    }
}

/* Characters at the cursor move right (insert) or left (delete) */
static void insert_delete_chars(int count, bool_t insert) {
    int n = TERM_COLS - cx;

    if (count > n) {
        count = n;
    }
    if (insert) {
        memmove(&cells[cy][cx + count], &cells[cy][cx], sizeof(cell_t) * (n - count));
        blank_cells(cy, cx, cx + count);
    }
    else {
        memmove(&cells[cy][cx], &cells[cy][cx + count], sizeof(cell_t) * (n - count));
        blank_cells(cy, TERM_COLS - count, TERM_COLS);
    }
    redraw_row(cy, cx);
}

static int clamp(int v, int lo, int hi) {
    return (v < lo) ? lo : (v > hi) ? hi : v;
}

static void move_to(int row, int col) {
    cy = clamp(row, 0, TERM_ROWS - 1);
    cx = clamp(col, 0, TERM_COLS - 1);
    wrap_pending = NO;
}

/* ANSI colour numbers (black, red, green, yellow, ...) as CGA ones */
static const uint8_t ansi_to_cga[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };

static void select_graphic_rendition(void) {
    if (num_params == 0) {
        params[0] = 0;
        num_params = 1;
    }

    for (int i = 0; i < num_params; i++) {
        int p = params[i];

        if (p == 0) {
            fg = DEFAULT_FG;
            bg = DEFAULT_BG;
            bold = reverse = NO;
        }
        else if (p == 1) bold = YES;
        else if ((p == 2) || (p == 22)) bold = NO;
        else if (p == 7) reverse = YES;
        else if (p == 27) reverse = NO;
        else if ((p >= 30) && (p <= 37)) fg = ansi_to_cga[p - 30];
        else if (p == 39) fg = DEFAULT_FG;
        else if ((p >= 40) && (p <= 47)) bg = ansi_to_cga[p - 40];
        else if (p == 49) bg = DEFAULT_BG;
        else if ((p >= 90) && (p <= 97)) fg = ansi_to_cga[p - 90] | 8;
        else if ((p >= 100) && (p <= 107)) bg = ansi_to_cga[p - 100] | 8;
    }
    update_attr();
}

/*
 * The alternate screen: the text is kept, and the screen starts again,
 * clear, at the beginning of video memory, so a program can draw on it
 */
static void enter_alternate(void) {
    if (alternate) {
        return;
    }

    memcpy(main_cells, cells, sizeof(cells));
    main_x = cx;
    main_y = cy;
    main_fg = fg;
    main_bg = bg;
    main_bold = bold;
    main_reverse = reverse;
    main_cursor_enabled = cursor_enabled;

    alternate = YES;
    alternate_owner = program_running ? current_program_pid : 0;

    base = 0;
    set_origin(base);
    set_start_address(base);
    clear_screen();
    move_to(0, 0);
}

/* Back to the main screen: its palette, text and cursor */
static void leave_alternate(void) {
    if (!alternate) {
        return;
    }
    alternate = NO;

    acrtc_palette_reset();

    memcpy(cells, main_cells, sizeof(cells));
    fg = main_fg;
    bg = main_bg;
    bold = main_bold;
    reverse = main_reverse;
    cursor_enabled = main_cursor_enabled;
    update_attr();
    forget_card_state();        // a program may have drawn on the card

    TERM_REG_WRITE(AR_FIFO, 0);
    base = 0;
    set_origin(base);
    set_start_address(base);
    redraw_all();
    move_to(main_y, main_x);
}

/* Parameter i, or def if it's missing or 0 */
static int param(int i, int def) {
    return ((i < num_params) && (params[i] != 0)) ? params[i] : def;
}

static void control_sequence(uint8_t final) {
    int n = param(0, 1);

    if (private_seq) {
        // ?25h / ?25l: show or hide the cursor
        if ((params[0] == 25) && ((final == 'h') || (final == 'l'))) {
            cursor_enabled = (final == 'h');
        }
        // ?1049h / ?1049l (and the older ?47, ?1047): the alternate screen
        else if ((params[0] == 1049) || (params[0] == 1047) || (params[0] == 47)) {
            if (final == 'h') {
                enter_alternate();
            }
            else if (final == 'l') {
                leave_alternate();
            }
        }
        // Anything else is ignored
        return;
    }

    switch (final) {
        case 'A': move_to(cy - n, cx); break;
        case 'B': move_to(cy + n, cx); break;
        case 'C': move_to(cy, cx + n); break;
        case 'D': move_to(cy, cx - n); break;
        case 'E': move_to(cy + n, 0); break;
        case 'F': move_to(cy - n, 0); break;
        case 'G': move_to(cy, n - 1); break;
        case 'd': move_to(n - 1, cx); break;

        case 'H':
        case 'f':
            move_to(param(0, 1) - 1, param(1, 1) - 1);
            break;

        case 'J':
            switch ((num_params > 0) ? params[0] : 0) {
                case 0:                 // to the end of the screen
                    blank_cells(cy, cx, TERM_COLS);
                    clear_span(cy, cx, TERM_COLS, attr >> 4);
                    for (int r = cy + 1; r < TERM_ROWS; r++) {
                        blank_cells(r, 0, TERM_COLS);
                    }
                    if (cy + 1 < TERM_ROWS) {
                        clear_rows(cy + 1, TERM_ROWS - cy - 1, attr >> 4);
                    }
                    break;
                case 1:                 // from the start of the screen
                    for (int r = 0; r < cy; r++) {
                        blank_cells(r, 0, TERM_COLS);
                    }
                    if (cy > 0) {
                        clear_rows(0, cy, attr >> 4);
                    }
                    blank_cells(cy, 0, cx + 1);
                    clear_span(cy, 0, cx + 1, attr >> 4);
                    break;
                default:                // all of it
                    clear_screen();
                    break;
            }
            break;

        case 'K': {
            int from = 0, to = TERM_COLS;

            switch ((num_params > 0) ? params[0] : 0) {
                case 0: from = cx; break;
                case 1: to = cx + 1; break;
                default: break;
            }
            blank_cells(cy, from, to);
            clear_span(cy, from, to, attr >> 4);
            break;
        }

        case 'L': insert_delete_lines(n, YES); break;
        case 'M': insert_delete_lines(n, NO); break;
        case '@': insert_delete_chars(n, YES); break;
        case 'P': insert_delete_chars(n, NO); break;

        case 'X': {
            int to = clamp(cx + n, 0, TERM_COLS);

            blank_cells(cy, cx, to);
            clear_span(cy, cx, to, attr >> 4);
            break;
        }

        case 'm':
            select_graphic_rendition();
            break;

        case 's':
            saved_x = cx;
            saved_y = cy;
            break;

        case 'u':
            move_to(saved_y, saved_x);
            break;

        default:                        // n (reports), r (regions), ...: ignored
            break;
    }
}

static void save_state(void) {
    saved_x = cx;
    saved_y = cy;
    saved_fg = fg;
    saved_bg = bg;
    saved_bold = bold;
    saved_reverse = reverse;
}

static void restore_state(void) {
    move_to(saved_y, saved_x);
    fg = saved_fg;
    bg = saved_bg;
    bold = saved_bold;
    reverse = saved_reverse;
    update_attr();
}

static void reset(void) {
    fg = DEFAULT_FG;
    bg = DEFAULT_BG;
    bold = reverse = NO;
    cursor_enabled = YES;
    update_attr();
    clear_screen();
    move_to(0, 0);
}

static void output(uint8_t ch) {
    switch (state) {
        case ST_ESC:
            state = ST_NORMAL;
            switch (ch) {
                case '[':
                    state = ST_CSI;
                    num_params = 0;
                    params[0] = 0;
                    private_seq = NO;
                    break;
                case '7': save_state(); break;
                case '8': restore_state(); break;
                case 'D': line_feed(); break;
                case 'E': cx = 0; line_feed(); break;
                case 'M': reverse_line_feed(); break;
                case 'c': reset(); break;
                default: break;
            }
            return;

        case ST_CSI:
            if ((ch >= '0') && (ch <= '9')) {
                if (num_params == 0) {
                    num_params = 1;
                }
                if (params[num_params - 1] < 10000) {
                    params[num_params - 1] = params[num_params - 1] * 10 + (ch - '0');
                }
            }
            else if (ch == ';') {
                if (num_params == 0) {
                    num_params = 1;             // an empty first parameter
                }
                if (num_params < MAX_PARAMS) {
                    params[num_params++] = 0;
                }
            }
            else if ((ch == '?') && (num_params == 0)) {
                private_seq = YES;
            }
            else if ((ch >= 0x40) && (ch <= 0x7e)) {
                state = ST_NORMAL;
                control_sequence(ch);
            }
            else if (ch == 0x1b) {
                state = ST_ESC;                 // a new sequence
            }
            else if (ch < 0x20) {
                // Control characters inside a sequence take effect
                state = ST_CSI;
            }
            return;

        case ST_NORMAL:
            break;
    }

    switch (ch) {
        case 0x1b: state = ST_ESC; break;
        case '\r': cx = 0; wrap_pending = NO; break;
        case '\n':
        case 0x0b:
        case 0x0c: line_feed(); break;
        case '\b':
            if (cx > 0) {
                cx--;
            }
            wrap_pending = NO;
            break;
        case '\t':
            move_to(cy, (cx | 7) + 1);
            break;
        default:
            if ((ch >= 0x20) && (ch != 0x7f)) {
                put_char(ch);
            }
            break;
    }
}

/* ------------------------------------------------------------------ */
/* For the rest of Mega-DOS                                            */
/* ------------------------------------------------------------------ */

/* Turn the font's rows into columns, for the pattern RAM */
static void build_glyphs(void) {
    const hd63484_font_t *f = &TERM_FONT;

    memset(glyphs, 0, sizeof(glyphs));
    memset(glyph_rows, 0, sizeof(glyph_rows));
    for (int n = 0; n < 16; n++) {
        nibble_mask[n] = 0;
        for (int i = 0; i < 4; i++) {
            if (n & (8 >> i)) {
                nibble_mask[n] |= (uint16_t)(0xf << (4 * i));
            }
        }
    }
    for (int ch = f->first; ch <= f->last; ch++) {
        const uint8_t *rows = &f->data[(ch - f->first) * f->height];

        for (int y = 0; (y < f->height) && (y < CELL_H); y++) {
            glyph_rows[ch][y] = rows[y];
            for (int x = 0; x < CELL_W; x++) {
                if (rows[y] & (0x80 >> x)) {
                    glyphs[ch][x] |= (uint16_t)(1u << y);
                }
            }
        }
    }
}

/*
 * Start the terminal on a freshly set up card (start address 0): clear the
 * screen and draw what was on it before, if anything.
 */
void acrtc_term_start(void) {
    static bool_t built;

    if (!built) {
        build_glyphs();
        for (int row = 0; row < TERM_ROWS; row++) {
            for (int col = 0; col < TERM_COLS; col++) {
                cells[row][col].ch = ' ';
                cells[row][col].attr = (DEFAULT_BG << 4) | DEFAULT_FG;
            }
        }
        update_attr();
        built = YES;
    }

    // A program's screen left behind ("video init" after a break, say): the text back
    if (alternate) {
        alternate = NO;
        memcpy(cells, main_cells, sizeof(cells));
        cursor_enabled = main_cursor_enabled;
    }

    active = YES;
    busy = NO;
    state = ST_NORMAL;
    cursor_drawn = NO;
    forget_card_state();
    base = 0;
    view_back = 0;
    view_pages = 0;
    view_return = NO;

    TERM_REG_WRITE(AR_FIFO, 0);         // the address register on the FIFO
    set_origin(base);
    set_start_address(base);
    redraw_all();
}

void acrtc_term_stop(void) {
    active = NO;
}

bool_t acrtc_term_active(void) {
    return active;
}

/*
 * The color command: the colours text is drawn in when nothing (SGR) says
 * otherwise. Everything on the screen is put in them, as DOS's COLOR does.
 */
void acrtc_term_set_colours(uint8_t new_fg, uint8_t new_bg) {
    const uint8_t attr = (uint8_t)(((new_bg & 0x0f) << 4) | (new_fg & 0x0f));

    default_fg = new_fg & 0x0f;
    default_bg = new_bg & 0x0f;
    if (!active || busy) {
        return;
    }

    busy = YES;
    view_screen();
    hide_cursor();
    fg = default_fg;
    bg = default_bg;
    bold = reverse = NO;
    update_attr();
    for (int row = 0; row < TERM_ROWS; row++) {
        for (int col = 0; col < TERM_COLS; col++) {
            cells[row][col].attr = attr;
        }
    }
    redraw_all();
    busy = NO;
}

void acrtc_term_get_colours(uint8_t *f, uint8_t *b) {
    *f = default_fg;
    *b = default_bg;
}

/* ------------------------------------------------------------------ */
/* Looking back                                                        */
/* ------------------------------------------------------------------ */

/* Back to showing the screen */
static void view_screen(void) {
    if (view_back != 0) {
        view_back = 0;
        set_start_address(base);
    }
}

/*
 * Show the page view_back rows up from the screen: drawn in video memory
 * clear of the screen and of the row below it (where the next scroll
 * draws), either above the screen or below it
 */
static void view_draw(void) {
    static cell_t screen_cells[TERM_ROWS][TERM_COLS];
    const uint32_t screen_base = base;

    memcpy(screen_cells, cells, sizeof(cells));
    for (int row = 0; row < TERM_ROWS; row++) {
        const int back = view_back - row;      // rows above the screen's top, if > 0

        if (back > 0) {
            memcpy(cells[row], history[(history_next - back + HISTORY_ROWS) % HISTORY_ROWS],
                   sizeof(cells[0]));
        }
        else {
            memcpy(cells[row], screen_cells[-back], sizeof(cells[0]));
        }
    }

    base = (screen_base >= SCREEN_WORDS) ? 0 : screen_base + SCREEN_WORDS + ROW_WORDS;
    set_origin(base);
    // Row by row over what's there, without clearing it first: paging
    // again redraws the page that's showing, and a clear would flash
    for (int row = 0; row < TERM_ROWS; row++) {
        redraw_row(row, 0);
    }
    if (wait_status(ACRTC_SR_WFE | ACRTC_SR_CED)) {
        set_start_address(base);
    }

    memcpy(cells, screen_cells, sizeof(cells));
    base = screen_base;
    set_origin(base);

    if (!active) {
        set_start_address(base);        // (it failed: the screen, as it was)
    }
}

/*
 * Shift+Page Up (pages 1) or Page Down (-1), from the keyboard's
 * interrupt: NO if there's nothing to look back at (the screen isn't in
 * use, or a program has its alternate screen), so the key goes to the
 * program as usual
 */
bool_t acrtc_term_look_back(int pages) {
    if (!active || alternate || (console_out != CON_SCREEN)) {
        return NO;
    }
    view_return = NO;
    view_pages += pages;
    return YES;
}

/* Another key (from the keyboard's interrupt): back to the screen */
void acrtc_term_look_back_end(void) {
    view_pages = 0;
    view_return = YES;
}

/* Carry out what the keys asked for (not busy) */
static void look_back(void) {
    lock_state_t sr;
    int pages;
    bool_t to_screen;
    int back;

    LOCK(sr);
    pages = view_pages;
    to_screen = view_return;
    view_pages = 0;
    view_return = NO;
    UNLOCK(sr);

    if (alternate || to_screen) {
        view_screen();
        return;
    }
    if (pages == 0) {
        return;
    }

    back = clamp(view_back + (pages * VIEW_STEP), 0, history_count);
    if (back == view_back) {
        return;
    }
    if (back == 0) {
        view_screen();
        return;
    }
    view_back = back;
    view_draw();
}

/* A character written to the console */
void acrtc_term_putc(int ch) {
    if (!active || busy) {
        return;
    }
    busy = YES;
    view_pages = 0;             // output: the screen, not what's gone before
    view_return = NO;
    view_screen();
    hide_cursor();
    output((uint8_t)ch);
    busy = NO;
}

/*
 * A program has ended. If it left the console on the alternate screen
 * (broken off, or crashed, before it could put it back), put it back.
 */
void acrtc_term_program_ended(pid_t pid) {
    if (!active || busy || !alternate || (alternate_owner != pid)) {
        return;
    }
    busy = YES;
    acrtc_abort();              // it may have stopped part way through a command
    forget_card_state();
    hide_cursor();
    state = ST_NORMAL;
    leave_alternate();
    busy = NO;
}

/*
 * Write cells row, col..col+n-1 straight into video memory: one DMA write
 * (DWT) of n * 2 words by 16 lines, the pixels made here from the font
 */
static void write_cells(int row, int col, int n) {
    set_rwp(base + (uint32_t)row * ROW_WORDS + col * CELL_WORDS);
    put(CMD_DWT);
    put(n * CELL_WORDS - 1);
    put((uint16_t)-(CELL_H - 1));

    for (int y = 0; y < CELL_H; y++) {
        for (int i = 0; i < n; i++) {
            const cell_t *c = &cells[row][col + i];
            const uint8_t bits = glyph_rows[c->ch][y];
            const uint16_t ink = solid(c->attr & 0x0f);
            const uint16_t paper = solid(c->attr >> 4);
            const uint16_t left = nibble_mask[bits >> 4];
            const uint16_t right = nibble_mask[bits & 0x0f];

            put((uint16_t)((left & ink) | (~left & paper)));
            put((uint16_t)((right & ink) | (~right & paper)));
        }
    }
}

/*
 * "video speed", what the bus and the card cost on their own: the
 * microseconds for each of SPEED_COUNT reads of the status register, and
 * for each of SPEED_COUNT words through the FIFO that only set a register
 * (the pattern pointer, set for every character anyway) - no drawing
 */
#define SPEED_COUNT 20000L

void acrtc_term_speed_parts(long *status_ns, long *word_ns) {
    volatile uint8_t sink = 0;
    uint32_t start;

    *status_ns = *word_ns = -1;
    if (!active || busy) {
        return;
    }
    busy = YES;
    wait_status(ACRTC_SR_CED | ACRTC_SR_WFE);

    start = bios_ticks();
    for (long n = 0; n < SPEED_COUNT; n++) {
        sink += TERM_STATUS();
    }
    *status_ns = (long)(bios_ticks() - start) * 1000000L / SPEED_COUNT;

    start = bios_ticks();
    for (long n = 0; n < SPEED_COUNT / 2; n++) {
        wpr(PR_PATTERN_PTR, 0);
    }
    wait_status(ACRTC_SR_CED | ACRTC_SR_WFE);
    *word_ns = (long)(bios_ticks() - start) * 1000000L / SPEED_COUNT;

    (void)sink;
    busy = NO;
}

static const char speed_text[] = "The quick brown fox jumps over the lazy dog: 0123456789. ";

static uint8_t speed_char(int row, int col) {
    return (uint8_t)speed_text[(row * 7 + col) % (sizeof(speed_text) - 1)];
}

/*
 * "video speed": a screenful of text (all but the last row, which is for
 * the answers), drawn on a clear screen in each of the ACRTC_SPEED_WAYS
 * ways, and timed until the card has finished: ms[] (the milliseconds),
 * and the characters each time in *chars. NO if the screen isn't in use.
 *
 *   0  as now: each character drawn by the card from the pattern RAM (PTN)
 *   1  each character's pixels written straight into video memory (DWT)
 *   2  the same, a row of characters at a time
 */
bool_t acrtc_term_speed_test(long ms[ACRTC_SPEED_WAYS], int *chars) {
    const int rows = TERM_ROWS - 1;
    uint32_t start;

    if (!active || busy) {
        return NO;
    }
    busy = YES;
    hide_cursor();

    for (int way = 0; way < ACRTC_SPEED_WAYS; way++) {
        clear_screen();
        wait_status(ACRTC_SR_CED | ACRTC_SR_WFE);

        start = bios_ticks();
        for (int row = 0; row < rows; row++) {
            if (way == 0) {
                move_to(row, 0);
                for (int col = 0; col < TERM_COLS; col++) {
                    put_char(speed_char(row, col));
                }
            }
            else {
                for (int col = 0; col < TERM_COLS; col++) {
                    cells[row][col].ch = speed_char(row, col);
                    cells[row][col].attr = attr;
                    if (way == 1) {
                        write_cells(row, col, 1);
                    }
                }
                if (way == 2) {
                    write_cells(row, 0, TERM_COLS);
                }
            }
        }
        wait_status(ACRTC_SR_CED | ACRTC_SR_WFE);
        ms[way] = (long)(bios_ticks() - start);
    }

    move_to(TERM_ROWS - 1, 0);
    wrap_pending = NO;
    busy = NO;

    *chars = rows * TERM_COLS;
    return YES;
}

/* The console is waiting for input: look back, if asked, and show the cursor */
void acrtc_term_idle(void) {
    if (!active || busy) {
        return;
    }
    if ((view_pages != 0) || view_return) {
        busy = YES;
        look_back();
        busy = NO;
    }
    if (cursor_drawn || !cursor_enabled) {
        return;
    }
    busy = YES;
    cursor_drawn = YES;
    draw_cell(cy, cx, YES);
    busy = NO;
}
