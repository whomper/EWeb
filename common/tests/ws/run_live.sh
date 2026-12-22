#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# run_live.sh STANDIN TEST: start the Discord stand-in on a free port, run TEST against it, stop it
set -e
out=$(mktemp)
python3 -I "$1" --port 0 --log /dev/null >"$out" 2>&1 &
pid=$!
trap 'kill $pid 2>/dev/null; rm -f "$out"' EXIT
i=0
while ! grep -q "discord-standin http" "$out" 2>/dev/null; do
	i=$((i + 1)); [ $i -gt 100 ] && { echo "the stand-in did not start"; cat "$out"; exit 1; }
	sleep 0.1
done
"$2" "$(sed -n 's/.*http //p' "$out" | head -1)"
