# showpcx for Mega-DOS

Rob Gowin's [ShowPCX](https://github.com/codesmythe/ShowPCX_ACRTC), which
shows PCX pictures on Steve Crompton's ACRTC-2 card, ported to the SBC-3's
ACRTC-3. It's GPL 2.0 or later (COPYING.md), as the original is.

What changed from ShowPCX 0.0.4:

- The card isn't set up again: the monitor has it at 640 x 480 in 16
  colours for its console, and ShowPCX's own set-up (single access mode)
  was for the ACRTC-2.
- It takes the screen from the console with `ESC [ ?1049h` (written to
  `//con`) and gives it back with `ESC [ ?1049l`, after a key is pressed,
  so the console's text and colours come back.
- More of PCX: 1-bit planes (the usual way to store 16 colours), 1, 2, 4
  and 8 bits a pixel, uncompressed files, padded lines, runs that go on
  into the next line, and 256-colour pictures, shown in the 16 colours they
  use most. Bigger pictures than the screen have their middle shown
  (ShowPCX's line buffer overflowed), and smaller ones are centred.
- Every wait on the card has a limit.
- libmega instead of libcmini; `-i` prints the header and `-r` swaps the
  order of the pixels in a word.

The files: `showpcx.c` (the program), `pcx.c` (reading PCX files) and
`acrtc.c` (drawing on the card; `screen.h` is all the rest sees of it).
