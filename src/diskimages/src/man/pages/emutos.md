# emutos - start EmuTOS

## Synopsis

```
emutos [<loader>]
```

## Description

**emutos** loads EmuTOS, the free Atari TOS replacement, and starts it. It
doesn't come back: Mega-DOS is gone until the board is reset.

**_<loader>_** is a raw binary, loaded at **$380000** and started at its
first byte. Without it, **/rom0/boot/emutos_loader** is used.

It's on the ROM disk, in **/rom0/bin**.

## What it does

1. Checks, with the monitor, that $380000 up to the end of the loader is
   all in working RAM.
2. Reads the loader into a block of the monitor's memory first, as the
   loader may be going where the monitor keeps its own tables, which are
   needed until the file has been read.
3. Puts the CompactFlash card back into 16-bit transfer mode (the monitor
   uses 8-bit mode, and EmuTOS's driver expects 16).
4. Stops the interrupts the monitor set up: the PI/T's millisecond timer,
   which EmuTOS doesn't know about, and the DUART's (EmuTOS sets up its
   own).
5. Prints **Starting the loader at $00380000...**, and then, with
   interrupts off, resets the ACRTC-3 video card, so EmuTOS finds it as
   it expects: idle, with its drawing set up. That's done last because the
   console draws on the card too: anything printed afterwards would undo
   some of it, and EmuTOS would hang.
6. Copies a small trampoline above the staged loader, with its own stack.
   With interrupts and the caches off, it copies the loader to $380000 and
   jumps to it.

## Messages

| Message | |
|---|---|
| `isn't all in working RAM` | the loader doesn't fit: is bank 1 fitted? |
| `Not enough free memory to stage the loader` | there isn't room for the copy |
| `The staging area ... overlaps $00380000` | the copy would land on the destination |
| `The monitor can't report its RAM` | the monitor is older than this program |

## Exit status

It only returns if it couldn't start EmuTOS: 1 for wrong arguments, 2 if
the monitor can't report its RAM, 3 if the loader can't be opened or is
empty, 4 if there isn't room for it, and 5 if reading it failed.

## See also

**netbsd**, **megados**.
