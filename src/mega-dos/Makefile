ifndef MEGA_MICROS_DIR
$(error ERROR: MEGA_MICROS_DIR not set)
endif

.PHONY: first inc_build romdisk scp

BAREMETAL=true
SRCDIRS=block_devices cmd devices ext2fs fat

ROMDISK=romdisk.bin
ROMIMAGE=$(PROGRAM_BASENAME)_rom.bin
MONITORIMAGE=$(PROGRAM_BASENAME).bin

first: inc_build rom
	$(OBJCOPY) -O binary $(ROM_ELF) $(MONITORIMAGE)

scp: first romdisk
	cat $(MONITORIMAGE) inbetween.bin $(ROMDISK) >$(ROMIMAGE)
	@# The checksum goes in romsum (mon_crt0.asm): its address from the map.
	@# Without it patch_sum.py would use the last longword, which can be the
	@# romdisk's, so that's an error
	@addr=`awk '$$2 == "romsum" { print $$1 }' $(MAP)`; \
	if [ -z "$$addr" ]; then echo "romsum isn't in $(MAP)" >&2; exit 1; fi; \
	echo python3 patch_sum.py $(ROMIMAGE) $$addr; \
	python3 patch_sum.py $(ROMIMAGE) $$addr
	scp $(ROMIMAGE) $(REMOTE_USER):$(REMOTE_DIR)
	scp $(ROMIMAGE) bob@192.168.1.60:mame/roms/sbc3

romdisk: first
	python3 makeromfs.py -i $(ROMDISK) -m $(MONITORIMAGE) -s 4 -d $(MEGA_MICROS_DIR)/src/diskimages/trees/romdisk

inc_build:
	./increment_build.sh

-include $(MEGA_MICROS_DIR)/src/stdenv.mk

ROM_LDSCRIPT:=./micromon.ld
FLAGS:=$(FLAGS) -Wno-array-bounds
TO_CLEAN += $(ROMDISK) $(ROMIMAGE) $(MONITORIMAGE)
