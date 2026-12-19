# a program whose Makefile sits in a folder of its own, paths relative to it (as EChat's atari/): the
# 68000 build that mkfirebee.py --chdir sub is run on
CC    := m68k-linux-gnu-gcc
GCCINC := $(shell $(CC) -print-file-name=include)
COMMON ?= ../common
O     := ../build/sub
CF    := -m68000 -Os -ffreestanding -fno-builtin -fno-pic -fno-pie -nostdinc -isystem $(GCCINC) \
         -I$(COMMON)/atari/include -I$(COMMON)/atari -I$(COMMON)/src
LD    := -m68000 -nostdlib -static -no-pie -Wl,--emit-relocs -Wl,-T,$(COMMON)/atari/link.ld -Wl,--build-id=none \
         -Wl,-z,noexecstack -Wl,--no-warn-rwx-segments
$(O)/t.elf: $(O)/crt0.o $(O)/cpucheck.o $(O)/prog.o $(O)/ll64.o
	$(CC) $(LD) -Wl,-Map,$@.map -o $@ $^ -lgcc
$(O)/crt0.o: $(COMMON)/atari/crt0.S
	@mkdir -p $(O)
	$(CC) -m68000 -DSTACK_SIZE=16384 -c -o $@ $<
$(O)/cpucheck.o: $(COMMON)/atari/cpucheck.c
	$(CC) $(CF) -c -o $@ $<
$(O)/prog.o: prog.c
	$(CC) $(CF) -c -o $@ $<
$(O)/ll64.o: $(COMMON)/atari/ll64.c
	$(CC) $(CF) -c -o $@ $<
