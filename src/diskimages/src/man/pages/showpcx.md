# showpcx - show a PCX picture on the screen

## Synopsis

```
showpcx [-i] [-r] <file>[.PCX]
```

## Description

**showpcx** shows the PCX picture **_<file>_** on the ACRTC-3 screen until
a key is pressed, then puts the console's text back. If **_<file>_** isn't
there, it tries **_<file>_.PCX** and **_<file>_.pcx**.

The screen is 640 x 480 in 16 colours. A smaller picture is shown in the
middle, on black; of a bigger one, its middle is shown.

PCX pictures of 2, 4, 16 and 256 colours can be shown: with 1-bit planes
(the usual way for 16 colours), or 2, 4 or 8 bits a pixel, compressed or
not. A picture of 256 colours is shown in the 16 it uses most, and every
other colour as the nearest of those. 24-bit colour pictures can't be shown.

It's on the tools disk. It needs the ACRTC-3 card (it draws on `//con`),
and a ROM that understands `ESC [ ?1049h` (see the **megados** manual).

## Options

| Option | |
|---|---|
| `-i` | print what the file's header says, too |
| `-r` | the other order of the pixels in each 16-bit word of video memory: try it if the picture comes out jumbled in groups of four pixels |

## Making pictures

Most paint programs can save PCX files. To shrink a photo down to 16
colours first, ImageMagick's
`convert photo.jpg -resize 640x480 -colors 16 photo.pcx` does both, and the
GIMP's Image > Mode > Indexed (16 colours) before exporting as PCX.

## Notes

A break while the picture is being drawn ends **showpcx**, and the monitor
puts the console back.

**showpcx** is Rob Gowin's ShowPCX for the ACRTC-2
(https://github.com/codesmythe/ShowPCX_ACRTC), ported to Mega-DOS. It's
GPL 2.0 (or later), unlike the rest of Mega-DOS.
