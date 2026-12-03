/**
 * example.c - bring up the ACRTC-3 card at 640x480 in 16 colours and draw
 * a test screen with the hd63484 driver: colour bars, a few filled boxes
 * and some text.
 *
 * The card (Steve Crompton's ACRTC-3):
 *   - HD63484 ACRTC at $AA0000 (address/status) and $AA0002 (data).
 *   - HD63485 GMIC and two HD63486 GVACs: 64-bit wide DRAM, 512KB, used in
 *     dual access (interleaved) mode, 4 bits a pixel, with the graphic
 *     address incremented by 4 words a display cycle. A display cycle is two
 *     memory cycles, so a memory cycle is 8 pixels.
 *   - 25.175 MHz dot clock, so standard VGA timing: 800 dots a line (100
 *     memory cycles), 525 lines a frame.
 *   - A KDA0476 RAMDAC (Bt476-like) at $A90000, byte wide on D0-D7:
 *     write address $A90001, palette data $A90003, pixel mask $A90005.
 *     The pixel's 4 bits are P0-P3, so the pixel mask is $0F.
 *
 * The register values are the ones Steve's monitor (system ROM v2.05) and
 * Mega-DOS use. Two of them matter more than they look:
 *   - DCR's attribute bits (ATR, the low byte) are $0B: the card uses them
 *     to configure the GVACs. With ATR = 0 the screen stays blank.
 *   - The graphic cursor and cursor definition registers are set to Steve's
 *     values ($5D10 and $FF00) rather than left at 0.
 *
 * Mega-DOS has already set the card up at boot, so running this just sets it
 * up again and redraws the screen.
 */
#include <stdio.h>
#include <stddef.h>
#include "hd63484.h"
#include "hd63484_text.h"

/* The RAMDAC: byte registers, one every two bytes (RS0 = A1, RS1 = A2) */
#define DAC_WRITE_ADDR  (*(volatile uint8_t *)0xA90001)
#define DAC_PALETTE     (*(volatile uint8_t *)0xA90003)
#define DAC_PIXEL_MASK  (*(volatile uint8_t *)0xA90005)

#define SCREEN_W        640
#define SCREEN_H        480
#define WORDS_PER_LINE  (SCREEN_W / 4)          /* 4 pixels a word */

/* Colour numbers in the CGA palette below */
enum {
    BLACK, BLUE, GREEN, CYAN, RED, MAGENTA, BROWN, LIGHT_GREY,
    DARK_GREY, LIGHT_BLUE, LIGHT_GREEN, LIGHT_CYAN,
    LIGHT_RED, LIGHT_MAGENTA, YELLOW, WHITE
};

/* The CGA palette, 8 bits a component (the RAMDAC takes 6) */
static const uint8_t cga_palette[16][3] = {
    {0x00, 0x00, 0x00}, {0x00, 0x00, 0xAA}, {0x00, 0xAA, 0x00}, {0x00, 0xAA, 0xAA},
    {0xAA, 0x00, 0x00}, {0xAA, 0x00, 0xAA}, {0xAA, 0x55, 0x00}, {0xAA, 0xAA, 0xAA},
    {0x55, 0x55, 0x55}, {0x55, 0x55, 0xFF}, {0x55, 0xFF, 0x55}, {0x55, 0xFF, 0xFF},
    {0xFF, 0x55, 0x55}, {0xFF, 0x55, 0xFF}, {0xFF, 0xFF, 0x55}, {0xFF, 0xFF, 0xFF},
};

static void palette_init(void)
{
    DAC_PIXEL_MASK = 0x0F;
    DAC_WRITE_ADDR = 0;                 /* then R, G, B for each colour */
    for (int i = 0; i < 16; i++) {
        for (int c = 0; c < 3; c++) {
            DAC_PALETTE = cga_palette[i][c] >> 2;
        }
    }
}

/* A word of four pixels, all colour `c` */
static uint16_t solid(unsigned c)
{
    return (uint16_t)((c & 0xFu) * 0x1111u);
}

/*
 * Fill a box with CLR. x and width are in words (4 pixels each), y and
 * height in lines, from the top of the screen.
 */
static int box(unsigned x, unsigned y, unsigned width, unsigned height,
               unsigned colour)
{
    return hd63484_clear_area(HD63484_SCREEN_BASE,
                              (uint32_t)y * WORDS_PER_LINE + x,
                              (uint16_t)width, (uint16_t)height,
                              solid(colour));
}

static int setup(hd63484_config_t *cfg)
{
    hd63484_screen_t *base = &cfg->screen[HD63484_SCREEN_BASE];

    hd63484_config_default(cfg);
    cfg->gbm = HD63484_GBM_4BPP;
    cfg->gai = HD63484_GAI_4;
    cfg->acm = HD63484_ACM_INTERLEAVED;

    /*
     * The timing, in memory cycles (8 dots) and lines. These give Steve's
     * register values: HSR $630C, HDR $024F, VSR $020D, VDR $2002 and
     * SP1 $01E0. (hd63484_config_set_timing() works the horizontal start
     * out from the back porch, which gives a different, untried value.)
     */
    cfg->hc  = 100;                     /* 800 dots */
    cfg->hsw = 12;                      /* 96 dots of sync */
    cfg->hds = 3;
    cfg->hdw = 80;                      /* 640 dots */
    cfg->vc  = 525;
    cfg->vsw = 2;
    cfg->vds = 33;

    base->height     = SCREEN_H;
    base->start_addr = 0;
    base->mem_width  = WORDS_PER_LINE;

    cfg->dsp_mode = true;               /* DCR $C00B */
    cfg->attr     = 0x0B;

    return hd63484_init(cfg);
}

int main(void)
{
    hd63484_config_t  cfg;
    hd63484_surface_t surf;
    hd63484_text_t    txt;
    int rc;

    palette_init();

    rc = setup(&cfg);
    if (rc) {
        printf("init failed: %s\n", hd63484_strerror(rc));
        return 1;
    }

    /* Steve's cursor settings (written as 0 by the driver) */
    hd63484_write_reg(HD63484_REG_GCR_X, 0x5D10);
    hd63484_write_reg(HD63484_REG_CDR,   0xFF00);

    /* Clear the screen, then 16 colour bars along the bottom */
    rc = box(0, 0, WORDS_PER_LINE, SCREEN_H, BLUE);
    for (unsigned c = 0; rc == 0 && c < 16; c++) {
        rc = box(c * 10, SCREEN_H - 80, 10, 64, c);
    }

    /* A few overlapping boxes */
    if (rc == 0) rc = box(20, 200, 40, 120, RED);
    if (rc == 0) rc = box(40, 240, 40, 120, GREEN);
    if (rc == 0) rc = box(60, 280, 40, 80, YELLOW);
    if (rc) {
        printf("drawing failed: %s\n", hd63484_strerror(rc));
        return 1;
    }

    /* Text, drawn in software and written with WT */
    rc = hd63484_surface_from_config(&surf, &cfg, HD63484_SCREEN_BASE);
    if (rc == 0) {
        rc = hd63484_text_init(&txt, &surf, NULL);  /* built-in 8x8 font */
    }
    if (rc) {
        printf("text setup failed: %s\n", hd63484_strerror(rc));
        return 1;
    }

    /* Opaque text, on the blue background. (Transparent text would read
     * the frame buffer back with RD first: slower, and one more thing to
     * go wrong in a first test.) */
    hd63484_text_set_colors(&txt, WHITE, BLUE);
    hd63484_text_set_cursor(&txt, 1, 1);
    hd63484_text_puts(&txt, "HD63484 ACRTC on the ACRTC-3");
    hd63484_text_set_cursor(&txt, 1, 2);
    hd63484_text_printf(&txt, "%ux%u, 16 colours, %u x %u characters",
                        surf.width, surf.height, txt.cols, txt.rows);

    hd63484_text_set_scale(&txt, 4);
    hd63484_text_set_colors(&txt, YELLOW, BLUE);
    hd63484_text_draw(&txt, 160, 60, "Mega-DOS");
    hd63484_text_set_scale(&txt, 1);

    rc = hd63484_wait_idle();
    printf("ACRTC test screen %s\n", rc ? hd63484_strerror(rc) : "drawn");
    return rc ? 1 : 0;
}
