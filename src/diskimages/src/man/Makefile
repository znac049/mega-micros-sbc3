# MIT License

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

# man: shows manual pages (Markdown documents), formatted, a screen at a
# time. It and its pages go on the tools disk: the pages in man/, which
# is where man looks (MANPATH, or the man directory on each disk).
DISKS = tools
EXTRA_LIBS = -lcurses

ifndef MEGA_MICROS_DIR
$(error ERROR: MEGA_MICROS_DIR not set)
endif

-include $(MEGA_MICROS_DIR)/src/diskimages/stdenv.mk

# Relink when the curses library changes, as for libmega
$(ELF): $(SYSLIBDIR)/libcurses.a

# The pages: man's own (pages/), and documents from elsewhere in the tree,
# under the names they're read by (page:file)
SRC_TOP = $(MEGA_MICROS_DIR)/src
DOC_PAGES = megados:$(SRC_TOP)/mega-dos/micromon_user.md \
            curses:$(SRC_TOP)/curses/README.md \
            make:$(SRC_TOP)/diskimages/src/make/MEGA-DOS.md \
            umoria:$(SRC_TOP)/diskimages/src/umoria/MEGA-DOS.md \
            uemacs:$(SRC_TOP)/diskimages/src/uemacs/MEGA-DOS.md

install: install-pages

install-pages:
	@for disk in $(DISKS); do \
		dest=$(DISK_TREES_DIR)/$$disk/man; \
		echo "  manual pages -> $$disk/man"; \
		$(MKDIR) $$dest && cp pages/*.md $$dest/ || exit 1; \
		for doc in $(DOC_PAGES); do \
			cp $${doc#*:} $$dest/$${doc%%:*}.md || exit 1; \
		done; \
	done

.PHONY: install-pages
