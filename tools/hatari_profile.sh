#!/bin/bash
# Copyright (C) 2026 Neil Rackett
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Profile a timedemo in Hatari: the profiler runs from the timedemo's
# first frame to its last, with the program's symbols.
#
#   tools/hatari_profile.sh NAME "ARGS" [SECONDS]
#
# ARGS as for hatari_bench.sh (+hold is added). The unstripped program
# (build-atari/DUKE3D.SYM, or SYM=) runs, and the profile goes to
# tmp/runs/NAME/profile.txt; tools/profsum.py summarises it.

set -u
NAME=$1
ARGS="$2 +hold"
TIMEOUT=${3:-1800}
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SYM=${SYM:-$ROOT/build-atari/DUKE3D.SYM}
TOS=${TOS:-$ROOT/tmp/tos/etos512uk.img}
HATARI=${HATARI:-/Applications/Hatari.app/Contents/MacOS/hatari}
# No window (STDL's skill): nothing on the desktop, and no key typed there
# reaches the run. SDL_VIDEODRIVER=cocoa shows one.
export SDL_VIDEODRIVER=${SDL_VIDEODRIVER:-dummy}
RUN=$ROOT/tmp/runs/$NAME

rm -rf "$RUN"
mkdir -p "$RUN/hd"
cp "$SYM" "$RUN/hd/DUKE3D.TOS"
for f in "$ROOT"/dist/DUKE3D.GRP "$ROOT"/dist/DEMO*.DMO; do
  ln -f "$f" "$RUN/hd/" 2>/dev/null || cp "$f" "$RUN/hd/"
done
printf '%s\n' "$ARGS" > "$RUN/hd/DUKEARGS.TXT"

FIFO=$RUN/fifo
"$HATARI" --tos "$TOS" --machine tt --mmu off --memsize 4 --ttram 16 --addr24 off \
  --cpu-exact on --compatible on --fast-forward on --confirm-quit false \
  --fast-boot on --sound off --statusbar off --conout 2 --cmd-fifo "$FIFO" \
  "$RUN/hd/DUKE3D.TOS" > "$RUN/hatari.log" 2> "$RUN/hatari.err" &
HPID=$!

wait_log() {
  local start=$(date +%s)
  until grep -q "$1" "$RUN/hatari.log" 2>/dev/null; do
    kill -0 $HPID 2>/dev/null || return 1
    [ $(( $(date +%s) - start )) -ge "$TIMEOUT" ] && return 1
    sleep 0.5
  done
}

# A one-shot breakpoint on stdl_bench_finish runs the save: entering
# the debugger that way finishes the profile, so the per-instruction
# data is saved along with the callers.
printf 'profile save %s\n' "$RUN/profile.txt" > "$RUN/save.cmd"
if wait_log "timedemo start"; then
  echo "hatari-debug symbols prg" > "$FIFO"
  echo "hatari-debug profile on" > "$FIFO"
  echo "hatari-debug b pc = _stdl_bench_finish :once :quiet :file $RUN/save.cmd" > "$FIFO"
  if wait_log "timedemo end"; then
    sleep 10
  else
    echo "$0: no end" >&2
  fi
else
  echo "$0: no start" >&2
fi
kill $HPID 2>/dev/null; sleep 2; kill -9 $HPID 2>/dev/null
grep "^timedemo" "$RUN/hd/BENCH.LOG" 2>/dev/null
