ifndef MEGA_MICROS_DIR
$(error ERROR: MEGA_MICROS_DIR not set)
endif

# Native BCPL: BCPL compiled to 68030 machine code, for Mega-DOS. See
# README.md. This makes, for the tools disk:
#
#   /lib/libbcpl.a     the run-time library: BLIB and DLIB, and the C and
#                      assembler they run on
#   /bin/bcpl2sial     the BCPL compiler's front end, making Sial
#   /bin/sial-68k      the translator from Sial to 68030 assembler
#   /bin/nbc           a script to compile, assemble and link a program
#
# The two programs are themselves native BCPL. They, BLIB and DLIB are
# built from the assembler that sial-68k made from their BCPL sources
# (*.asm, made by regen.sh), as a C compiler's own run time is built
# with a C compiler. ../Makefile runs this one.

DISKS = tools
PROGRAM_BASENAME = bcpl2sial

# The default program (bcpl2sial) is made from just its own assembler;
# what it shares with every native program is in libbcpl.a
CSOURCES   =
ASMSOURCES = bcpl2sial.asm
CINCLUDES  = bcpl.h

-include $(MEGA_MICROS_DIR)/src/diskimages/stdenv.mk

# The run time: clib.c is natbcpl's C library, which does sys(); mlib68k
# starts the program and does sys() and changeco; the maths functions
# are the Cintcode system's (../libm, from musl)
RT_OBJECTS   = $(addprefix $(OBJ_DIR)/, clib.o support.o mlib68k.o blib.o dlib.o)
LIBM_OBJECTS = $(patsubst ../libm/%.c,$(OBJ_DIR)/libm/%.o,$(wildcard ../libm/*.c))
LIBBCPL      = $(OBJ_DIR)/libbcpl.a
AR           = $(GCC_68K_PFX)-ar

# Third-party code (the C is natbcpl's): build it without
# -Werror/-pedantic/-Wextra. BCPL pointers are machine addresses / 4,
# so the C deliberately goes through address 0 + n
CFLAGS := $(filter-out -std=c11 -Werror -pedantic -Wextra,$(CFLAGS)) -std=gnu99
EXTRA_CFLAGS += -DforMegaDOS -I.. -fcommon -fno-delete-null-pointer-checks \
                -Wno-unused -Wno-format -Wno-parentheses -Wno-pointer-sign \
                -Wno-unused-but-set-variable -Wno-sign-compare \
                -Wno-strict-aliasing -Wno-implicit-fallthrough \
                -Wno-misleading-indentation -Wno-return-type \
                -Wno-implicit-function-declaration -Wno-int-conversion \
                -Wno-incompatible-pointer-types -Wno-main

EXTRA_LIBS = $(LIBBCPL)

all: $(OBJ_DIR)/sial-68k $(LIBBCPL)

$(ELF): $(LIBBCPL)

$(OBJ_DIR)/sial-68k: $(OBJ_DIR)/sial-68k.o $(LIBBCPL) $(SYSLIBDIR)/libmega.a
	$(LD) $(LDFLAGS) $(GCC_LIBS) $(OBJ_DIR)/sial-68k.o $(LIBS) -o $@
	$(SIZE) $@

$(OBJ_DIR)/sial-68k.o: | $(OBJ_DIR)

$(LIBBCPL): $(RT_OBJECTS) $(LIBM_OBJECTS)
	$(RM) $@
	$(AR) rcs $@ $^

$(RT_OBJECTS): Makefile | $(OBJ_DIR)

# The assembler sial-68k makes is big, so no listings
$(OBJ_DIR)/%.o : %.asm
	$(VASM) $(VASMFLAGS) $(EXTRA_VASMFLAGS) -o $@ $<

# The maths functions want musl's own headers ahead of libmega's
$(OBJ_DIR)/libm/%.o: ../libm/%.c | $(OBJ_DIR)/libm
	$(CC) -c -I../libm/include -I../libm $(CFLAGS) $(DEPFLAGS) $(EXTRA_CFLAGS) -o $@ $<

$(OBJ_DIR)/libm:
	$(MKDIR) $@

# Besides bcpl2sial (which stdenv.mk installs): sial-68k and nbc in /bin,
# and libbcpl.a in /lib
install: install-native

install-native: all
	@for disk in $(DISKS); do \
		tree=$(DISK_TREES_DIR)/$$disk; \
		echo "  sial-68k, nbc -> $$disk/bin, libbcpl.a -> $$disk/lib"; \
		$(MKDIR) $$tree/bin $$tree/lib && \
		$(CP) $(OBJ_DIR)/sial-68k $$tree/bin/sial-68k && \
		$(STRIP) $(STRIP_FLAGS) $$tree/bin/sial-68k && \
		$(CP) nbc $$tree/bin/nbc && \
		$(STRIP) -g -o $$tree/lib/libbcpl.a $(LIBBCPL) || exit 1; \
	done

.PHONY: install-native

-include $(LIBM_OBJECTS:.o=.d)
