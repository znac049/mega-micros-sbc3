/* SPDX-License-Identifier: GPL-2.0-or-later */

/*
 * Reading PCX files: the header, the palette, and the picture a line at a
 * time.
 *
 * From ShowPCX for the ACRTC-2 by Rob Gowin
 * (https://github.com/codesmythe/ShowPCX_ACRTC), changed for Mega-DOS:
 * more of the format (1-bit planes, 2-bit pixels, the 256-colour palette,
 * uncompressed files, padded lines) and checks on what's in the header.
 */

#ifndef SHOWPCX_PCX_H
#define SHOWPCX_PCX_H

#include <stdint.h>

#define PCX_HEADER_SIZE     128
#define PCX_MAX_BYTES       4096    /* bytes in a line, all planes together */
#define PCX_MAX_WIDTH       4096    /* pixels in a line */

typedef struct PaletteEntry {
    uint8_t Red, Green, Blue;       /* 0-255 */
} PaletteEntry;

typedef struct PcxHeader {
    uint8_t  Identifier;            /* Always 0x0A */
    uint8_t  Version;               /* 0, 2, 3, 4 or 5 */
    uint8_t  Encoding;              /* 1: run length encoded; 0: not */
    uint8_t  BitsPerPixel;          /* in each plane: 1, 2, 4 or 8 */
    uint16_t XStart, YStart, XEnd, YEnd;
    uint16_t HorzRes, VertRes;
    PaletteEntry Palette[16];       /* the 16-colour palette */
    uint8_t  NumBitPlanes;
    uint16_t BytesPerLine;          /* in each plane: even, and maybe padded */
    uint16_t PaletteType;
    uint16_t HorzScreenSize, VertScreenSize;
} PCXHeader;

typedef struct PcxFile {
    int fd;
    PCXHeader header;
    uint16_t width, height;         /* pixels */
    int colours;                    /* 2, 4, 16 or 256 */

    /* Reading: a buffer of the file, and a run that goes on into the next line */
    uint8_t buf[512];
    int avail, index;
    uint8_t run_value;
    int run_left;
    int eof;
} PCXFile;

/* Open path (or path.PCX), read and check the header. NULL, and a message, if not. */
const char *pcx_open(const char *path, PCXFile *pcx);

/*
 * The palette: pcx->colours entries (for 256 colours, from the end of the
 * file). The file is left where the picture starts.
 */
const char *pcx_palette(PCXFile *pcx, PaletteEntry palette[256]);

/* Back to the first line. 0, or -1 if the file can't seek. */
int pcx_rewind(PCXFile *pcx);

/*
 * The next line, as one byte per pixel (its colour number) in pixels[]
 * (width of them). Returns 0, or -1 if the file ends early.
 */
int pcx_read_line(PCXFile *pcx, uint8_t *pixels);

void pcx_print_header(const PCXFile *pcx);

#endif /* SHOWPCX_PCX_H */
