#!/usr/bin/env python3
"""
fontconv.py - turn an outline font (TTF/OTF) into a fixed-size bitmap font
for the ACRTC-3 terminal, as C source, and draw a preview of it.

    fontconv.py FONT.ttf --cell 8x16 --name megamono_8x16 [options]

writes megamono_8x16.c (and, with --preview, a PNG of how it will look).

The glyphs are rendered at the size that makes the font's advance width fill
the cell exactly, so it suits monospaced fonts. The baseline is placed so the
font's ascent and descent (hhea, or the bounding box with --fit bbox) sit in
the cell, centred.

Rendering (--render):
  mono       FreeType's own 1-bit rendering, with the font's hinting. Usually
             the crispest for a well-hinted font.
  auto       1-bit, with FreeType's autohinter instead of the font's own
             hinting: more even strokes for some fonts (IBM Plex Mono).
  threshold  anti-aliased rendering (FreeType's autohinter, light), cut at
             --threshold (0-255). Fuller strokes; can look better for fonts
             whose hinting doesn't suit 1-bit output.

The C file holds an hd63484_font_t (see src/tests/acrtc/hd63484_text.h): one
byte per row for fonts up to 8 pixels wide, two above that; the most
significant bit is the leftmost pixel, a set bit is ink.

Licensing: fonts under the SIL Open Font License may be converted, but a
converted font is a "Modified Version": it may not use any Reserved Font
Name (IBM Plex's is "Plex"), and the copyright notice and licence must go
with it. --notice puts the original notice in the C file's header.

Needs freetype-py and Pillow:  pip install freetype-py pillow
"""

import argparse
import sys

import freetype
from PIL import Image, ImageDraw


def parse_cell(s):
    w, h = s.lower().split("x")
    return int(w), int(h)


def font_metrics(face):
    """Ascent and descent in font units, from hhea (or OS/2) """
    asc, desc = face.ascender, face.descender      # hhea
    return asc, desc


def render(face_path, cell_w, cell_h, first, last, mode, threshold,
           fit, x_shift, y_shift, size_adjust):
    face = freetype.Face(face_path)
    upem = face.units_per_EM

    # The advance of a typical glyph sets the size: advance -> cell_w pixels
    face.set_char_size(upem * 64)                   # 1 unit = 1/64 px, for now
    face.load_char("0", freetype.FT_LOAD_NO_SCALE)
    advance = face.glyph.metrics.horiAdvance        # font units
    px_per_em = cell_w * upem / advance * size_adjust
    face.set_char_size(int(round(px_per_em * 64)))

    if fit == "bbox":
        asc, desc = face.bbox.yMax, face.bbox.yMin
    else:
        asc, desc = font_metrics(face)
    scale = px_per_em / upem
    asc_px, desc_px = asc * scale, -desc * scale
    # Centre the font's ascent + descent in the cell
    spare = cell_h - (asc_px + desc_px)
    baseline = int(round(spare / 2 + asc_px)) + y_shift   # rows from the top

    if mode == "mono":
        flags = freetype.FT_LOAD_RENDER | freetype.FT_LOAD_TARGET_MONO
    elif mode == "auto":
        flags = freetype.FT_LOAD_RENDER | freetype.FT_LOAD_TARGET_MONO | \
                freetype.FT_LOAD_FORCE_AUTOHINT
    else:
        flags = freetype.FT_LOAD_RENDER | freetype.FT_LOAD_TARGET_LIGHT | \
                freetype.FT_LOAD_FORCE_AUTOHINT

    glyphs = {}
    missing = []
    clipped = {}
    for code in range(first, last + 1):
        rows = [[0] * cell_w for _ in range(cell_h)]
        if face.get_char_index(code) == 0 and code != 32:
            missing.append(code)
        else:
            face.load_char(chr(code), flags)
            g = face.glyph
            bm = g.bitmap
            left = g.bitmap_left + x_shift
            top = baseline - g.bitmap_top
            for y in range(bm.rows):
                for x in range(bm.width):
                    if mode != "threshold":
                        byte = bm.buffer[y * bm.pitch + x // 8]
                        on = (byte >> (7 - x % 8)) & 1
                    else:
                        on = bm.buffer[y * bm.pitch + x] >= threshold
                    cx, cy = left + x, top + y
                    if not on:
                        continue
                    if 0 <= cx < cell_w and 0 <= cy < cell_h:
                        rows[cy][cx] = 1
                    else:
                        clipped[code] = clipped.get(code, 0) + 1
        glyphs[code] = rows
    return glyphs, missing, clipped, px_per_em, baseline


def read_fixes(path):
    """Hand-drawn glyphs: {code: (rows, index of the row above the baseline)}"""
    fixes, code, rows, base = {}, None, [], None

    def done():
        if code is not None:
            if base is None:
                sys.exit(f"{path}: char ${code:02X} has no baseline row (' <')")
            fixes[code] = (rows, base)

    for line in open(path, encoding="utf-8"):
        line = line.rstrip("\n")
        if not line.strip() or line == "#" or line.startswith("# "):
            continue                    # blank, or a comment
        if line.startswith("char "):
            done()
            arg = line[5:].strip()
            code = int(arg, 0) if arg.startswith("0x") else ord(arg)
            rows, base = [], None
            continue
        pic = line.split()[0]
        if line.rstrip().endswith("<"):
            base = len(rows)
        rows.append([1 if c == "#" else 0 for c in pic])
    done()
    return fixes


def apply_fixes(glyphs, fixes, cell_w, cell_h, baseline):
    for code, (rows, base) in fixes.items():
        if code not in glyphs:
            continue
        out = [[0] * cell_w for _ in range(cell_h)]
        top = baseline - 1 - base
        for i, row in enumerate(rows):
            y = top + i
            if 0 <= y < cell_h:
                out[y] = (row + [0] * cell_w)[:cell_w]
        glyphs[code] = out


def to_c(glyphs, cell_w, cell_h, first, last, name, source, notice, args):
    bpr = (cell_w + 7) // 8
    out = []
    out.append("/*")
    out.append(f" * {name}: bitmap font, {cell_w}x{cell_h} pixels, characters "
               f"${first:02X}-${last:02X}")
    out.append(f" * (ISO 8859-1). Made by fontconv.py from {source}, with:")
    out.append(" *     " + " ".join(a.split("/")[-1] if a.endswith((".ttf", ".otf"))
                                    else a for a in sys.argv[1:]))
    if notice:
        out.append(" *")
        for line in notice:
            out.append(" * " + line if line else " *")
    out.append(" */")
    out.append("")
    out.append('#include "hd63484_text.h"')
    out.append("")
    out.append(f"static const uint8_t {name}_data[] = {{")
    for code in range(first, last + 1):
        ch = chr(code)
        label = ch if 0x20 < code < 0x7F and ch != "\\" else ""
        out.append(f"    /* ${code:02X} {label} */")
        for row in glyphs[code]:
            v = 0
            for x, on in enumerate(row):
                if on:
                    v |= 1 << (bpr * 8 - 1 - x)
            bytes_ = [(v >> (8 * (bpr - 1 - i))) & 0xFF for i in range(bpr)]
            pic = "".join("#" if on else "." for on in row)
            out.append("    " + ", ".join(f"0x{b:02x}" for b in bytes_) +
                       f",  /* {pic} */")
    out.append("};")
    out.append("")
    out.append(f"const hd63484_font_t {name} = {{")
    out.append(f"    {cell_w}, {cell_h}, 0x{first:02x}, 0x{last:02x}, {name}_data")
    out.append("};")
    return "\n".join(out) + "\n"


SAMPLE = [
    "Mega-DOS 2.0  (c) 2026 Bob Green          ACRTC-3 640x480, 16 colours",
    "",
    "/rom0/# ls -l /rom0/bin",
    "-rwxr-xr-x  1 root  17556 Dec  3 12:57 cfinfo",
    "-rwxr-xr-x  1 root  15702 Dec  3 12:46 emutos",
    "-rwxr-xr-x  1 root  61440 Nov 30 18:21 kilo",
    "/rom0/# cfinfo 0",
    "  Model:            SanDisk SDCFH-004G      Firmware:   HDX 7.08",
    "  Capacity:         7831152 sectors, 3.7 GB  PIO modes:  0-4",
    "",
    "The quick brown fox jumps over the lazy dog. 0123456789",
    "THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG! @#$%^&*()_+-=",
    "{}[]<>|\\/?~`'\";:,. il1I| O0o 5S 2Z 8B rn m  -- == ->  <=  !=",
    "int main(int argc, char *argv[]) { printf(\"%d\\n\", argc); }",
]


def preview(variants, path, fg=(235, 235, 235), bg=(0, 0, 170), zoom=2):
    """Each variant: (title, glyphs, cell_w, cell_h, first). A strip of
    sample text for each, at 1:1 and zoomed."""
    pad = 12
    blocks = []
    for title, glyphs, cw, ch, first in variants:
        cols = max(len(s) for s in SAMPLE)
        w, h = cols * cw, len(SAMPLE) * ch
        img = Image.new("RGB", (w, h), bg)
        px = img.load()
        for r, line in enumerate(SAMPLE):
            for c, chr_ in enumerate(line):
                rows = glyphs.get(ord(chr_))
                if rows is None:
                    continue
                for y, row in enumerate(rows):
                    for x, on in enumerate(row):
                        if on:
                            px[c * cw + x, r * ch + y] = fg
        blocks.append((title, img))

    # 1:1 strips, then a zoomed crop of the first few lines of each
    title_h = 18
    width = max(b.width for _, b in blocks) + 2 * pad
    crop_lines = 4
    zoomed = []
    for title, img in blocks:
        ch = img.height // len(SAMPLE)
        crop = img.crop((0, 9 * ch, min(img.width, 40 * (img.width // 72)),
                         (9 + crop_lines) * ch))
        zoomed.append((title + f"  (x{zoom})",
                       crop.resize((crop.width * zoom, crop.height * zoom),
                                   Image.NEAREST)))
    width = max(width, max(z.width for _, z in zoomed) + 2 * pad)
    height = sum(b.height + title_h + pad for _, b in blocks) + \
        sum(z.height + title_h + pad for _, z in zoomed) + pad
    sheet = Image.new("RGB", (width, height), (40, 40, 40))
    d = ImageDraw.Draw(sheet)
    y = pad
    for title, img in blocks + zoomed:
        d.text((pad, y), title, fill=(255, 255, 255))
        y += title_h
        sheet.paste(img, (pad, y))
        y += img.height + pad
    sheet.save(path)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[1])
    ap.add_argument("font")
    ap.add_argument("--cell", type=parse_cell, default=(8, 16),
                    help="cell size WxH (default 8x16)")
    ap.add_argument("--name", required=True, help="C name of the font")
    ap.add_argument("--first", type=lambda s: int(s, 0), default=0x20)
    ap.add_argument("--last", type=lambda s: int(s, 0), default=0x7E)
    ap.add_argument("--render", choices=["mono", "auto", "threshold"],
                    default="mono")
    ap.add_argument("--threshold", type=int, default=110)
    ap.add_argument("--fit", choices=["hhea", "bbox"], default="hhea")
    ap.add_argument("--x-shift", type=int, default=0)
    ap.add_argument("--y-shift", type=int, default=0)
    ap.add_argument("--size-adjust", type=float, default=1.0,
                    help="scale the size by this (1.0 = advance fills the cell)")
    ap.add_argument("--fix", help="file of hand-drawn glyphs to use instead")
    ap.add_argument("--notice", help="text file whose contents go in the header")
    ap.add_argument("--out", help="C file to write (default NAME.c)")
    ap.add_argument("--preview", help="PNG to write a preview to")
    args = ap.parse_args()

    cw, ch = args.cell
    glyphs, missing, clipped, ppem, baseline = render(
        args.font, cw, ch, args.first, args.last, args.render, args.threshold,
        args.fit, args.x_shift, args.y_shift, args.size_adjust)
    if args.fix:
        apply_fixes(glyphs, read_fixes(args.fix), cw, ch, baseline)
    notice = open(args.notice).read().splitlines() if args.notice else None
    with open(args.out or f"{args.name}.c", "w") as f:
        f.write(to_c(glyphs, cw, ch, args.first, args.last, args.name,
                     args.font.split("/")[-1], notice, args))
    print(f"{args.name}: {cw}x{ch}, {ppem:.2f} px/em, baseline at row "
          f"{baseline}, {args.last - args.first + 1} characters")
    controls = [c for c in missing if c < 0x20 or 0x7F <= c <= 0x9F]
    others = [c for c in missing if c not in controls]
    if controls:
        print(f"  {len(controls)} control codes left blank")
    if others:
        print("  not in the font (left blank): " +
              " ".join(f"${c:02X}" for c in others))
    if clipped:
        print("  cut off at the cell's edge (pixels): " +
              " ".join(f"${c:02X}:{n}" for c, n in sorted(clipped.items())))
    if args.preview:
        preview([(f"{args.name} ({args.render})", glyphs, cw, ch, args.first)],
                args.preview)


if __name__ == "__main__":
    main()
