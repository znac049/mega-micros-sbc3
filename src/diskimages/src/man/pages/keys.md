# keys - show the keyboard's key presses and releases

## Synopsis

```
keys [-q]
```

## Description

**keys** shows each key on the PS/2 keyboard as it goes down (**+**) and
comes up (**-**), by its name, with the modifiers held and what the key
types when the keyboard is typing, unshifted (as a VT100 or ANSI terminal's keyboard
would: **ESC [ A** for Up). Escape stops it.

**-q** leaves out what the keys type.

It's a test of the keyboard, and an example of `<keys.h>` (BIOS_KEYS),
which games can use to know when keys are pressed and let go, and which
keys are held down.

## Example

```
/cf0a/home# keys
Press and release keys; Escape stops.
+LShift     [Shift]
+a          [Shift]  types a
-a          [Shift]
-LShift
+Up          types ESC [ A
-Up
+F5          types ESC [ 1 5 ~
-F5
+Escape      types ESC
```

## Notes

It needs the keyboard controller (KEMOJO) on SER2. While it runs the
keyboard doesn't type; Pause/Break still stops it.

## See also

**keyboard**
