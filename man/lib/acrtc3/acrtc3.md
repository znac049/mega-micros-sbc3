% acrtc3(3) Version 1.0 | Library Functions Manual
***

## NAME

**acrtc3** — drawing on the ACRTC-3's screen

### LIBRARY

libmega C library (-lmega)

### SYNOPSIS

```
#include <acrtc3.h>

int acrtc3_open(void);
void acrtc3_close(void);
const char *acrtc3_error(void);
int acrtc3_ok(void);
void acrtc3_wait(void);

void acrtc3_palette(const uint8_t rgb[16][3]);
void acrtc3_set_palette(int colour, uint8_t r, uint8_t g, uint8_t b);
void acrtc3_colour(int colour);
void acrtc3_background(int colour);
void acrtc3_clear(void);

void acrtc3_dot(int x, int y);
void acrtc3_line(int x0, int y0, int x1, int y1);
void acrtc3_lines(const int16_t *xy, int points, int closed);
void acrtc3_rect(int x, int y, int w, int h);
void acrtc3_fill(int x, int y, int w, int h);
void acrtc3_circle(int x, int y, int r);
void acrtc3_text(const char *s, int x, int y, int scale);
int acrtc3_text_width(const char *s, int scale);
void acrtc3_pixels(int x, int y, int n, const uint8_t *colours);

int acrtc3_pages(int pages, int mode);
void acrtc3_frame_begin(void);
void acrtc3_frame_end(void);
```

### DESCRIPTION

The ACRTC-3's screen is 640 x 480 pixels (**ACRTC3_WIDTH**,
**ACRTC3_HEIGHT**) in 16 colours. x goes across and y down, from (0, 0)
at the top left. Everything drawn is clipped to the screen.

**The screen.** **acrtc3_open()** takes the screen from the console, as a
full-screen program does (the console's alternate screen, cleared, with no
cursor), and sets the console's 16 colours: **ACRTC3_BLACK**,
**ACRTC3_BLUE**, **ACRTC3_GREEN**, **ACRTC3_CYAN**, **ACRTC3_RED**,
**ACRTC3_MAGENTA**, **ACRTC3_BROWN**, **ACRTC3_LIGHT_GREY**,
**ACRTC3_DARK_GREY**, **ACRTC3_LIGHT_BLUE**, **ACRTC3_LIGHT_GREEN**,
**ACRTC3_LIGHT_CYAN**, **ACRTC3_LIGHT_RED**, **ACRTC3_LIGHT_MAGENTA**,
**ACRTC3_YELLOW** and **ACRTC3_WHITE**. **acrtc3_close()** waits for the
drawing to finish and gives the screen back; the console puts back its
text and colours. If a program ends without it (or is stopped with
Pause/Break), the screen is given back anyway.

The card draws while the program goes on: **acrtc3_wait()** waits until
it's drawn everything sent to it. If the card stops answering, drawing
stops: **acrtc3_ok()** says whether it's still answering, and
**acrtc3_error()** says what went wrong, with **acrtc3_open()** too.

**Colours.** **acrtc3_palette()** sets all 16 colours, and
**acrtc3_set_palette()** one, as red, green and blue from 0 to 255 (the
RAMDAC uses the top 6 bits of each). Changing a colour changes it
everywhere it's on the screen at once.

**acrtc3_colour()** sets the colour for what's drawn next (white to start
with). **acrtc3_background()** sets the colour for clearing and rubbing
out (black to start with), and **acrtc3_clear()** clears the page being
drawn on to it.

**Drawing.** These are drawn by the card, in the current colour:

* **acrtc3_dot()**: a pixel.
* **acrtc3_line()**: a line, both ends included.
* **acrtc3_lines()**: lines joining **points** points, given as x, y, x, y,
  ...; with **closed**, back to the first.
* **acrtc3_rect()**: the outline of a rectangle **w** wide and **h** high,
  from (x, y).
* **acrtc3_fill()**: a filled rectangle.
* **acrtc3_circle()**: a circle of radius **r** around (x, y), as a polygon
  with more sides the bigger it is.
* **acrtc3_text()**: text in a vector font (the vector arcade games' kind),
  with its top left at (x, y). At **scale** 1 a letter is 5 pixels wide
  and 7 high, 6 apart; at 2 twice that, and so on. Letters, digits and
  most punctuation (lower case is drawn as capitals).
  **acrtc3_text_width()** says how wide it is.

**acrtc3_pixels()** writes a row of **n** pixels from (x, y) to the right,
each its own colour (0-15) from **colours**, straight into video memory:
for pictures (four pixels at a time, so it's quickest when x and n are
multiples of 4).

**Pages.** For moving pictures, the screen has pages (**pages**, up to 3:
there's room for three in video memory). Each picture is drawn between
**acrtc3_frame_begin()** and **acrtc3_frame_end()** on a page that isn't on
the screen, and **acrtc3_frame_end()** waits for it to be finished and
shows it. With two pages the picture is drawn on the page that's just
been taken off the screen, so each picture waits a frame (18 ms) after the
last before it can start. With three it's drawn on the one that was on the
screen before that, so nothing's ever seen half drawn, and there's no
waiting unless pictures take less than 18 ms to draw.

What happens to a page before each picture depends on **mode**:

* **ACRTC3_KEEP**: nothing: it still has whatever was drawn on it.
* **ACRTC3_CLEAR**: it's cleared in the background colour.
* **ACRTC3_RUB_OUT**: the lines, dots, rectangles, circles, text and
  filled rectangles of its last picture are drawn again in the background
  colour. That's much quicker than clearing it, if they don't cover much
  of the screen. Pixels from **acrtc3_pixels()** aren't rubbed out.

**acrtc3_pages()** clears all the pages in the background colour and
shows the first. With one page (as it starts) everything's drawn straight
onto the screen, and the frames just clear it or rub it out first.

### EXAMPLE

```
#include <stdio.h>
#include <acrtc3.h>

int main(void)
{
    if (acrtc3_open() != 0) {
        fprintf(stderr, "%s\n", acrtc3_error());
        return 1;
    }
    acrtc3_pages(3, ACRTC3_RUB_OUT);
    for (int x = 0; x < 600; x += 2) {
        acrtc3_frame_begin();
        acrtc3_colour(ACRTC3_YELLOW);
        acrtc3_circle(x + 20, 240, 20);
        acrtc3_colour(ACRTC3_WHITE);
        acrtc3_text("HELLO", 20, 20, 3);
        acrtc3_frame_end();
    }
    acrtc3_close();
    return 0;
}
```

### RETURN VALUE

**acrtc3_open()** and **acrtc3_pages()** return 0, or -1. **acrtc3_ok()**
returns 1 while the card's answering, otherwise 0.

### ERRORS

**acrtc3_open()** fails if there's no ACRTC-3 (no //con), or the card
isn't responding. **acrtc3_pages()** fails if the screen isn't open, or
for more than 3 pages.

### NOTES

Nothing's drawn until **acrtc3_open()**, or after **acrtc3_close()**.

The card has no way to tell a program when the screen's in its vertical
blank that can be relied on (its raster count reads wrongly when it's read
often), which is why three pages are needed to be sure of never showing a
half-drawn picture.

**roids** (**roids -t** draws a test picture of everything here) and
**mandel** on the tools disk use it.

### BUGS

See GitHub Issues: <https://github.com/znac049/mega-micros-sbc3/issues>

### AUTHOR

Bob Green <bob@chippers.org.uk>

### SEE ALSO

**keys**(3)
