# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
# The caller for tests/hatari/backtrip.py and EPlay's and EVideo's stand-ins for
# tests/hatari/gui_test.py's playtos group, on common's runtime (as
# common/tests/appdir's launcher): make B=DIR
CROSS   ?= m68k-linux-gnu-
CC      := $(CROSS)gcc
GCCINC  := $(shell $(CC) -print-file-name=include 2>/dev/null)
A       := ../../../common/atari
CFLAGS  := -m68000 -Os -fomit-frame-pointer -ffreestanding -fno-builtin -fno-pic -fno-pie \
           -fno-tree-loop-distribute-patterns -fno-store-merging -fdisable-tree-bswap -fno-asynchronous-unwind-tables \
           -Wall -nostdinc -isystem $(GCCINC) -I$(A)/include -I$(A)
LDFLAGS := -m68000 -nostdlib -static -no-pie -Wl,--emit-relocs -Wl,-T,$(A)/link.ld \
           -Wl,--build-id=none -Wl,-z,noexecstack -Wl,--no-warn-rwx-segments
B       := build

all: $(B)/CALLER.PRG $(B)/EPLAY.PRG $(B)/EVIDEO.PRG
$(B)/CALLER.PRG: $(B)/CALLER.elf ../../../common/tools/elf2tos.py
	python3 ../../../common/tools/elf2tos.py $< $@
$(B)/CALLER.elf: $(B)/crt0.o $(B)/caller.o $(B)/gem.o $(B)/tos.o $(B)/libc.o $(B)/nf.o
	$(CC) $(LDFLAGS) -o $@ $^ -lgcc
$(B)/EPLAY.PRG: $(B)/EPLAY.elf ../../../common/tools/elf2tos.py
	python3 ../../../common/tools/elf2tos.py $< $@
$(B)/EPLAY.elf: $(B)/crt0.o $(B)/eplay.o $(B)/gem.o $(B)/tos.o $(B)/libc.o $(B)/nf.o
	$(CC) $(LDFLAGS) -o $@ $^ -lgcc
$(B)/EVIDEO.PRG: $(B)/EVIDEO.elf ../../../common/tools/elf2tos.py
	python3 ../../../common/tools/elf2tos.py $< $@
$(B)/EVIDEO.elf: $(B)/crt0.o $(B)/evideo.o $(B)/gem.o $(B)/tos.o $(B)/libc.o $(B)/nf.o
	$(CC) $(LDFLAGS) -o $@ $^ -lgcc
$(B)/%.o: %.c | $(B)
	$(CC) $(CFLAGS) -c -o $@ $<
$(B)/%.o: $(A)/%.c | $(B)
	$(CC) $(CFLAGS) -c -o $@ $<
$(B)/crt0.o: $(A)/crt0.S | $(B)
	$(CC) -m68000 -DSTACK_SIZE=4096 -c -o $@ $<
$(B)/nf.o: $(A)/nf.S | $(B)
	$(CC) -m68000 -c -o $@ $<
$(B):
	mkdir -p $@
