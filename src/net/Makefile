# libnet: TCP/IP (lwIP) over PPP on a serial port, for Mega-DOS programs.
# Installs libnet.a and net.h; link with EXTRA_LIBS = -lnet.
# test/ has a build for the host (Linux) that tests the library over a
# pseudo-terminal: make -C test check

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

include lwip.mk

CFLAGS   = -std=c11 -ffreestanding -nostdinc -ffunction-sections -fdata-sections \
           -fomit-frame-pointer -Wall -Wextra -Werror \
           -mcpu=$(CPU) -march=$(CPU) -mtune=$(CPU) -msoft-float \
           -I$(INCDIR) -I. $(LWIP_INCLUDES) -DUSEBIOS -g -O2 $(NET_DEFINES)
DEPFLAGS = -MMD -MP
OBJ_DIR  = obj

SOURCES  = net.c net_port_megados.c $(LWIP_SOURCES)
OBJECTS  = $(addprefix $(OBJ_DIR)/,$(notdir $(SOURCES:.c=.o)))
LIB      = $(OBJ_DIR)/libnet.a

vpath %.c $(sort $(dir $(SOURCES)))

all: $(LIB)

$(LIB): $(OBJECTS)
	rm -f $@
	$(AR) rcs $@ $^

$(OBJ_DIR)/%.o: %.c Makefile lwip.mk port/lwipopts.h | $(OBJ_DIR)
	$(CC) -c $(CFLAGS) $(DEPFLAGS) -o $@ $<

$(OBJ_DIR):
	mkdir -p $@

install: $(LIB)
	mkdir -p $(INSTALL_INC) $(INSTALL_LIB)
	cp -p net.h $(INSTALL_INC)/
	cp -p $(LIB) $(INSTALL_LIB)/

clean:
	rm -rf $(OBJ_DIR)
	$(MAKE) -C test clean

.PHONY: all install clean

-include $(OBJECTS:.o=.d)
