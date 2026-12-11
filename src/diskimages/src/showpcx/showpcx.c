/* SPDX-License-Identifier: GPL-2.0-or-later */

/*
 * showpcx: show a PCX picture on the ACRTC-3 screen, until a key is pressed.
 *
 * Mega-DOS port of ShowPCX for the ACRTC-2, by Rob Gowin
 * (https://github.com/codesmythe/ShowPCX_ACRTC).
 *
 *   showpcx [-i] [-r] FILE[.PCX]
 *
 *   -i   print what the file's header says
 *   -r   the other order of pixels in a word (if the picture comes out
 *        jumbled in groups of four pixels)
 *
 * The screen is 640 x 480 in 16 colours. A smaller picture is shown in the
 * middle; a bigger one has its middle shown. A picture of 256 colours is
 * shown in the 16 it uses most, the rest as the nearest of those.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "pcx.h"
#include "screen.h"

#define VERSION "0.0.4-megados"

static PCXFile pcx;
static PaletteEntry palette[256];
static PaletteEntry screen_palette[16];
static uint8_t colour_map[256];         /* the picture's colours -> the screen's */
static uint8_t pixels[PCX_MAX_WIDTH];
static uint8_t screen_pixels[SCREEN_WIDTH];

static void usage(const char *name)
{
    fprintf(stderr, "Usage: %s [-i] [-r] FILE[.PCX]\n", name);
    fprintf(stderr, "  -i  print the file's header\n");
    fprintf(stderr, "  -r  the other order of pixels in a word\n");
    exit(1);
}

static long distance(const PaletteEntry *a, const PaletteEntry *b)
{
    const long dr = (long)a->Red - b->Red;
    const long dg = (long)a->Green - b->Green;
    const long db = (long)a->Blue - b->Blue;

    /* Green counts most, and blue least, to the eye */
    return 3 * dr * dr + 4 * dg * dg + 2 * db * db;
}

/*
 * 256 colours: count how much of each the picture uses, take the 16 used
 * most, and show each of the rest as the nearest of those
 */
static const char *choose_colours(void)
{
    static uint32_t count[256];
    int chosen[16];

    memset(count, 0, sizeof(count));
    for (int y = 0; y < pcx.height; y++) {
        if (pcx_read_line(&pcx, pixels) < 0) {
            break;
        }
        for (int x = 0; x < pcx.width; x++) {
            count[pixels[x]]++;
        }
    }
    if (pcx_rewind(&pcx) < 0) {
        return "can't go back to the start of the picture";
    }

    for (int n = 0; n < 16; n++) {
        int best = -1;

        for (int c = 0; c < 256; c++) {
            if ((count[c] > 0) && ((best < 0) || (count[c] > count[best]))) {
                best = c;
            }
        }
        if (best < 0) {
            best = 0;           /* fewer than 16 colours in it */
        } else {
            count[best] = 0;
        }
        chosen[n] = best;
        screen_palette[n] = palette[best];
    }

    for (int c = 0; c < 256; c++) {
        int nearest = 0;

        for (int n = 1; n < 16; n++) {
            if (distance(&palette[c], &screen_palette[n]) < distance(&palette[c], &screen_palette[nearest])) {
                nearest = n;
            }
        }
        colour_map[c] = (uint8_t)nearest;
    }
    for (int n = 0; n < 16; n++) {
        colour_map[chosen[n]] = (uint8_t)n;     /* exactly, whatever's nearest */
    }

    return NULL;
}

/* The picture onto the screen: in the middle, or its middle */
static const char *draw(int reverse)
{
    const int x_off = (SCREEN_WIDTH - pcx.width) / 2;      /* < 0: wider than the screen */
    const int y_off = (SCREEN_HEIGHT - pcx.height) / 2;
    const char *problem;

    /* A picture taller than the screen: skip its top lines */
    for (int skip = -y_off; skip > 0; skip--) {
        (void)pcx_read_line(&pcx, pixels);
    }

    /* Where it goes on the screen, and how many of its lines */
    const int first = (y_off > 0) ? y_off : 0;
    int rows = pcx.height - ((y_off < 0) ? -y_off : 0);

    if (rows > SCREEN_HEIGHT - first) {
        rows = SCREEN_HEIGHT - first;
    }

    for (int y = 0; y < SCREEN_HEIGHT; y++) {
        memset(screen_pixels, 0, sizeof(screen_pixels));
        if ((y >= first) && (y < first + rows)) {
            (void)pcx_read_line(&pcx, pixels);      /* a short file: the rest is colour 0 */
            for (int x = 0; x < SCREEN_WIDTH; x++) {
                const int src = x - x_off;

                if ((src >= 0) && (src < pcx.width)) {
                    screen_pixels[x] = colour_map[pixels[src]];
                }
            }
        }

        problem = screen_line(screen_pixels, reverse);
        if (problem != NULL) {
            return problem;
        }
    }

    return screen_finish();
}

int main(int argc, char **argv)
{
    const char *path = NULL;
    const char *problem;
    int info = 0, reverse = 0;
    char key;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-i") == 0) {
            info = 1;
        } else if (strcmp(argv[i], "-r") == 0) {
            reverse = 1;
        } else if ((argv[i][0] == '-') || (path != NULL)) {
            usage(argv[0]);
        } else {
            path = argv[i];
        }
    }
    if (path == NULL) {
        usage(argv[0]);
    }

    problem = pcx_open(path, &pcx);
    if (problem != NULL) {
        fprintf(stderr, "showpcx: %s: %s\n", path, problem);
        return 1;
    }

    printf("SHOWPCX %s: Copyright (C) 2025 Rob Gowin, GPL 2.0\n", VERSION);
    printf("%s: %d x %d, %d colours\n", path, pcx.width, pcx.height, pcx.colours);
    if (info) {
        pcx_print_header(&pcx);
    }

    problem = pcx_palette(&pcx, palette);
    if (problem != NULL) {
        fprintf(stderr, "showpcx: %s: %s\n", path, problem);
        close(pcx.fd);
        return 1;
    }

    if (pcx.colours <= 16) {
        memcpy(screen_palette, palette, sizeof(screen_palette));
        for (int c = 0; c < 256; c++) {
            colour_map[c] = (uint8_t)(c & 0x0f);
        }
    } else {
        problem = choose_colours();
        if (problem != NULL) {
            fprintf(stderr, "showpcx: %s: %s\n", path, problem);
            close(pcx.fd);
            return 1;
        }
    }
    fflush(stdout);

    /* The picture, until a key is pressed (or anything goes wrong) */
    problem = screen_begin(screen_palette);
    if (problem == NULL) {
        problem = draw(reverse);
        if (problem == NULL) {
            (void)read(0, &key, 1);
        }
    }
    screen_end();
    close(pcx.fd);

    if (problem != NULL) {
        fprintf(stderr, "showpcx: %s\n", problem);
        return 1;
    }
    return 0;
}
