#!/bin/bash
# Copyright (C) 2026 Neil Rackett
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Profile a timedemo with the Duke3D Accelerator in EmuMD's Hatari, as
# tools/hatari_profile.sh does without it: the profiler runs from the
# timedemo's first frame to its last, with the program's symbols.
#
#   tools/emumd_profile.sh NAME "ARGS" [SECONDS]
#
# ARGS as for emumd_bench.sh (+hold is added). The run is tmp/emu/NAME
# (its sd/ must hold the GRP already), and the profile goes to its
# profile.txt; tools/profsum.py summarises it (HZ=16000000 for a Mega
# STE, 8000000 for an ST).
#
# Environment:
#   SYM       the unstripped program (default build-st/DUKE3D.SYM)
#   MACHINE   megaste (default), ste, st, tt, falcon
#   TOS       the TOS image (default tmp/tos/etos512uk.img)

set -u
NAME=$1
ARGS="$2 +hold"
TIMEOUT=${3:-1800}
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SYM=${SYM:-$ROOT/build-st/DUKE3D.SYM}
MACHINE=${MACHINE:-megaste}
TOS=${TOS:-$ROOT/tmp/tos/etos512uk.img}
FW=$ROOT/sidecart/build/duke3d-accelerator.mdfw
RUN=$ROOT/tmp/emu/$NAME
export SDL_VIDEODRIVER=${SDL_VIDEODRIVER:-dummy}

rm -rf "$RUN/hd" "$RUN/hatari.log" "$RUN/run.out" "$RUN/profile.txt"
mkdir -p "$RUN/hd" "$RUN/sd/duke3d"
cp "$SYM" "$RUN/hd/DUKE3D.TOS"
for f in "$ROOT"/dist/DUKE3D.GRP "$ROOT"/dist/DEMO*.DMO; do
  [ -f "$f" ] && ln -f "$f" "$RUN/hd/" 2>/dev/null || cp "$f" "$RUN/hd/"
done
printf '%s\n' "$ARGS" > "$RUN/hd/DUKEARGS.TXT"

case $MACHINE in
  tt)     MACHOPTS="--machine tt --memsize 4 --ttram 16 --addr24 off --monitor vga" ;;
  falcon) MACHOPTS="--machine falcon --fpu none --memsize 14 --ttram 0 --monitor vga" ;;
  st|ste|megaste) MACHOPTS="--machine $MACHINE --memsize 4" ;;
  *) echo "$0: unknown MACHINE $MACHINE" >&2; exit 2 ;;
esac

FIFO=$RUN/fifo
rm -f "$FIFO"
cd "$ROOT/sidecart"
emu/emumd/tools/mdfw run "$FW" --sd "$RUN/sd" --harddrive "$RUN/hd" \
  --tos "$TOS" --headless --frames 2000000 --timeout "$TIMEOUT" \
  --log "$RUN/hatari.log" -V -- --conout 2 $MACHOPTS --cmd-fifo "$FIFO" \
  --auto "C:\\DUKE3D.TOS" > "$RUN/run.out" 2>&1 &
MPID=$!

wait_log() {
  local start=$(date +%s)
  until grep -q "$1" "$RUN/hatari.log" 2>/dev/null; do
    kill -0 $MPID 2>/dev/null || return 1
    [ $(( $(date +%s) - start )) -ge "$TIMEOUT" ] && return 1
    sleep 0.5
  done
}

# A one-shot breakpoint on stdl_bench_finish runs the save: entering
# the debugger that way finishes the profile.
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
pkill -f -- "--md-sd $RUN/sd" 2>/dev/null
wait $MPID 2>/dev/null
grep "^timedemo" "$RUN/hd/BENCH.LOG" 2>/dev/null
ls -la "$RUN/profile.txt" 2>/dev/null
exit 0
