# mandel - draw the Mandelbrot set

## Synopsis

```
mandel [-i iterations] [<x> <y> <width>]
```

## Description

**mandel** draws the Mandelbrot set on the ACRTC-3's screen, full screen
(640x480, 16 colours), a line at a time as it's worked out. Points in the
set are black; the rest are coloured by how quickly they escape.

*x* and *y* are the middle of the picture (default -0.5, 0), and *width*
how much of the real axis it shows (default 3.2); the height is three
quarters of the width. **-i** sets the most iterations for a point
(default 64, up to 4000): more shows more detail near the edge of the set,
and takes longer.

A key stops the drawing early. When it's finished, a key goes back to the
console, which says how long the picture took.

## Examples

```
mandel                                  the whole set
mandel -i 128 -0.75 0.1 0.06            Seahorse Valley
mandel -i 200 -0.7453 0.1127 0.0065     a spiral in it
```

## Notes

The 68030 here has no FPU, so the sums are done in fixed point (8 bits of
integer, 24 of fraction). That's good for widths down to about 0.0005;
narrower than that, the pixels become blocks. Points in the main cardioid
and the circle to its left are known to be in the set, and aren't worked
out, and a picture centred on the real axis is worked out for its top half
and mirrored, so the whole set is much quicker than a close-up.

It needs the ACRTC-3 (it draws on **//con**), whether or not the console is
on the screen.

## See also

**showpcx**, **palette**, **color**
