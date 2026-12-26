# Builds bootcheck, the stand-in kernel for testing the linux command. Not
# one of the disk image programs: copy it to files/romdisk/boot, or a card.

PFX = m68k-linux-gnu-

bootcheck: bootcheck.c bootcheck.ld
	$(PFX)gcc -m68030 -msoft-float -Os -Wall -Wextra -ffreestanding -fno-pic -no-pie -nostdlib \
		-fno-builtin -static -Wl,-T,bootcheck.ld -Wl,-z,max-page-size=0x2000 -Wl,-z,noexecstack \
		-Wl,--build-id=none -o $@ bootcheck.c

clean:
	rm -f bootcheck

.PHONY: clean
