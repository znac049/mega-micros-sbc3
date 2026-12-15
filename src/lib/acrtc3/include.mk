# acrtc3: drawing on the ACRTC-3's screen (acrtc3.h)
LIBOBJECTS=acrtc3_core.o \
			acrtc3_draw.o \
			acrtc3_frame.o \
			acrtc3_pixels.o \
			acrtc3_text.o

DIR := $(shell dirname $(lastword $(MAKEFILE_LIST)))
OBJECTS := $(OBJECTS) $(LIBOBJECTS)
