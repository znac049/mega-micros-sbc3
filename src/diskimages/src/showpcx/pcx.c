/* SPDX-License-Identifier: GPL-2.0-or-later */

/*
 * Reading PCX files (see pcx.h).
 *
 * From ShowPCX for the ACRTC-2 by Rob Gowin
 * (https://github.com/codesmythe/ShowPCX_ACRTC), changed for Mega-DOS.
 *
 * A PCX picture is a 128-byte header and then the lines, top first. Each
 * line is BytesPerLine bytes for each plane, one plane after the other (so
 * 16 colours are usually 4 planes of 1 bit). The bytes are run length
 * encoded: a byte with its top two bits set is a count (its low 6 bits) of
 * the byte after it. A picture of 256 colours has its palette after the
 * lines: a 0x0C, then 768 bytes.
 */

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "pcx.h"

static uint16_t get_uint16(const uint8_t p[2])
{
    return (uint16_t)(p[1] << 8 | p[0]);
}

static void parse_pcx_header(const uint8_t *buffer, PCXHeader *pcx_header)
{
    pcx_header->Identifier = buffer[0];
    pcx_header->Version = buffer[1];
    pcx_header->Encoding = buffer[2];
    pcx_header->BitsPerPixel = buffer[3];
    pcx_header->XStart = get_uint16(&buffer[4]);
    pcx_header->YStart = get_uint16(&buffer[6]);
    pcx_header->XEnd = get_uint16(&buffer[8]);
    pcx_header->YEnd = get_uint16(&buffer[10]);
    pcx_header->HorzRes = get_uint16(&buffer[12]);
    pcx_header->VertRes = get_uint16(&buffer[14]);
    pcx_header->NumBitPlanes = buffer[65];
    pcx_header->BytesPerLine = get_uint16(&buffer[66]);
    pcx_header->PaletteType = get_uint16(&buffer[68]);
    pcx_header->HorzScreenSize = get_uint16(&buffer[70]);
    pcx_header->VertScreenSize = get_uint16(&buffer[72]);

    for (int i = 0; i < 16; i++) {
        pcx_header->Palette[i].Red = buffer[16 + 3*i];
        pcx_header->Palette[i].Green = buffer[16 + 3*i + 1];
        pcx_header->Palette[i].Blue = buffer[16 + 3*i + 2];
    }
}

/* What the header says, if it's a picture we can show; NULL if so */
static const char *check_header(PCXFile *pcx)
{
    const PCXHeader *h = &pcx->header;
    const int bpp = h->BitsPerPixel, planes = h->NumBitPlanes;

    if (h->Identifier != 0x0A) {
        return "not a PCX file";
    }
    if (h->Encoding > 1) {
        return "an encoding I don't know";
    }
    if ((h->XEnd < h->XStart) || (h->YEnd < h->YStart)) {
        return "the header's size is wrong";
    }

    pcx->width = (uint16_t)(h->XEnd - h->XStart + 1);
    pcx->height = (uint16_t)(h->YEnd - h->YStart + 1);

    if ((bpp == 1) && (planes >= 1) && (planes <= 4)) {
        pcx->colours = 1 << planes;
    }
    else if (((bpp == 2) || (bpp == 4) || (bpp == 8)) && (planes == 1)) {
        pcx->colours = 1 << bpp;
    }
    else if ((bpp == 8) && (planes == 3)) {
        return "24-bit colour: the screen has 16 colours";
    }
    else {
        return "a kind of PCX I don't know (bits a pixel and planes)";
    }

    if (pcx->width > PCX_MAX_WIDTH) {
        return "too wide";
    }
    if (((uint32_t)h->BytesPerLine * 8 < (uint32_t)pcx->width * bpp) ||
        ((uint32_t)h->BytesPerLine * planes > PCX_MAX_BYTES)) {
        return "the header's bytes a line is wrong";
    }

    return NULL;
}

const char *pcx_open(const char *path, PCXFile *pcx)
{
    static char message[200];
    uint8_t buffer[PCX_HEADER_SIZE];

    memset(pcx, 0, sizeof(*pcx));

    pcx->fd = open(path, O_RDONLY, 0);
    if (pcx->fd < 0) {
        // Add a '.PCX' extension and try again
        char other[256];

        snprintf(other, sizeof(other), "%s.PCX", path);
        pcx->fd = open(other, O_RDONLY, 0);
        if (pcx->fd < 0) {
            snprintf(other, sizeof(other), "%s.pcx", path);
            pcx->fd = open(other, O_RDONLY, 0);
        }
        if (pcx->fd < 0) {
            snprintf(message, sizeof(message), "can't open it: %s", strerror(errno));
            return message;
        }
    }

    if (read(pcx->fd, buffer, PCX_HEADER_SIZE) != PCX_HEADER_SIZE) {
        close(pcx->fd);
        return "it's too short to be a PCX file";
    }
    parse_pcx_header(buffer, &pcx->header);

    const char *problem = check_header(pcx);
    if (problem != NULL) {
        close(pcx->fd);
        return problem;
    }

    return NULL;
}

const char *pcx_palette(PCXFile *pcx, PaletteEntry palette[256])
{
    const PCXHeader *h = &pcx->header;

    memset(palette, 0, 256 * sizeof(PaletteEntry));

    if (pcx->colours == 2) {
        // Black and white (the header's palette is often nonsense)
        palette[1].Red = palette[1].Green = palette[1].Blue = 255;
        return NULL;
    }

    if (pcx->colours <= 16) {
        memcpy(palette, h->Palette, 16 * sizeof(PaletteEntry));
        return NULL;
    }

    // 256 colours: the palette's at the end
    static uint8_t buffer[1 + 256 * 3];

    if ((lseek(pcx->fd, -769, SEEK_END) < 0) ||
        (read(pcx->fd, buffer, sizeof(buffer)) != (int)sizeof(buffer)) ||
        (buffer[0] != 0x0C)) {
        lseek(pcx->fd, PCX_HEADER_SIZE, SEEK_SET);
        return "no 256-colour palette at the end of the file";
    }
    for (int i = 0; i < 256; i++) {
        palette[i].Red = buffer[1 + 3*i];
        palette[i].Green = buffer[1 + 3*i + 1];
        palette[i].Blue = buffer[1 + 3*i + 2];
    }

    if (pcx_rewind(pcx) < 0) {
        return "can't go back to the start of the picture";
    }
    return NULL;
}

int pcx_rewind(PCXFile *pcx)
{
    pcx->avail = pcx->index = 0;
    pcx->run_left = 0;
    pcx->eof = 0;
    return (lseek(pcx->fd, PCX_HEADER_SIZE, SEEK_SET) < 0) ? -1 : 0;
}

/* The next byte of the file, or -1 at its end */
static int next_byte(PCXFile *pcx)
{
    if (pcx->index >= pcx->avail) {
        if (pcx->eof) {
            return -1;
        }
        pcx->avail = read(pcx->fd, pcx->buf, sizeof(pcx->buf));
        pcx->index = 0;
        if (pcx->avail <= 0) {
            pcx->avail = 0;
            pcx->eof = 1;
            return -1;
        }
    }
    return pcx->buf[pcx->index++];
}

/* The next decoded byte (a run can carry on from one line into the next) */
static int next_decoded(PCXFile *pcx)
{
    int b;

    if (pcx->run_left > 0) {
        pcx->run_left--;
        return pcx->run_value;
    }

    for (;;) {
        b = next_byte(pcx);
        if ((b < 0) || (pcx->header.Encoding == 0) || ((b & 0xC0) != 0xC0)) {
            return b;
        }

        const int count = b & 0x3F;

        b = next_byte(pcx);
        if (b < 0) {
            return -1;
        }
        if (count > 0) {
            pcx->run_value = (uint8_t)b;
            pcx->run_left = count - 1;
            return b;
        }
        // A run of none: there isn't a byte here. On to the next.
    }
}

int pcx_read_line(PCXFile *pcx, uint8_t *pixels)
{
    static uint8_t line[PCX_MAX_BYTES];
    const PCXHeader *h = &pcx->header;
    const int bpl = h->BytesPerLine;
    const int planes = h->NumBitPlanes;
    const int bpp = h->BitsPerPixel;
    const int total = bpl * planes;
    int result = 0;

    for (int i = 0; i < total; i++) {
        int b = next_decoded(pcx);

        if (b < 0) {
            // The file ends early: the rest of the line is colour 0
            memset(&line[i], 0, (size_t)(total - i));
            result = -1;
            break;
        }
        line[i] = (uint8_t)b;
    }

    if (planes == 1) {
        // Packed pixels, the leftmost in the top bits of a byte
        const int per_byte = 8 / bpp;
        const uint8_t mask = (uint8_t)((1 << bpp) - 1);

        for (int x = 0; x < pcx->width; x++) {
            const uint8_t byte = line[x / per_byte];
            const int shift = 8 - bpp * (x % per_byte + 1);

            pixels[x] = (uint8_t)((byte >> shift) & mask);
        }
    }
    else {
        // 1-bit planes: plane p is bit p of the colour
        for (int x = 0; x < pcx->width; x++) {
            const int bit = 7 - (x & 7);
            uint8_t value = 0;

            for (int p = 0; p < planes; p++) {
                value |= (uint8_t)(((line[p * bpl + (x >> 3)] >> bit) & 1) << p);
            }
            pixels[x] = value;
        }
    }

    return result;
}

void pcx_print_header(const PCXFile *pcx)
{
    const PCXHeader *h = &pcx->header;

    printf("Version: %d, encoding: %d\n", h->Version, h->Encoding);
    printf("Bits a pixel: %d, planes: %d, bytes a line: %d\n",
           h->BitsPerPixel, h->NumBitPlanes, h->BytesPerLine);
    printf("Start: (%d, %d), end: (%d, %d)\n", h->XStart, h->YStart, h->XEnd, h->YEnd);
    printf("Resolution: %d x %d dpi\n", h->HorzRes, h->VertRes);
    for (int i = 0; i < 16; i++) {
        printf("Palette[%2d]: red %3d, green %3d, blue %3d\n", i,
               h->Palette[i].Red, h->Palette[i].Green, h->Palette[i].Blue);
    }
}
