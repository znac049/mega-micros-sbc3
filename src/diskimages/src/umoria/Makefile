# MIT License (this Makefile: umoria itself is GPL-3.0-or-later, see LICENSE)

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

# Umoria 5.7 (C++14), for Mega-DOS: see MEGA-DOS.md.
#
# On the disk, the program goes in bin/ and its files in games/umoria/
# (data/, the score list, and saved games). The game finds that directory
# from where it was run: <disk>/bin/umoria uses <disk>/games/umoria, or
# $UMORIA_DIR if that's set.

DISKS = tools
PROGRAM_BASENAME = umoria

CXXSOURCES = $(wildcard src/*.cpp)
CSOURCES =
CINCLUDES =
EXTRA_LIBS = -lcurses

ifndef MEGA_MICROS_DIR
$(error ERROR: MEGA_MICROS_DIR not set)
endif

-include $(MEGA_MICROS_DIR)/src/diskimages/stdenv.mk

# Umoria's own code, as its CMake build compiles it: C++14, no warnings
CXXFLAGS := $(filter-out -std=c++20 -Wall -Wextra -Werror -pedantic,$(CXXFLAGS)) -std=c++14 -w
EXTRA_CXXFLAGS += -D__MEGA_DOS__

$(OBJECTS): | $(OBJ_DIR)/src
$(OBJ_DIR)/src:
	$(MKDIR) $@

# Relink when the curses library changes, as for libmega
$(ELF): $(SYSLIBDIR)/libcurses.a

# The version, and its date in CHANGELOG.md, for the title screen and the
# version list (CMake's configure_file() does this upstream)
VERSION_PART = $(shell sed -n 's/.*CURRENT_VERSION_$(1) = \([0-9]*\);.*/\1/p' src/version.h)
UMORIA_VERSION := $(call VERSION_PART,MAJOR).$(call VERSION_PART,MINOR).$(call VERSION_PART,PATCH)
UMORIA_DATE := $(shell sed -n 's/^\#\# $(subst .,\.,$(UMORIA_VERSION)) (\([0-9-]*\)).*/\1/p' CHANGELOG.md)

DATA_FILES = help.txt help_wizard.txt rl_help.txt rl_help_wizard.txt welcome.txt \
             death_tomb.txt death_royal.txt
GEN_FILES  = $(OBJ_DIR)/data/splash.txt $(OBJ_DIR)/data/versions.txt

$(OBJ_DIR)/data/%.txt: data/%.txt.in src/version.h CHANGELOG.md
	$(MKDIR) $(OBJ_DIR)/data
	sed -e 's/$${umoria_version}/$(UMORIA_VERSION)/g' \
	    -e 's/$${current_date}/$(UMORIA_DATE)/g' $< >$@

all: $(GEN_FILES)

install: install-data

install-data: $(GEN_FILES)
	@for disk in $(DISKS); do \
		dest=$(DISK_TREES_DIR)/$$disk/games/umoria; \
		echo "  umoria files -> $$disk/games/umoria"; \
		$(MKDIR) $$dest/data && \
		cp $(addprefix data/,$(DATA_FILES)) $(GEN_FILES) $$dest/data/ && \
		cp data/scores.dat LICENSE AUTHORS $$dest/ || exit 1; \
	done

.PHONY: install-data
