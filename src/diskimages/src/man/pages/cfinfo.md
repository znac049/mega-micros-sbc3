# cfinfo - describe the CompactFlash cards fitted

## Synopsis

```
cfinfo [-x] [0 | 1]
```

## Description

**cfinfo** asks each CompactFlash card on the CF board to identify itself
(the ATA IDENTIFY DEVICE command) and prints what it says: who made it, its
size and geometry, the transfer modes and features it claims, and whether
its first sector can be read.

Some cards work on the SBC-3 and some don't. The **Summary** line at the end
of each card's report is meant for keeping a list of which are which.

It talks to the card directly, as Mega-DOS's own driver does, and leaves it
as it found it: 16-bit transfers, with the master selected. It only reads:
nothing is written to the card.

It's on the ROM disk, in **/rom0/bin**.

## Options

| Option | |
|---|---|
| `0` | only the master (the first drive position) |
| `1` | only the slave (the second) |
| `-x` | also dump the raw IDENTIFY data, as 256 words in hex |

With neither `0` nor `1`, both positions are checked, master first.

## Output

For each card, as reported by the card itself:

- **Model**, **Serial number**, **Firmware**.
- **Device type**: the first IDENTIFY word, with what it means (the
  CompactFlash signature, or an ATA device, removable or not).
- **Capacity**, in sectors and in MB or GB, and the **CHS** geometry.
- **LBA**, **DMA** and **IORDY** support.
- **PIO modes**, and any **Multiword** or **Ultra DMA** modes.
- CF-specific **True IDE** modes and **power**, where the card gives them.
- **Max multiple** (sectors a block), **ATA versions** and **Features**.
- **IDENTIFY checksum**: good or BAD.
- **Read sector 0**: whether a sector could actually be read.

and then the summary, one line:

```
Summary: <model> | fw <firmware> | <size> | PIO <n> | $<type> | <read>
```

**No card** means nothing is answering in that position.

## Exit status

0 if at least one card answered, 1 if none did.

## See also

**megados** (the CF hot-plug, **eject** and **mount** commands).
