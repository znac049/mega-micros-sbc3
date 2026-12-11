# Makefile for uemacs on Mega-DOS (the build glue: MIT License)

# Copyright (c) 2026 Bob Green

# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documentation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to whom the Software is
# furnished to do so, subject to the following conditions:

# The above copyright notice and this permission notice shall be included in all
# copies or substantial portions of the Software.

# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
# SOFTWARE.

DISKS = romdisk


# uEmacs/PK's own copying policy is in README: free for any non-commercial
# purpose. See MEGA-DOS.md for what changed.

DISKS = tools

# termio.c, posix.c and tcap.c are the UNIX terminal: megados.c instead
CSOURCES = basic.c bind.c bindable.c buffer.c display.c ebind.c eval.c \
           exec.c execute.c file.c fileio.c flook.c input.c isearch.c line.c \
           lock.c main.c megados.c mlout.c names.c pklock.c random.c region.c \
           search.c spawn.c utf8.c util.c window.c word.c wrapper.c

ifndef MEGA_MICROS_DIR
$(error ERROR: MEGA_MICROS_DIR not set)
endif

-include $(MEGA_MICROS_DIR)/src/diskimages/stdenv.mk

EXTRA_CFLAGS += -D__MEGA_DOS__ -DPROGRAM=uemacs -Wno-unused-parameter

# The startup file (ue.rc, as emacs.rc) and the help file, in lib/uemacs
install: install-data

install-data:
	@for disk in $(DISKS); do \
		dest=$(DISK_TREES_DIR)/$$disk/lib/uemacs; \
		echo "  uemacs startup and help files -> $$disk/lib/uemacs"; \
		$(MKDIR) $$dest && cp ue.rc $$dest/emacs.rc && cp emacs.hlp $$dest/ || exit 1; \
	done

.PHONY: install-data
