# vbcc for the disk images: Volker Barthelmann's C compiler, built to run on
# the board and generate 68k code (vbccm68k).
#
# This replaces vbcc's own Makefile (kept as Makefile.unix), which builds for
# the host. src/diskimages/stdenv.mk supplies the cross compiler, flags and
# library, and builds into obj/ like the other programs.
#
# Only the compiler itself is built. vc, the frontend that runs the
# compiler, assembler and linker in turn, can't work here: the monitor runs
# one program at a time. So compile with vbccm68k, then assemble with vasm
# and link with vlink.

ifndef MEGA_MICROS_DIR
$(error ERROR: MEGA_MICROS_DIR not set)
endif

DISKS = tools

PROGRAM_BASENAME = vbccm68k

VBCC_TARGET = m68k

# fobjects in make.rules: the compiler with its optimiser, and ucpp, its
# preprocessor
CSOURCES = main.c vars.c declaration.c parse_expr.c type_expr.c ic.c \
           machines/$(VBCC_TARGET)/machine.c statements.c supp.c mega/dt.c \
           opt.c av.c rd.c regs.c flow.c cse.c cp.c loop.c alias.c \
           ucpp/assert.c ucpp/cpp.c ucpp/hash.c ucpp/lexer.c ucpp/macro.c \
           ucpp/mem.c ucpp/eval.c
ASMSOURCES =
CINCLUDES =

-include $(MEGA_MICROS_DIR)/src/diskimages/stdenv.mk

# vbcc is third-party C99 code: build it without -Werror/-pedantic/-Wextra,
# and as plain C99, as it uses "asm" as a name (a keyword in gnu99).
# compat/ comes first, so its stddef.h wraps the library's (see there), and
# vbcc's machine.h and dt.h must be found before the library's machine.h.
CFLAGS := -Icompat -Imachines/$(VBCC_TARGET) -Imega $(filter-out -std=c11 -Werror -pedantic -Wextra,$(CFLAGS)) -std=c99 \
          -Wno-parentheses -Wno-missing-braces -Wno-maybe-uninitialized \
          -Wno-unused-but-set-variable -Wno-unused-variable

# mega/dt.h and dt.c describe how the board's C types hold vbcc's target
# types. vbcc's build makes them with dtgen, which asks questions; these
# are its answers for the board (see mega/README.md).
EXTRA_CFLAGS += -I. -Idatatypes -DNO_UCPP_ERROR_FUNCTIONS

# Objects for the subfolders go in matching folders under obj/
OBJ_SUBDIRS = $(OBJ_DIR)/machines/$(VBCC_TARGET) $(OBJ_DIR)/mega $(OBJ_DIR)/ucpp

$(OBJECTS): | $(OBJ_SUBDIRS)

$(OBJ_SUBDIRS):
	$(MKDIR) $@
