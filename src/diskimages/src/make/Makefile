# make: pdpmake, Ron Yorston's public domain POSIX make
# (https://github.com/rmyorston/pdpmake), for Mega-DOS. The sources are
# pdpmake's, unchanged apart from what MEGA-DOS.md lists; mega_compat.h
# supplies what Mega-DOS's library doesn't have.

DISKS = tools
PROGRAM_BASENAME = make

ifndef MEGA_MICROS_DIR
$(error ERROR: MEGA_MICROS_DIR not set)
endif

-include $(MEGA_MICROS_DIR)/src/diskimages/stdenv.mk

CFLAGS := $(filter-out -std=c11 -pedantic,$(CFLAGS)) -std=gnu99
EXTRA_CFLAGS += -Icompat -include mega_compat.h -Wno-unused-parameter -Wno-sign-compare -Wno-implicit-fallthrough
