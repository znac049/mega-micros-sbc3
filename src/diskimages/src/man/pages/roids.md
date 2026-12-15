# roids - shoot the rocks (like Asteroids Deluxe)

## Synopsis

```
roids [-t]
```

## Description

**roids** is a rock-shooting game that plays like Atari's Asteroids
Deluxe (1981), drawn as vectors on the ACRTC-3's screen and played on the
PS/2 keyboard.

Fly the ship around the screen, which wraps at the edges, and shoot the
rocks: a big one breaks into two middle-sized ones, they break into two
small ones, and the small ones break up. When they're all gone the next,
bigger, wave comes. Flying saucers come across now and then and shoot at
the ship: the little one aims. From the second wave on, a hexagon of six
red wedges drifts in. Shot, it breaks into three pairs, and a pair into
two wedges, and the pieces come after the ship.

As in Deluxe, there's no hyperspace: the ship has shields instead. While
they're up, rocks and wedges bounce off it and shots are stopped, but they
wear down (the bar under the score shows what's left), the ship can't fire,
and its thrust is halved. A saucer that hits the ship with half its shields
or more left is destroyed. Every new ship has full shields.

| Key | |
|---|---|
| Left, Right | turn |
| Up | thrust |
| Space (or Ctrl) | fire |
| Down | shields |
| P | pause |
| Escape | end the game; quit, from the title screen |

The keypad's 4, 6, 8 and 2 (or 5) and 0, and A, D, W and S, work too.

| Points | |
|---|---|
| big, middle, small rock | 20, 50, 100 |
| big, small saucer | 200, 1000 |
| the wedges' hexagon, a pair, a wedge | 50, 100, 200 |

There's a ship to start with and two to come, another every 10,000
points (up to 10), and the best five scores are kept until **roids** ends.

**-t** draws a test picture instead, of everything the acrtc3 library
draws (lines, circles, rectangles, filled ones, dots, rows of pixels and
the font), and how many frames a second it's managing. Escape or Space
stops it.

## Notes

It needs the ACRTC-3 and the PS/2 keyboard (it uses the key presses and
releases, BIOS_KEYS). Pause/Break stops it at any time.

The game runs at 60 steps a second, however fast it's drawn. It's drawn
with the acrtc3 library, on three pages of video memory, so nothing's ever
seen half drawn, and each picture's lines are rubbed out (drawn again in
black) before the page's next, rather than the page being cleared.

The ship, rocks and wedges are the original's shapes, and its shields,
torpedoes and points work as the original's source has them; the rest is
written to behave like it.

## See also

**keys**, **mandel**, **acrtc3**(3)
