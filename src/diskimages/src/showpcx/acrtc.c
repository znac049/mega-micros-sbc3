/* SPDX-License-Identifier: GPL-2.0-or-later */

/*
 * Drawing on the ACRTC-3 card (screen.h).
 *
 * From ShowPCX for the ACRTC-2 by Rob Gowin
 * (https://github.com/codesmythe/ShowPCX_ACRTC). The card is at the same
 * addresses: the HD63484 ACRTC at $AA0000 (address register, or status
 * when read) and $AA0002 (data), and the RAMDAC at $A90000.
 *
 * What's different on Mega-DOS:
 *
 *  - The monitor has already set the card up (640 x 480, 4 bits a pixel,
 *    dual access mode) for its text console, so the ACRTC's mode isn't
 *    touched: ShowPCX's own set-up was for the ACRTC-2.
 *
 *  - The console uses the screen too, so we take it the way a program
 *    takes an xterm's: ESC [ ? 1049 h, written to //con, has the console
 *    keep its text and give us a clear screen, starting at the beginning
 *    of video memory; ESC [ ? 1049 l gives it back, with the console's
 *    palette. (If we're broken off before that, the monitor gives it back.)
 *
 *  - Every wait on the card has a limit.
 *
 * The picture goes in the way ShowPCX sends it: a DMA write (DWT) command
 * for the whole screen, then its 160 words a line through the write FIFO.
 */

#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#include "screen.h"

#define ACRTC_AR        ((volatile uint16_t *)0xAA0000)  /* write: address register */
#define ACRTC_SR        ((volatile uint16_t *)0xAA0000)  /* read: status */
#define ACRTC_DR        ((volatile uint16_t *)0xAA0002)  /* data */
#define RAMDAC_BASE     0xA90000

/* Status */
#define SR_CED          0x20    /* command end */
#define SR_WFR          0x02    /* write FIFO ready (not full) */
#define SR_WFE          0x01    /* write FIFO empty */

/* The address register's FIFO setting, commands and drawing parameter registers */
#define AR_FIFO         0x00
#define CMD_WPR         0x0800
#define CMD_DWT         0x2800
#define PR_RWPH         0x0c
#define PR_RWPL         0x0d
#define BASE_SCREEN     1

#define WORDS_PER_LINE  (SCREEN_WIDTH / 4)

/* The RAMDAC's registers */
#define DAC_WRITE_ADDR  0
#define DAC_PALETTE     1
#define DAC_PIXEL_MASK  2

#define POLL_LIMIT      200000L

static int con_fd = -1;

static void con_write(const char *s)
{
    if (con_fd >= 0) {
        (void)write(con_fd, (void *)s, strlen(s));
    }
}

/* Wait until (status & mask) == mask; 0 if it doesn't happen */
static int wait_status(uint16_t mask)
{
    for (long n = 0; n < POLL_LIMIT; n++) {
        if ((*ACRTC_SR & mask) == mask) {
            return 1;
        }
    }
    return 0;
}

/* One word into the write FIFO; 0 if the card stopped taking them */
static int cwrite(uint16_t value)
{
    if (!wait_status(SR_WFR)) {
        return 0;
    }
    *ACRTC_DR = value;
    return 1;
}

static void dac_write(int reg, uint8_t val)
{
    *(volatile uint16_t *)(RAMDAC_BASE + 2 * reg) = val;
    /* The DAC wants a few dot clocks between accesses */
    for (volatile int i = 0; i < 4; i++) {
    }
}

static void write_palette(const PaletteEntry palette[16])
{
    dac_write(DAC_PIXEL_MASK, 0x0f);
    dac_write(DAC_WRITE_ADDR, 0);
    for (int i = 0; i < 16; i++) {
        dac_write(DAC_PALETTE, palette[i].Red >> 2);     /* 6 bits */
        dac_write(DAC_PALETTE, palette[i].Green >> 2);
        dac_write(DAC_PALETTE, palette[i].Blue >> 2);
    }
}

/* The read/write pointer, at a word address in the base screen */
static int set_rw_pointer(uint32_t addr)
{
    const uint16_t hi = (uint16_t)((BASE_SCREEN << 14) | ((addr >> 12) & 0xff));
    const uint16_t lo = (uint16_t)((addr & 0xfff) << 4);

    return cwrite(CMD_WPR | PR_RWPH) && cwrite(hi) &&
           cwrite(CMD_WPR | PR_RWPL) && cwrite(lo);
}

const char *screen_begin(const PaletteEntry palette[16])
{
    con_fd = open("//con", O_WRONLY, 0);
    if (con_fd < 0) {
        return "there's no ACRTC-3 screen (//con)";
    }

    /* The console's alternate screen (clear, at the start of video memory), no cursor */
    con_write("\033[?1049h\033[?25l");

    /* Its clearing done, and the address register on the FIFO */
    if (!wait_status(SR_CED | SR_WFE)) {
        return "the video card isn't responding";
    }
    *ACRTC_AR = AR_FIFO;

    write_palette(palette);

    /* The whole screen, from the top left: 160 words a line, 480 lines down */
    if (!set_rw_pointer(0) ||
        !cwrite(CMD_DWT) || !cwrite(WORDS_PER_LINE - 1) || !cwrite((uint16_t)-(SCREEN_HEIGHT - 1))) {
        return "the video card stopped taking commands";
    }

    return NULL;
}

const char *screen_line(const uint8_t *pixels, int reverse)
{
    for (int i = 0; i < SCREEN_WIDTH; i += 4) {
        uint16_t word;

        if (reverse) {
            word = (uint16_t)(pixels[i] << 12 | pixels[i+1] << 8 | pixels[i+2] << 4 | pixels[i+3]);
        } else {
            word = (uint16_t)(pixels[i+3] << 12 | pixels[i+2] << 8 | pixels[i+1] << 4 | pixels[i]);
        }
        if (!cwrite(word)) {
            return "the video card stopped taking the picture";
        }
    }
    return NULL;
}

const char *screen_finish(void)
{
    if (!wait_status(SR_CED)) {
        return "the video card didn't finish the picture";
    }
    return NULL;
}

void screen_end(void)
{
    if (con_fd < 0) {
        return;
    }
    /* The console's screen (palette and text) and cursor back */
    con_write("\033[?1049l\033[?25h");
    close(con_fd);
    con_fd = -1;
}
