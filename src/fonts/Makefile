# Bitmap fonts for the ACRTC-3, made from IBM Plex Mono by fontconv.py.
#
# The .c files are kept in the repository, so nothing here is needed for a
# normal build. To remake them (after changing fontconv.py's options, say):
#
#     make PLEX=/path/to/plex-mono/ttf          remake the fonts
#     make PLEX=/path/to/plex-mono/ttf previews and a PNG preview of each
#
# The TTFs are in IBM's repository (packages/plex-mono/fonts/complete/ttf)
# or its releases: https://github.com/IBM/plex. fontconv.py needs
# freetype-py and Pillow (pip install freetype-py pillow).
#
# They're called MegaMono, not Plex: "Plex" is a Reserved Font Name under
# the SIL Open Font License, which a converted font may not use.

PLEX ?= $(error set PLEX to the folder holding IBMPlexMono-*.ttf)

RANGE   = --first 0x20 --last 0xFF
CONV    = python3 fontconv.py $(RANGE) --notice notice.txt --fix megamono.fix

FONTS   = megamono_8x16 megamono_8x19

all: $(addsuffix .c,$(FONTS))

previews: $(addsuffix .png,$(FONTS))

megamono_8x16.c megamono_8x16.png: fontconv.py notice.txt megamono.fix
	$(CONV) $(PLEX)/IBMPlexMono-Regular.ttf --cell 8x16 --render auto \
		--name megamono_8x16 --preview megamono_8x16.png

megamono_8x19.c megamono_8x19.png: fontconv.py notice.txt megamono.fix
	$(CONV) $(PLEX)/IBMPlexMono-Regular.ttf --cell 8x19 --render auto \
		--name megamono_8x19 --preview megamono_8x19.png

clean:
	rm -f *.png

.PHONY: all previews clean
