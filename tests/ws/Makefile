# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
# src/ws.c, the family's WebSocket client:
#   make test   against a scripted network (RFC 6455's samples, framing, errors, the close handshake), under ASan
#   make live   against tests/standin/discord_standin.py (STANDIN=path), real sockets on 127.0.0.1;
#               skipped when the stand-in or python3 is not there
CFLAGS := -O1 -Wall -Wextra -Wno-unused-parameter -I../connslice/stub -I../../src -I.
B      := build
SRC    := ../../src/ws.c ../../src/conn.c ../../src/tls_none.c ../../src/util.c
STANDIN ?= ../../../tests/standin/discord_standin.py

$(B)/test_ws: test_ws.c $(SRC) ../../src/ws.h
	@mkdir -p $(B)
	cc $(CFLAGS) -fsanitize=address,undefined -o $@ test_ws.c $(SRC)
test: $(B)/test_ws
	./$(B)/test_ws

$(B)/test_ws_live: test_ws_live.c $(SRC) ../../src/ws.h
	@mkdir -p $(B)
	cc $(CFLAGS) -fsanitize=address,undefined -o $@ test_ws_live.c $(SRC)
live: $(B)/test_ws_live
	@if [ -f "$(STANDIN)" ] && command -v python3 >/dev/null; then sh ./run_live.sh "$(STANDIN)" ./$(B)/test_ws_live; \
	else echo "live: no stand-in ($(STANDIN)) or no python3: skipped"; fi
clean:
	rm -rf $(B)
.PHONY: test live clean
