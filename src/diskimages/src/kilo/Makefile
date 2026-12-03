ifndef MEGA_MICROS_DIR
$(error ERROR: MEGA_MICROS_DIR not set)
endif

# kilo: Salvatore Sanfilippo's small text editor (https://github.com/antirez/kilo),
# for the serial console. The changes for the board are in kilo.c, marked
# with MEGA_MICROS; see README.md.

DISKS = tools romdisk

-include $(MEGA_MICROS_DIR)/src/diskimages/stdenv.mk

# Third-party code: build it without -Werror/-pedantic/-Wextra
CFLAGS := $(filter-out -std=c11 -Werror -pedantic -Wextra,$(CFLAGS)) -std=gnu99
EXTRA_CFLAGS += -DMEGA_MICROS
