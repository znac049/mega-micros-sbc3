# netbsd - start NetBSD

## Synopsis

```
netbsd [<kernel> [<device tree blob>]]
```

## Description

**netbsd** loads a NetBSD kernel and starts it. It doesn't come back:
Mega-DOS is gone until the board is reset.

**_<kernel>_** is a big-endian m68k ELF kernel. Without it,
**/rom0/boot/netbsd** is used. **_<device tree blob>_**, a compiled device
tree (`.dtb`), is optional: without it, the kernel uses the one built into
it.

NetBSD needs its root filesystem: a UFS-formatted card in the first CF
position.

It's on the ROM disk, in **/rom0/bin**.

## What it does

1. Reads the kernel's ELF headers, and checks its entry point is inside it.
2. Reads its loadable segments into a block of the monitor's memory, zeroing
   the gaps and the BSS, and puts the device tree, if one was given, just
   after the end of the kernel (where hb68k's `fdt_bootstrap1()` looks).
3. Patches the memory the device tree describes to match the RAM the monitor
   found at boot. This is the given tree, or the kernel's own, found through
   its `dt_blob_start` symbol. Each **/memory** entry whose base is a bank's
   base gets that bank's size, and any other entry is removed. So build the
   device tree with the most RAM you might fit. Each change is listed, as
   **Bank** *n* (with what it **was**) or **Removed**.
4. Puts the CompactFlash card back into 16-bit transfer mode. The monitor
   uses 8-bit mode, which the card keeps until it's reset, and NetBSD's
   `wdc` driver reads 16 bits at a time.
5. Copies a small trampoline above the staged kernel, with its own stack.
   With interrupts off, it copies the kernel down to its load address, over
   the monitor, and jumps to its entry point.

## Messages

| Message | |
|---|---|
| `No dt_blob_start symbol (is the kernel stripped?)` | the built-in device tree can't be found, so its memory isn't patched |
| `none of its memory matches the RAM fitted` | no /memory entry starts at a bank's base |
| `Warning: the kernel ends at ..., which isn't 8-byte aligned` | a device tree given after it may not be found |
| `Not enough free memory to stage the kernel` | there isn't room for the copy |
| `The monitor can't report its RAM` | the monitor is older than this program |

## Exit status

It only returns if it couldn't start the kernel: 1 for wrong arguments, 2
if the monitor can't report its RAM, 3 if the kernel or device tree can't be
opened or the kernel isn't right, 4 if there isn't room, 5 if reading
failed or a device tree isn't valid, and 6 if the device tree's memory
couldn't be patched.

## See also

**emutos**, **megados**.
