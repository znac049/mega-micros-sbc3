# linux - start Linux

## Synopsis

```
linux [-i <ramdisk>] [-m <base>,<size>]... [-t <machine type>]
      [<kernel> [<kernel argument>...]]
```

## Description

**linux** loads a Linux/m68k kernel and starts it. It doesn't come back:
Mega-DOS is gone until the board is reset.

**_<kernel>_** is the kernel's ELF file, **vmlinux**, not a compressed one.
It can be stripped, which makes it much quicker to load. Without it,
**/rom0/boot/linux** is used. Everything after it is the kernel's command
line (up to 255 characters). A kernel built with **CONFIG_BOOTPARAM**
ignores it, and always uses the one built into it.

It's on the ROM disk, in **/rom0/bin**.

## Options

| Option | |
|---|---|
| **-i** _<ramdisk>_ | an initial ramdisk (an initramfs or initrd image) |
| **-m** _<base>_**,**_<size>_ | tell Linux about this RAM, instead of what the monitor found. Up to 4. The kernel goes in the first |
| **-t** _<machine type>_ | the machine type number, instead of 16 |

Numbers can be decimal or `0x` hex, with **K** or **M** after them.

## Example

```
linux -i /cf0a/initrd.gz /cf0a/vmlinux console=ttyXR0,115200 rdinit=/init
```

## What it does

1. Asks the monitor what RAM it found.
2. Reads the kernel into a block of the monitor's memory, zeroing its BSS,
   and the ramdisk after it.
3. Writes the kernel's **bootinfo** just after the kernel, where Linux/m68k
   looks for it: the machine type, CPU (68030), MMU, FPU (if there's one),
   each bank of RAM, the ramdisk and the command line.
4. Puts the CompactFlash card back into 16-bit transfer mode.
5. Stops the monitor's timer and serial interrupts. The DUART's speeds are
   left as they are, so the kernel can print before its driver starts.
6. Turns off the MMU and caches, in case **dcache** had them on.
7. Copies a small trampoline above the staged kernel. It copies the kernel
   to the start of the first RAM (at $1000), over the monitor, and jumps to
   its entry point.

The ramdisk is always in the first piece of RAM, as a kernel built with
**CONFIG_SINGLE_MEMORY_CHUNK** ignores the rest.

## The machine type

Linux has no official number for the SBC-3. 16 is this program's choice: 14
is the last one Linux has given out, and Mackerel's kernels use 15. The
kernel's **MACH_SBC3** has to be the same.

A Mackerel-30 kernel makes its own bootinfo in **head.S**, over what this
program passes it, so it can't be used here. Use one built from
**sbc3_defconfig**.

## Checking it

**bootcheck** (`src/diskimages/src/linux/test`) is a stand-in for a kernel
that prints the bootinfo it was given, and the state of the CPU, on SER1.

## Messages

| Message | |
|---|---|
| `Not a 32-bit big-endian ELF file` | is it vmlinux.gz, or a zImage? |
| `isn't a Linux/m68k kernel` | the magic number at its start is missing |
| `doesn't fit in the RAM at ...` | the kernel is too big for the first bank |
| `Not enough free memory to stage the kernel` | there isn't room for the copy |
| `There isn't room for the ramdisk` | it doesn't fit in the first bank with the kernel |
| `The monitor can't report its RAM` | the monitor is older than this program |

## Exit status

It only returns if it couldn't start the kernel: 1 for wrong arguments, 2
if the monitor can't report its RAM, 3 if a file can't be opened or the
kernel isn't right, 4 if there isn't room, and 5 if reading failed or it
isn't a Linux kernel.

## See also

**netbsd**, **emutos**, **megados**, **dcache**.
