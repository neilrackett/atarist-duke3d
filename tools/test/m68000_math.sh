#!/bin/bash
# Copyright (C) 2026 Neil Rackett
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Check Engine/src/m68000_math.S and fixedPoint_math.h's mulscale and
# dmulscale against libgcc on a 68000 (an ST in Hatari, headless): prints
# the test's last line, "... 0 wrong" passing.
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
RUN=$ROOT/tmp/runs/m68000_math
TOS=${TOS:-$ROOT/tmp/tos/etos512uk.img}
HATARI=${HATARI:-/Applications/Hatari.app/Contents/MacOS/hatari}
export SDL_VIDEODRIVER=${SDL_VIDEODRIVER:-dummy}
rm -rf "$RUN"
mkdir -p "$RUN/hd"
STCMD_NO_TTY=1 stcmd m68k-atari-mint-gcc -m68000 -O2 \
  -DUNIX -IEngine/src \
  -o tmp/runs/m68000_math/hd/MATHTEST.TOS tools/test/m68000_math_test.c \
  Engine/src/m68000_math.S || exit 1
"$HATARI" --tos "$TOS" --machine st --memsize 1 --fast-forward on \
  --confirm-quit false --fast-boot on --sound off --statusbar off \
  "$RUN/hd/MATHTEST.TOS" > "$RUN/hatari.log" 2>&1 &
HPID=$!
for i in $(seq 1 300); do
  grep -q "checked" "$RUN/hd/MATHTEST.LOG" 2>/dev/null && break
  sleep 1
done
kill $HPID 2>/dev/null
cat "$RUN/hd/MATHTEST.LOG" 2>/dev/null || echo "no MATHTEST.LOG"
