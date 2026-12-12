# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
# src/tlscrypto.c's tlsc_aead and tlsc_pbkdf2 against RFC 8439 and Python's
# hashlib, here and as 68030 code under qemu-m68k: make test
CROSS ?= m68k-linux-gnu-
BSSL  := ../../third_party/bearssl
B     := build
SRC   := test_tlscrypto.c ../../src/tlscrypto.c $(wildcard $(BSSL)/src/*/*.c)
CF    := -O2 -Wall -I../../src -I$(BSSL)/inc -I$(BSSL)/src

$(B)/test_host: test_tlscrypto.c ../../src/tlscrypto.c ../../src/tlscrypto.h | $(B)
	cc $(CF) -o $@ $(SRC)
$(B)/test_030: test_tlscrypto.c ../../src/tlscrypto.c ../../src/tlscrypto.h | $(B)
	$(CROSS)gcc -m68030 $(CF) -static -o $@ $(SRC)
$(B):
	mkdir -p $@
test: $(B)/test_host $(B)/test_030
	./$(B)/test_host
	qemu-m68k ./$(B)/test_030
clean:
	rm -rf $(B)
.PHONY: test clean
