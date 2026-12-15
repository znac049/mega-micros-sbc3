ifndef MEGA_MICROS_DIR
$(error MEGA_MICROS_DIR is not set)
endif

INSTALL_DIR=$(MEGA_MICROS_DIR)/built
INCDIR=$(MEGA_MICROS_DIR)/src/lib/include

CPU?=68030
EXTRA_CFLAGS?=-g -O2
EXTRA_CXXFLAGS?=-g -O2
DEFINES:=$(DEFINES)
FLAGS=-ffreestanding -ffunction-sections -fdata-sections				\
			-nostartfiles -Wall -Wpedantic -Werror      				\
			-mcpu=$(CPU) -march=$(CPU) -mtune=$(CPU) -msoft-float		\
			-nostdinc													\
			-I$(INCDIR)													\
			$(DEFINES)
CFLAGS=-std=c11 $(FLAGS)
CXXFLAGS=-std=c++20 -fno-exceptions -fno-rtti $(FLAGS)
ASFLAGS=
VASMFLAGS=-Felf -m$(CPU) -quiet $(DEFINES)
ARFLAGS=

GCC_68K_PFX=m68k-linux-gnu
CC=$(GCC_68K_PFX)-gcc
CXX=$(GCC_68K_PFX)-g++
AS=$(GCC_68K_PFX)-as
LD=$(GCC_68K_PFX)-ld
NM=$(GCC_68K_PFX)-nm
AR=$(GCC_68K_PFX)-ar
RANLIB=$(GCC_68K_PFX)-ranlib
VASM=vasmm68k_mot
RM_F=rm -f
RM_RF=$(RM_F) -r
MKDIR_P=mkdir -p
CP_R=cp -rp		# -p: keep timestamps, so installing headers doesn't force rebuilds

ifeq ($(BAREMETAL),true)
INSTALL_LIB=$(INSTALL_DIR)/lib/bare
SCRIPT_DIR=../link_scripts/bare
INSTALL_INC=$(INSTALL_DIR)/include
OBJ_DIR=bare/
DEFINES += -DBAREMETAL
CRT0_OBJECTS=rom_crt0.o
else
INSTALL_LIB=$(INSTALL_DIR)/lib/bios
SCRIPT_DIR=../link_scripts/bios
INSTALL_INC=$(INSTALL_DIR)/include
OBJ_DIR=bios/
DEFINES += -DUSEBIOS
CRT0_OBJECTS=crt0.o
endif

TARGET_LIB=libmega.a
USERLIB=$(OBJ_DIR)libmega.a

# Avoid plain "make" building only the first target encountered, causing confusion
decoy: all
	@echo Please use \"make all\" to build all the libraries.

VPATH = machine acrtc3 ctype dirent err extras fcntl fnmatch libgen math setjmp signal softfp stdio stdlib string strings sys time unistd cxx vbcc crt0

include acrtc3/include.mk
include ctype/include.mk
include dirent/include.mk
include err/include.mk
include fcntl/include.mk
include fnmatch/include.mk
include libgen/include.mk
include math/include.mk
include softfp/include.mk
include machine/include.mk
include extras/include.mk
include setjmp/include.mk
include signal/include.mk
include stdio/include.mk
include stdlib/include.mk
include string/include.mk
include strings/include.mk
include sys/include.mk
include time/include.mk
include unistd/include.mk
include cxx/include.mk
include vbcc/include.mk
include crt0/include.mk

#$(info VPATH is $(VPATH))

ALL_OBJS += $(addprefix $(OBJ_DIR),$(OBJECTS))
CRT0_OBJS = $(addprefix $(OBJ_DIR),$(CRT0_OBJECTS))
MANPAGES = $(addsuffix .md,$(basename $(OBJECTS)))

# -MMD -MP: write a .d file of the headers each object uses, so changing a
# header rebuilds whatever includes it
DEPFLAGS=-MMD -MP

$(OBJ_DIR)%.o : %.c
	$(CC) -c $(CFLAGS) $(DEPFLAGS) $(EXTRA_CFLAGS) -o $@ $<

$(OBJ_DIR)%.o : %.cpp
	$(CXX) -c $(CXXFLAGS) $(DEPFLAGS) $(EXTRA_CXXFLAGS) -o $@ $<

$(OBJ_DIR)%.o : %.S
	$(AS) $(ASFLAGS) -o $@ $<

$(OBJ_DIR)%.o : %.asm
	$(VASM) $(VASMFLAGS) -L $(basename $<).lst -o $@ $<

.PHONY: all bare bios build install actual_install clean actual_clean decoy manpages install_headers

all: bare bios

build: $(USERLIB) $(ALL_OBJS) $(CRT0_OBJS)
	@echo ZOB $(CRT0_OBJS)

bare:
	make build BAREMETAL=true

bios:
	make build BAREMETAL=false

$(USERLIB): $(ALL_OBJS)
	$(AR)	$(ARFLAGS) rs $@ $^
	$(RANLIB) $@

actual_install: build install_headers
	$(MKDIR_P) $(INSTALL_INC)
	$(MKDIR_P) $(INSTALL_LIB)
	$(MKDIR_P) $(INSTALL_DIR)/ld
	$(CP_R) $(USERLIB) $(INSTALL_LIB)
	$(CP_R) $(SCRIPT_DIR)/* $(INSTALL_LIB)
	$(CP_R) $(CRT0_OBJS) $(INSTALL_LIB)

# C++'s headers, which have no .h
CXX_HEADERS = new cassert cctype cerrno climits cstdarg cstddef cstdint cstdio \
              cstdlib cstring ctime limits string

install_headers:
	rm -f $(INSTALL_INC)/*.h $(INSTALL_INC)/sys/*.h $(addprefix $(INSTALL_INC)/,$(CXX_HEADERS))
	$(MKDIR_P) $(INSTALL_INC)/sys
	$(CP_R) $(INCDIR)/*.h $(INSTALL_INC)
	$(CP_R) $(addprefix $(INCDIR)/,$(CXX_HEADERS)) $(INSTALL_INC)
	$(CP_R) $(INCDIR)/sys/*.h $(INSTALL_INC)/sys
	$(CP_R) $(INCLUDES) $(INSTALL_INC)

install:
	make actual_install BAREMETAL=true
	make actual_install BAREMETAL=false

manpages:
	for f in $(MANPAGES); do \
		./makedoc.sh $$f ; \
	done

clean:
	make actual_clean BAREMETAL=true
	make actual_clean BAREMETAL=false

actual_clean:
	$(RM_F) $(ALL_OBJS) $(CRT0_OBJS) $(USERLIB) $(ALL_OBJS:.o=.d) $(CRT0_OBJS:.o=.d)

-include $(ALL_OBJS:.o=.d) $(CRT0_OBJS:.o=.d)
