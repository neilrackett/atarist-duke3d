#!/bin/bash
# Copyright (C) 2026 Neil Rackett
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Check the assembler of the Atari's own view, Engine/src/viewc2p_030.S and
# wall_030.S's sloped floors, against C on a TT in Hatari, headless, and
# time it: prints the test's lines, the last "... 0 wrong" passing.
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
RUN=$ROOT/tmp/runs/view030
TOS=${TOS:-$ROOT/tmp/tos/etos512uk.img}
HATARI=${HATARI:-/Applications/Hatari.app/Contents/MacOS/hatari}
export SDL_VIDEODRIVER=${SDL_VIDEODRIVER:-dummy}
export SDL_AUDIODRIVER=${SDL_AUDIODRIVER:-dummy}
rm -rf "$RUN"
mkdir -p "$RUN/hd"
cd "$ROOT" || exit 1
STCMD_NO_TTY=1 stcmd m68k-atari-mint-gcc -m68030 -msoft-float -O2 \
  -o tmp/runs/view030/hd/VIEWTEST.TOS tools/test/view030_test.c \
  Engine/src/viewc2p_030.S Engine/src/wall_030.S || exit 1
STCMD_NO_TTY=1 stcmd m68k-atari-mint-flags --mfastram --mfastload \
  --mfastalloc tmp/runs/view030/hd/VIEWTEST.TOS > /dev/null
"$HATARI" --tos "$TOS" --machine tt --mmu off --memsize 4 --ttram 16 \
  --addr24 off --cpu-exact on --compatible on --fast-forward on \
  --confirm-quit false --fast-boot on --sound off --statusbar off \
  "$RUN/hd/VIEWTEST.TOS" > "$RUN/hatari.log" 2>&1 &
HPID=$!
for i in $(seq 1 120); do
  grep -q "checked" "$RUN/hd/VIEWTEST.LOG" 2>/dev/null && break
  sleep 1
done
kill $HPID 2>/dev/null
cat "$RUN/hd/VIEWTEST.LOG" 2>/dev/null || echo "no VIEWTEST.LOG"
