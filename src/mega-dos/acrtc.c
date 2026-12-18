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
 * Start-up for the ACRTC-3 video card: VGA 640x480 in 16 colours, and a
 * "proof of life" screen.
 *
 * The card (schematic ACRTC-3 rev 1.0):
 *
 *   HD63484 ACRTC (IC2)   at $AA0000: RS = A1, so $AA0000 is the address
 *                         register (write) / status (read) and $AA0002 the
 *                         data register. 16-bit accesses only.
 *   HD63485 GMIC (IC3)    the DRAM controller. It makes the ACRTC's 2CLK
 *                         from the 25.175MHz dot clock, and is strapped for
 *                         dual access (DAM high).
 *   HD63486 GVAC x 2      shift the pixels out: 64-bit memory (16 x 64Kx4
 *   (IC11, IC20)          DRAMs, 512KB), 4 bits per pixel, so 16 pixels for
 *                         each display access.
 *   KDA0476 RAMDAC (IC10) at $A90000: RS0 = A1, RS1 = A2, data on D0-D7.
 *                         The pixel's 4 bits are P0-P3 (P4-P7 are tied low).
 *
 * The register values are the ones Steve Crompton's monitor (system ROM
 * v2.05) uses for its 640x480 16-colour mode, which works on this card.
 *
 * So the ACRTC runs in interleaved (dual access) mode with the graphic
 * address incremented by 4 words per display cycle (GAI +4), as in the
 * colour example in Hitachi's ACRTC application note, at 4 bits per pixel.
 * A display cycle is two memory cycles, so a memory cycle is 8 dots, and
 * the ACRTC's horizontal timing is in those. VGA's 800 dots per line is
 * 100 memory cycles.
 *
 * Drawing uses only WPR (to set the read/write pointer) and WT (write a
 * word), and every wait on the ACRTC has a limit, so a card that doesn't
 * behave can't stop the boot.
 */

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "micromon.h"
#include "acrtc.h"
#include "console.h"
#include "devices/fonts.h"
#include "devices/pit.h"

/* The ACRTC's registers */
#define AR_FIFO         0x00    // the FIFOs
#define AR_CCR          0x02    // command control
#define AR_OMR          0x04    // operation mode
#define AR_DCR          0x06    // display control
#define AR_HSR          0x82    // horizontal sync: HC-1 [15:8], HSW [4:0]
#define AR_HDR          0x84    // horizontal display: HDS-1 [15:8], HDW-1 [7:0]
#define AR_RCR          0x80    // raster count (read only)
#define AR_VSR          0x86    // vertical cycle: VC [11:0]
#define AR_VDR          0x88    // vertical display: VDS [15:8], VSW [4:0]
#define AR_SP1          0x8a    // base screen height
#define AR_BCR          0x90    // blink control
#define AR_GCR_X        0x98    // graphic cursor
#define AR_GCR_YS       0x9a
#define AR_GCR_YE       0x9c
#define AR_MWR1         0xca    // base screen memory width
#define AR_SARH1        0xcc    // base screen start address
#define AR_SARL1        0xce
#define AR_BCUR1        0xe0    // block cursors
#define AR_BCA1         0xe2
#define AR_BCUR2        0xe4
#define AR_BCA2         0xe6
#define AR_CDR          0xe8    // cursor definition
#define AR_ZFR          0xea    // zoom factor

/* Operation mode */
#define OMR_MIS         0x8000  // master
#define OMR_STR         0x4000  // start
#define OMR_GAI_4       (2<<4)  // graphic address +4 words

/*
 * Display control: base screen displayed. The low byte (ATR) is output by
 * the ACRTC for the video hardware; Steve's monitor sets $0B for 16 colours
 * ($03 for 4, $08 or $00 for 2), which sets the card's GVACs up to match
 */
#define DCR_DSP         0x8000
#define DCR_SE1         0x4000
#define DCR_ATR_16      0x0b

/* Command control: graphic bit mode 2, 4 bits per pixel */
#define CCR_GBM_4BPP    (2<<8)

/* Commands, and drawing parameter registers */
#define CMD_WPR         0x0800  // | register: write parameter register
#define CMD_WT          0x4800  // write the word at RWP, RWP++
#define PR_MASK         0x04
#define PR_RWPH         0x0c
#define PR_RWPL         0x0d

/* The screen */
#define SCREEN_W        640
#define SCREEN_H        480
#define MEM_WIDTH       (SCREEN_W / 4)  // words per raster, at 4 bits per pixel

/*
 * VGA timing: horizontal in memory cycles, vertical in rasters. In dual
 * access mode a memory cycle is 8 dots; "video init single" tries single
 * access, for a GMIC that makes 2CLK at dot/8 (16 dots a memory cycle),
 * with the horizontal counts halved.
 */
typedef struct {
    const char *name;
    uint16_t omr_acm;
    uint16_t h_total, h_sync, h_back, h_display;
} h_timing_t;

static const h_timing_t h_timings[] = {
    /*
     * As Steve Crompton's monitor (system ROM v2.05) sets them: HSR $630C,
     * HDR $024F for VGA, and HSR $3103, HDR $0127 for its other mode
     */
    { "dual",   (2<<2), 100, 12, 3, 80 },
    { "single", (0<<2), 50,  3,  2, 40 },
};

static const h_timing_t *h_timing = &h_timings[0];

bool_t acrtc_console;
static bool_t card_ok;          // acrtc_init() last worked

#define V_TOTAL         525
#define V_SYNC          2
#define V_BACK          32      // VDR $2002, as Steve's monitor
#define V_DISPLAY       480

#define POLL_LIMIT      200000

static volatile uint16_t * const ac_ar = acrtc_address;
static volatile uint16_t * const ac_sr = acrtc_status;
static volatile uint16_t * const ac_dr = acrtc_data;

/* The RAMDAC's registers (RS1:RS0), on the low byte of the bus */
#define DAC_WRITE_ADDR  0
#define DAC_PALETTE     1
#define DAC_PIXEL_MASK  2

static void dac_write(int reg, uint8_t val) {
    volatile uint16_t *p = (volatile uint16_t *)(ramdac_base + 2*reg);
    *p = val;
    /* The DAC wants a few dot clocks between accesses */
    for (volatile int i = 0; i < 4; i++) {
    }
}

static void reg_write(uint16_t reg, uint16_t val) {
    *ac_ar = reg;
    *ac_dr = val;
}

static uint8_t status(void) {
    return (uint8_t)(*ac_sr & 0xff);
}

/* Wait until (status & mask) == mask; NO if it doesn't happen */
static bool_t wait_status(uint8_t mask) {
    for (long n = 0; n < POLL_LIMIT; n++) {
        if ((status() & mask) == mask) {
            return YES;
        }
    }
    return NO;
}

/* One word into the write FIFO (the address register must select it) */
static bool_t fifo_put(uint16_t w) {
    if (!wait_status(ACRTC_SR_WFR)) {
        return NO;
    }
    *ac_dr = w;
    return YES;
}

/* Set the read/write pointer to a word address in the base screen */
static bool_t set_rwp(uint32_t addr) {
    uint16_t hi = (1 << 14) | ((addr >> 12) & 0xff);   // DN = 1: base screen
    uint16_t lo = (addr & 0xfff) << 4;

    return fifo_put(CMD_WPR | PR_RWPH) && fifo_put(hi) &&
           fifo_put(CMD_WPR | PR_RWPL) && fifo_put(lo);
}

/*
 * The palette: the CGA colours, as Steve's monitor loads them (pixel bit 0
 * is blue, 1 green, 2 red, 3 intensity), 6-bit values. Only P0-P3 are
 * wired, so the pixel mask is $0F.
 */
static const uint8_t cga_palette[16][3] = {
    { 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0xaa }, { 0x00, 0xaa, 0x00 }, { 0x00, 0xaa, 0xaa },
    { 0xaa, 0x00, 0x00 }, { 0xaa, 0x00, 0xaa }, { 0xaa, 0x55, 0x00 }, { 0xaa, 0xaa, 0xaa },
    { 0x55, 0x55, 0x55 }, { 0x55, 0x55, 0xff }, { 0x55, 0xff, 0x55 }, { 0x55, 0xff, 0xff },
    { 0xff, 0x55, 0x55 }, { 0xff, 0x55, 0xff }, { 0xff, 0xff, 0x55 }, { 0xff, 0xff, 0xff },
};

/*
 * The palette the console uses: the CGA colours, until the palette command
 * changes them. 8-bit values; the DAC takes the top 6 bits.
 */
static uint8_t palette[16][3];
static bool_t palette_set = NO;

static void palette_load(void) {
    dac_write(DAC_PIXEL_MASK, 0x0f);
    dac_write(DAC_WRITE_ADDR, 0);
    for (int i = 0; i < 16; i++) {
        for (int c = 0; c < 3; c++) {
            dac_write(DAC_PALETTE, palette[i][c] >> 2);
        }
    }
}

static void palette_init(void) {
    if (!palette_set) {
        memcpy(palette, cga_palette, sizeof(palette));
        palette_set = YES;
    }
    palette_load();
}

// The console's colours back (after a program has loaded its own)
void acrtc_palette_reset(void) {
    palette_init();
}

/*
 * Stop whatever the card is doing and empty its FIFOs: a program that
 * drew on it may have been stopped part way through sending a command,
 * and what's sent next would be taken as the rest of it
 */
void acrtc_abort(void) {
    reg_write(AR_CCR, ACRTC_CCR_ABT | CCR_GBM_4BPP);
    reg_write(AR_CCR, CCR_GBM_4BPP);
    (void)wait_status(ACRTC_SR_CED);
    *ac_ar = AR_FIFO;
}

static bool_t parse_byte(const char *s, long max, uint8_t *out) {
    char *end;
    long n = strtol(s, &end, 0);

    if ((*s == EOS) || (*end != EOS) || (n < 0) || (n > max)) {
        return NO;
    }
    *out = (uint8_t)n;
    return YES;
}

/*
 * A swatch of an entry's colour: two spaces on it as the background. On
 * the screen that's the entry itself (the terminal's background colours
 * are the 16 entries: ANSI's 8, and their bright versions, in CGA order).
 * A serial terminal has its own colours, so it's sent the RGB instead
 * (24-bit colour, which most terminal programs understand), as the
 * RAMDAC shows it: its 6 bits, scaled back up to 8.
 */
static void show_swatch(int i) {
    static const uint8_t cga_to_ansi[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };

    if (console_out == CON_SCREEN) {
        printk("\033[%dm  \033[49m", ((i & 8) ? 100 : 40) + cga_to_ansi[i & 7]);
    }
    else {
        int rgb[3];

        for (int c = 0; c < 3; c++) {
            int six = palette[i][c] >> 2;
            rgb[c] = (six << 2) | (six >> 4);
        }
        printk("\033[48;2;%d;%d;%dm  \033[49m", rgb[0], rgb[1], rgb[2]);
    }
}

static void show_palette_entry(int i) {
    printk("%2d: ", i);
    show_swatch(i);
    printk(" %3d %3d %3d%s\n", palette[i][0], palette[i][1], palette[i][2],
           (memcmp(palette[i], cga_palette[i], 3) == 0) ? "" : "  (changed)");
}

/*
 * palette                        list the 16 entries
 * palette <n>                    one of them
 * palette <n> <red> <green> <blue>   change one (0-255 each)
 * palette reset                  the CGA colours back
 */
void handle_palette_command(int argc, char *argv[]) {
    uint8_t n, rgb[3];

    if (!acrtc3_present) {
        command_failed();
        printk("There's no ACRTC3 card\n");
        return;
    }
    if (!palette_set) {
        memcpy(palette, cga_palette, sizeof(palette));
        palette_set = YES;
    }

    if (argc == 1) {
        printk("        red green blue\n");
        for (int i = 0; i < 16; i++) {
            show_palette_entry(i);
        }
        return;
    }

    if ((argc == 2) && (strcmp(argv[1], "reset") == 0)) {
        memcpy(palette, cga_palette, sizeof(palette));
        palette_load();
        return;
    }

    if (((argc != 2) && (argc != 5)) || !parse_byte(argv[1], 15, &n)) {
        command_failed();
        printk("usage: %s [<entry 0-15> [<red> <green> <blue>]] | reset\n", argv[0]);
        printk("(red, green and blue 0-255; the RAMDAC uses the top 6 bits)\n");
        return;
    }

    if (argc == 2) {
        show_palette_entry(n);
        return;
    }

    for (int c = 0; c < 3; c++) {
        if (!parse_byte(argv[2 + c], 255, &rgb[c])) {
            command_failed();
            printk("%s: '%s' isn't 0 to 255\n", argv[0], argv[2 + c]);
            return;
        }
    }
    memcpy(palette[n], rgb, 3);

    dac_write(DAC_WRITE_ADDR, n);
    for (int c = 0; c < 3; c++) {
        dac_write(DAC_PALETTE, rgb[c] >> 2);
    }
}

static void crtc_init(void) {
    /* Abort: stops drawing and empties the FIFOs */
    reg_write(AR_CCR, ACRTC_CCR_ABT);

    /* Stopped while it's set up */
    reg_write(AR_OMR, OMR_MIS | OMR_GAI_4 | h_timing->omr_acm);

    reg_write(AR_HSR, ((h_timing->h_total - 1) << 8) | h_timing->h_sync);
    reg_write(AR_HDR, ((h_timing->h_back - 1) << 8) | (h_timing->h_display - 1));
    reg_write(AR_VSR, V_TOTAL);
    reg_write(AR_VDR, (V_BACK << 8) | V_SYNC);
    reg_write(AR_SP1, V_DISPLAY);
    reg_write(AR_BCR, 0);

    reg_write(AR_MWR1, MEM_WIDTH);
    reg_write(AR_SARH1, 0);
    reg_write(AR_SARL1, 0);

    /* No cursors, no zoom */
    reg_write(AR_GCR_X, 0x5d10);       // as Steve's monitor
    reg_write(AR_GCR_YS, 0);
    reg_write(AR_GCR_YE, 0);
    reg_write(AR_BCUR1, 0);
    reg_write(AR_BCA1, 0);
    reg_write(AR_BCUR2, 0);
    reg_write(AR_BCA2, 0);
    reg_write(AR_CDR, 0xff00);         // as Steve's monitor
    reg_write(AR_ZFR, 0);

    /* Command control (ABT clear, so the FIFOs run), display, and go */
    reg_write(AR_CCR, CCR_GBM_4BPP);
    reg_write(AR_DCR, DCR_DSP | DCR_SE1 | DCR_ATR_16);
    reg_write(AR_OMR, OMR_MIS | OMR_STR | OMR_GAI_4 | h_timing->omr_acm);
}

/*
 * The proof of life screen. Text is drawn a whole word (4 pixels) per
 * font pixel, in colour 15 on 0, so it reads the same whatever order the
 * GVACs shift a word's pixels out in. The bars along the bottom are the
 * 16 colours in order, which shows how the pixel bits reach the DAC.
 */

#define FONT_ROWS       15      // rows per character in med_font
#define MAX_TEXT_WORDS  MEM_WIDTH

typedef struct {
    const char *text;
    int top;                    // first raster
    int scale;                  // rasters per font row
    int left;                   // first word
    int width;                  // in words (font pixels)
} text_line_t;

static int text_width(const char *s) {
    int w = 0;

    for (; *s; s++) {
        int c = (*s < ' ' || *s > '~') ? ' ' : *s;
        w += med_widths[c - ' '];
    }
    return w;
}

/* Is font pixel (col, row) of the line lit? col is from the line's left */
static bool_t text_pixel(const text_line_t *line, int col, int row) {
    for (const char *s = line->text; *s; s++) {
        int c = (*s < ' ' || *s > '~') ? ' ' : *s;
        int w = med_widths[c - ' '];

        if (col < w) {
            uint16_t bits = med_font[(c - ' ') * FONT_ROWS + row];
            return (bits & (0x8000 >> col)) ? YES : NO;
        }
        col -= w;
    }
    return NO;
}

static void place(text_line_t *line, int top, int scale) {
    line->top = top;
    line->scale = scale;
    line->width = text_width(line->text);
    if (line->width > MAX_TEXT_WORDS) {
        line->width = MAX_TEXT_WORDS;
    }
    line->left = (MEM_WIDTH - line->width) / 2;
}

/* The word at (raster, word column) of the proof of life screen */
static uint16_t screen_word(text_line_t *lines, int nlines, int y, int x) {
    /* Colour bars: 16 bars of 10 words, 64 rasters from the bottom */
    if (y >= SCREEN_H - 80 && y < SCREEN_H - 16) {
        return (x / 10) * 0x1111;
    }

    for (int i = 0; i < nlines; i++) {
        text_line_t *l = &lines[i];
        int row = (y - l->top) / l->scale;

        if (y >= l->top && row < FONT_ROWS &&
            x >= l->left && x < l->left + l->width) {
            return text_pixel(l, x - l->left, row) ? 0xffff : 0x0000;
        }
    }
    return 0x0000;
}

static bool_t draw_screen(void) {
    text_line_t lines[2] = {
        { "Mega-DOS", 0, 0, 0, 0 },
        { "ACRTC-3 640x480", 0, 0, 0, 0 },
    };

    place(&lines[0], 110, 4);
    place(&lines[1], 110 + 4*FONT_ROWS + 30, 2);

    *ac_ar = AR_FIFO;
    if (!set_rwp(0)) {
        return NO;
    }

    for (int y = 0; y < SCREEN_H; y++) {
        for (int x = 0; x < MEM_WIDTH; x++) {
            if (!fifo_put(CMD_WT) || !fifo_put(screen_word(lines, 2, y, x))) {
                return NO;
            }
        }
    }

    /* Wait for the FIFO to empty and the last command to finish */
    return wait_status(ACRTC_SR_WFE | ACRTC_SR_CED);
}

/*
 * Set up the card and show the proof of life screen. Prints a line saying
 * how it went. Returns YES if the ACRTC did everything asked of it (which
 * doesn't prove the picture is right: that's what the screen is for).
 */
bool_t acrtc_init(void) {
    const char *msg = "640x480, 16 colours";
    bool_t ok = YES;

    acrtc_term_stop();
    palette_init();
    crtc_init();

    if (acrtc_console) {
        // The console's text terminal: it clears the screen and starts
        acrtc_term_start();
        if (!acrtc_term_active() || !wait_status(ACRTC_SR_WFE | ACRTC_SR_CED)) {
            msg = "the ACRTC stopped responding while drawing";
            ok = NO;
        }
        else {
            msg = "640x480, 16 colours, console 80x30";
        }
    }
    else if (!draw_screen()) {
        msg = "the ACRTC stopped responding while drawing";
        ok = NO;
    }
    else if (status() & ACRTC_SR_CER) {
        msg = "the ACRTC reported a command error";
        ok = NO;
    }

    if (!ok) {
        acrtc_term_stop();
        reg_write(AR_CCR, ACRTC_CCR_ABT | CCR_GBM_4BPP);   // clear it out
    }

    printk("ACRTC3 video: %s (%s access)\n", msg, h_timing->name);
    card_ok = ok;
    return ok;
}

/*
 * The screen's terminal, for the console or //con. If the card's showing
 * the test card, the terminal replaces it (the card's set up already: the
 * terminal just clears the screen and starts). NO if the card isn't
 * there or isn't working.
 */
bool_t acrtc_screen_start(void) {
    if (!acrtc3_present || !card_ok) {
        return NO;
    }
    if (!acrtc_term_active()) {
        acrtc_console = YES;            // and on "video init", from now on
        acrtc_term_start();
        if (!acrtc_term_active() || !wait_status(ACRTC_SR_WFE | ACRTC_SR_CED)) {
            acrtc_term_stop();
            return NO;
        }
    }
    return YES;
}

/*
 * The raster the ACRTC is on. Read again straight away, over and over, the
 * count reads wrongly (mostly 0-31), so each reading waits first: 16
 * status reads, 20-60us of bus cycles, whether or not the cache is on.
 */
static uint16_t raster(void) {
    uint16_t r;

    for (int i = 0; i < 16; i++) {
        (void)*ac_sr;
    }
    *ac_ar = AR_RCR;
    r = *ac_dr;
    return r & 0x0fff;
}

/* Rasters near the bottom and top of the count, for spotting a wrap */
#define WRAP_NEAR       40

/*
 * Measure the frame rate by timing a second's worth of frames from the
 * raster counter (the PI/T ticks every millisecond), and see how high the
 * counter goes. The line rate is the frame rate times the rasters a frame.
 */
static void measure(void) {
    uint32_t frames = 0, first = 0, last_wrap = 0, start, now;
    uint16_t prev, r, top = 0;
    int strays = 0;

    /*
     * Only readings that follow on from the last (a few rasters on), or a
     * wrap from the bottom to the top that the next two follow on from, are
     * believed: a stray one is skipped
     */
    prev = raster();
    start = bios_ticks();
    do {
        r = raster();
        if ((r >= prev) && (r - prev < WRAP_NEAR)) {
            if (r > top) {
                top = r;
            }
            prev = r;
        }
        else if ((r < WRAP_NEAR) && (prev >= V_TOTAL - WRAP_NEAR)) {
            // Back to the top of the frame, if the next two follow on from it
            const uint32_t at = bios_ticks();
            const uint16_t r2 = raster(), r3 = raster();

            if ((r2 >= r) && (r3 >= r2) && (r3 - r < WRAP_NEAR)) {
                if (frames++ == 0) {
                    first = at;
                }
                last_wrap = at;
                prev = r = r3;
            }
            else if (++strays >= 3) {
                prev = r;
            }
        }
        else if (++strays >= 3) {
            prev = r;                   // lost track: start again from here
        }
        if (prev == r) {
            strays = 0;
        }
        now = bios_ticks();
    } while (now - start < 1000);

    if (top == 0) {
        printk("The raster count isn't changing: the ACRTC isn't scanning\n");
        return;
    }
    printk("Raster count goes 0-%u (should be 0-%u)\n", top, V_TOTAL - 1);
    if (frames < 3 || last_wrap == first) {
        printk("Only %lu frames in a second\n", (unsigned long)frames);
        return;
    }

    /* Frame rate in hundredths of a Hz, line rate from VC */
    {
        uint32_t ms = last_wrap - first;
        uint32_t fr100 = ((frames - 1) * 100000UL + ms/2) / ms;
        uint32_t line = (fr100 * V_TOTAL + 50) / 100;

        printk("Frame rate %lu.%02lu Hz (VGA: 59.94), so line rate %lu Hz (VGA: 31469)\n",
               (unsigned long)(fr100 / 100), (unsigned long)(fr100 % 100),
               (unsigned long)line);
    }
}

/*
 * video                  measure the line and frame rates
 * video init [dual|single]
 *                        set up the card again (with dual or single access
 *                        timing), and measure
 * video console on|off   the console on the screen (input from SER2), or
 *                        on SER1, as the ACRTC MODE jumper chooses at
 *                        startup; errors go with its output
 * video speed            how fast the screen draws text
 */
void handle_video_command(int argc, char *argv[]) {
    if (!acrtc3_present) {
        command_failed();
        printk("There's no ACRTC3 card\n");
        return;
    }

    if ((argc == 2) && (strcmp(argv[1], "speed") == 0)) {
        static const char *const ways[ACRTC_SPEED_WAYS] = {
            "drawn by the card (as now)",
            "written, a character at a time",
            "written, a row at a time",
        };
        long ms[ACRTC_SPEED_WAYS];
        int chars;

        if (!acrtc_term_speed_test(ms, &chars)) {
            command_failed();
            printk("video speed: the screen isn't in use\n");
            return;
        }
        printk("%d characters:\n", chars);
        for (int i = 0; i < ACRTC_SPEED_WAYS; i++) {
            printk("  %-32s %5ld ms  %6ld a second\n", ways[i], ms[i],
                   (ms[i] > 0) ? (chars * 1000L) / ms[i] : 0L);
        }

        long status_ns, word_ns;

        acrtc_term_speed_parts(&status_ns, &word_ns);
        if (status_ns >= 0) {
            printk("  a status read                    %ld.%02ld us\n", status_ns / 1000, (status_ns % 1000) / 10);
            printk("  a FIFO word, no drawing          %ld.%02ld us\n", word_ns / 1000, (word_ns % 1000) / 10);
        }
        return;
    }

    if ((argc == 3) && (strcmp(argv[1], "console") == 0)) {
        int on = parse_truth(argv[2]);

        if (on == NOT_OK) {
            command_failed();
            printk("Usage: video console on|off\n");
            return;
        }
        console_route(on ? YES : NO);
        return;
    }

    if (argc >= 2) {
        if (strcmp(argv[1], "init") != 0 || argc > 3) {
            command_failed();
            printk("Usage: video [init [dual|single] | console on|off | speed]\n");
            return;
        }
        if (argc == 3) {
            size_t i;

            for (i = 0; i < sizeof(h_timings)/sizeof(h_timings[0]); i++) {
                if (strcmp(argv[2], h_timings[i].name) == 0) {
                    h_timing = &h_timings[i];
                    break;
                }
            }
            if (i == sizeof(h_timings)/sizeof(h_timings[0])) {
                command_failed();
                printk("video: the timings are dual and single\n");
                return;
            }
        }
        acrtc_init();
    }

    measure();
}
