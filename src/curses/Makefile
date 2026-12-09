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

# libcurses: a small curses for Mega-DOS programs (see README.md). Built
# for programs (the BIOS library), and installed beside libmega:
#
#   built/include/curses.h
#   built/lib/bios/libcurses.a
#
# Link a program with it by adding -lcurses (EXTRA_LIBS = -lcurses with
# stdenv.mk), and with cc on the board, cc ... -lcurses.

ifndef MEGA_MICROS_DIR
$(error MEGA_MICROS_DIR is not set)
endif

INSTALL_DIR = $(MEGA_MICROS_DIR)/built
INSTALL_INC = $(INSTALL_DIR)/include
INSTALL_LIB = $(INSTALL_DIR)/lib/bios
INCDIR      = $(MEGA_MICROS_DIR)/src/lib/include

CPU     ?= 68030
PFX      = m68k-linux-gnu
CC       = $(PFX)-gcc
AR       = $(PFX)-ar
RANLIB   = $(PFX)-ranlib
CFLAGS   = -std=c11 -ffreestanding -nostdinc -ffunction-sections -fdata-sections \
           -fomit-frame-pointer -Wall -Wextra -Wpedantic -Werror \
           -mcpu=$(CPU) -march=$(CPU) -mtune=$(CPU) -msoft-float \
           -I$(INCDIR) -I. -DUSEBIOS -g -O2
DEPFLAGS = -MMD -MP

OBJ_DIR  = obj
SOURCES  = $(wildcard *.c)
OBJECTS  = $(addprefix $(OBJ_DIR)/,$(SOURCES:.c=.o))
LIB      = $(OBJ_DIR)/libcurses.a

all: $(LIB)

$(LIB): $(OBJECTS)
	rm -f $@
	$(AR) rcs $@ $^

$(OBJ_DIR)/%.o: %.c Makefile | $(OBJ_DIR)
	$(CC) -c $(CFLAGS) $(DEPFLAGS) -o $@ $<

$(OBJ_DIR):
	mkdir -p $@

install: $(LIB)
	mkdir -p $(INSTALL_INC) $(INSTALL_LIB)
	cp -p curses.h $(INSTALL_INC)/
	cp -p $(LIB) $(INSTALL_LIB)/

clean:
	rm -rf $(OBJ_DIR)

.PHONY: all install clean

-include $(OBJECTS:.o=.d)
