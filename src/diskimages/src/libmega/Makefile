ifndef MEGA_MICROS_DIR
$(error ERROR: MEGA_MICROS_DIR not set)
endif

# The C library, its headers and what's needed to link with it, for
# building programs on the board itself (with vbcc, vasm and vlink):
#
#   /include      the library's headers
#   /lib          libmega.a, crt0.o, libgcc.a (gcc's 64-bit division,
#                 which libmega uses) and program.ld, the link script for
#                 vlink (src/link_scripts/bios/vlink.ld)
#
# It isn't a program, so this Makefile does what stdenv.mk would: "all"
# builds nothing (the library is built before the programs), and
# "install" copies the files onto each disk's tree.

DISKS = tools

include $(MEGA_MICROS_DIR)/src/diskimages/disks.mk

GCC_68K_PFX ?= m68k-linux-gnu
CC          = $(GCC_68K_PFX)-gcc
STRIP       = $(GCC_68K_PFX)-strip

BUILT_INC = $(MEGA_MICROS_DIR)/built/include
BUILT_LIB = $(MEGA_MICROS_DIR)/built/lib/bios
LIBGCC    = $(shell $(CC) -print-libgcc-file-name)

UNKNOWN_DISKS = $(filter-out $(ALL_DISKS),$(DISKS))

all:

install:
ifneq ($(UNKNOWN_DISKS),)
	$(error libmega: unknown disk(s) "$(UNKNOWN_DISKS)" in DISKS - see disks.mk)
endif
	@if [ ! -f $(BUILT_LIB)/libmega.a ]; then \
		echo "libmega: build the library first (make lib)"; exit 1; \
	fi
	@for disk in $(DISKS); do \
		tree=$(DISK_TREES_DIR)/$$disk; \
		echo "  libmega, headers -> $$disk/lib, $$disk/include"; \
		mkdir -p $$tree/lib $$tree/include && \
		cp -rp $(BUILT_INC)/. $$tree/include/ && \
		$(STRIP) -g -o $$tree/lib/libmega.a $(BUILT_LIB)/libmega.a && \
		cp $(BUILT_LIB)/crt0.o $$tree/lib/ && \
		cp $(LIBGCC) $$tree/lib/libgcc.a && \
		cp $(BUILT_LIB)/vlink.ld $$tree/lib/program.ld && \
		if [ -f $(BUILT_LIB)/libcurses.a ]; then \
			echo "  libcurses -> $$disk/lib"; \
			$(STRIP) -g -o $$tree/lib/libcurses.a $(BUILT_LIB)/libcurses.a; \
		fi || exit 1; \
	done

clean:

disks:
	@echo "libmega: $(DISKS)"

.PHONY: all install clean disks
