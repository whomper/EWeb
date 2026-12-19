# the same program with a flat Makefile at the root, as every app but EChat has (mkfirebee.py without --chdir)
CC    := m68k-linux-gnu-gcc
GCCINC := $(shell $(CC) -print-file-name=include)
CF    := -m68000 -Os -ffreestanding -fno-builtin -fno-pic -fno-pie -nostdinc -isystem $(GCCINC) \
         -Icommon/atari/include -Icommon/atari -Icommon/src
LD    := -m68000 -nostdlib -static -no-pie -Wl,--emit-relocs -Wl,-T,common/atari/link.ld -Wl,--build-id=none \
         -Wl,-z,noexecstack -Wl,--no-warn-rwx-segments
build/t.elf: build/crt0.o build/cpucheck.o build/prog.o
	$(CC) $(LD) -Wl,-Map,$@.map -o $@ $^ -lgcc
build/crt0.o: common/atari/crt0.S
	@mkdir -p build
	$(CC) -m68000 -DSTACK_SIZE=16384 -c -o $@ $<
build/cpucheck.o: common/atari/cpucheck.c
	$(CC) $(CF) -c -o $@ $<
build/prog.o: prog.c
	$(CC) $(CF) -c -o $@ $<
