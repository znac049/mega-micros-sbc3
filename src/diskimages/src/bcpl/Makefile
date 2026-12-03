ifndef MEGA_MICROS_DIR
$(error ERROR: MEGA_MICROS_DIR not set)
endif

# BCPL: Martin Richards' BCPL Cintcode system (cintsys), with the BCPL
# compiler, for Mega-DOS. The C here is the Cintcode interpreter and its
# run-time; the BCPL system itself (compiled Cintcode, headers, sources)
# is in cintcode/ and goes on the disk as bcpl/. See README.md.

DISKS = tools
PROGRAM_BASENAME = cintsys

CSOURCES = cintsys.c cinterp.c fasterp.c kblib.c nrastlib.c megados.c \
           $(wildcard libm/*.c)
CINCLUDES = cintsys.h INT.h

-include $(MEGA_MICROS_DIR)/src/diskimages/stdenv.mk

# Third-party code: build it without -Werror/-pedantic/-Wextra
CFLAGS := $(filter-out -std=c11 -Werror -pedantic -Wextra,$(CFLAGS)) -std=gnu99
EXTRA_CFLAGS += -DforMegaDOS -fcommon -Wno-unused -Wno-format -Wno-parentheses \
                -Wno-pointer-sign -Wno-unused-but-set-variable -Wno-sign-compare \
                -Wno-strict-aliasing -Wno-implicit-fallthrough -Wno-misleading-indentation

# The maths functions (from musl) want musl's own headers ahead of libmega's
$(OBJ_DIR)/libm/%.o: CFLAGS := -Ilibm/include -Ilibm $(CFLAGS)
$(filter $(OBJ_DIR)/libm/%,$(OBJECTS)): | $(OBJ_DIR)/libm
$(OBJ_DIR)/libm:
	$(MKDIR) $@

# The BCPL system goes on each disk as bcpl/: cin (compiled Cintcode),
# g (headers), s (scripts), and the sources of the system and commands
BCPL_TREE = cintcode

install: install-bcpl

install-bcpl:
	@for disk in $(DISKS); do \
		dest=$(DISK_TREES_DIR)/$$disk/bcpl; \
		echo "  BCPL system -> $$disk/bcpl"; \
		$(MKDIR) $$dest && \
		cp -rp $(BCPL_TREE)/. $$dest/ || exit 1; \
	done

.PHONY: install-bcpl

# Native BCPL (BCPL compiled to machine code): its run-time library and
# compiler, in native/
all: native

native:
	$(MAKE) -C native

install: install-native

install-native:
	$(MAKE) -C native install

clean: clean-native

clean-native:
	$(MAKE) -C native clean

.PHONY: native install-native clean-native
