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

# Builds the disk images: the programs in src/, installed onto the trees
# of the disks they go on, and for each disk an ext2 image and a
# compressed tar of its files. disks.mk lists the disks.
#
#   make            build everything, fill the trees and make the images
#                   and archives
#   make trees      build the programs and fill the trees, but make no images
#   make images     the same as make
#   make list       show each program and the disks it goes on
#   make clean      clean the programs, and remove the trees, images and
#                   archives
#
#   make images-only    make the images and archives from the trees as
#                       they are
#   make image-tools    make just one image (likewise)
#   make archives       make just the archives (likewise)
#   make archive-tools  make just one archive (likewise)
#
# The archives (archives/<disk>.tar.gz) are for downloading: much smaller
# than the images, and they fit a card of any size. Make an ext2
# filesystem with 2048-byte blocks (the only size Mega-DOS reads), mount
# it, and unpack the archive into the top of it:
#
#     mkfs.ext2 -b 2048 -L tools /dev/sdX1
#     mount /dev/sdX1 /mnt
#     tar -xzpf tools.tar.gz -C /mnt
#     umount /mnt
#
# The trees are emptied and refilled each time, so a program taken off a
# disk (or removed) doesn't linger on it. romdisk's tree is filled here,
# but its image is made by Mega-DOS's Makefile, as it goes in the ROM.

ifndef MEGA_MICROS_DIR
$(error ERROR: MEGA_MICROS_DIR not set)
endif

include disks.mk

PROGRAMS_DIR := src

IMAGES := $(addprefix $(DISK_IMAGES_DIR)/,$(addsuffix .img,$(IMAGE_DISKS)))
IMAGE_TARGETS := $(addprefix image-,$(IMAGE_DISKS))
ARCHIVE_TARGETS := $(addprefix archive-,$(IMAGE_DISKS))

all: images

images: trees
	$(MAKE) images-only

images-only: $(IMAGE_TARGETS) $(ARCHIVE_TARGETS)

archives: $(ARCHIVE_TARGETS)

# Strip one fixed file in a tree, if it's there: $(call strip_file,disk,file)
define strip_file
@if [ -f $(DISK_TREES_DIR)/$(1)/$(2) ]; then \
		echo "  stripping $(1)/$(2), keeping $(STRIP_KEEP_$(1))"; \
		$(DISK_STRIP) $(addprefix -K ,$(STRIP_KEEP_$(1))) $(DISK_TREES_DIR)/$(1)/$(2) || exit 1; \
	fi

endef

# Start each tree afresh: its fixed files, if any (stripping those listed
# in disks.mk), then the programs
trees:
	rm -rf $(DISK_TREES_DIR)
	@for disk in $(ALL_DISKS); do \
		mkdir -p $(DISK_TREES_DIR)/$$disk || exit 1; \
		if [ -d $(DISK_FILES_DIR)/$$disk ]; then \
			cp -rp $(DISK_FILES_DIR)/$$disk/. $(DISK_TREES_DIR)/$$disk/ || exit 1; \
		fi; \
	done
	$(foreach disk,$(ALL_DISKS),$(foreach f,$(STRIP_FILES_$(disk)),$(call strip_file,$(disk),$(f))))
	$(MAKE) -C $(PROGRAMS_DIR) install

# mkfs.ext2 -d copies a tree into a new filesystem, of exactly
# DISK_SIZE_<disk> MB.
$(IMAGE_TARGETS): image-%:
	@if [ -z "$(DISK_SIZE_$*)" ]; then \
		echo "No DISK_SIZE_$* in disks.mk"; exit 1; \
	fi
	mkdir -p $(DISK_IMAGES_DIR)
	rm -f $(DISK_IMAGES_DIR)/$*.img
	mkfs.ext2 -q -b $(DISK_BLOCK_SIZE) -m 1 -L $* -M //$* -t ext2 \
		-d $(DISK_TREES_DIR)/$* $(DISK_IMAGES_DIR)/$*.img $(DISK_SIZE_$*)M
	@echo "  $*.img: $(DISK_SIZE_$*) MB, $$(du -sk $(DISK_TREES_DIR)/$* | cut -f1) KB used"

# A disk's files, as they go on the disk (from its top), owned by root and
# in name order, so the same tree gives the same archive (gzip -n leaves out
# the archive's own name and time)
$(ARCHIVE_TARGETS): archive-%:
	@if [ ! -d $(DISK_TREES_DIR)/$* ]; then \
		echo "No tree for $* yet: make trees first"; exit 1; \
	fi
	mkdir -p $(DISK_ARCHIVES_DIR)
	rm -f $(DISK_ARCHIVES_DIR)/$*.tar.gz
	tar --sort=name --owner=0 --group=0 --numeric-owner \
		-I 'gzip -9 -n' -cf $(DISK_ARCHIVES_DIR)/$*.tar.gz -C $(DISK_TREES_DIR)/$* .
	@echo "  $*.tar.gz: $$(du -k $(DISK_ARCHIVES_DIR)/$*.tar.gz | cut -f1) KB, $$(du -sk $(DISK_TREES_DIR)/$* | cut -f1) KB unpacked"

list:
	@$(MAKE) -s --no-print-directory -C $(PROGRAMS_DIR) list

clean:
	$(MAKE) -C $(PROGRAMS_DIR) clean
	rm -rf $(DISK_TREES_DIR) $(DISK_IMAGES_DIR) $(DISK_ARCHIVES_DIR)

.PHONY: all images images-only archives trees list clean $(IMAGE_TARGETS) $(ARCHIVE_TARGETS)
