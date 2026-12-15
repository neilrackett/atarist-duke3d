#!/bin/bash
# Copyright (C) 2026 Neil Rackett
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Run the Atari build headless in Hatari with a command line, and wait for
# it to end (a timedemo writes its line to BENCH.LOG and quits).
#
#   tools/hatari_bench.sh NAME "ARGS" [SECONDS]
#
#   NAME      the run's folder: tmp/runs/NAME, its drive C: in hd/
#   ARGS      written to DUKEARGS.TXT, e.g. "/dDEMO3.DMO +bench=1 +check"
#   SECONDS   host seconds to wait before giving up (default 900)
#
# Environment:
#   PROG      the program (default dist/DUKE3D.TOS)
#   MACHINE   tt (default), falcon, st, ste, megaste
#   TOS       the TOS image (default tmp/tos/etos512uk.img)
#   SHOT=1    a screenshot after the end (tmp/runs/NAME/shots)
#   MEMSIZE   an ST's ST-RAM in MB (default 4)
#   RECORD=1  the run's sound in tmp/runs/NAME/sound.wav, at 44100Hz (the
#             game's effects want +sound in ARGS: the timedemo is silent)
#
# Hatari runs cycle-exact, as a TT with 4MB of ST-RAM and 16MB of TT-RAM
# (a Falcon with 14MB), fast-forwarded: the program's own clock is the
# emulated machine's, so fast-forward changes none of its timings.

set -u
NAME=$1
ARGS=$2
TIMEOUT=${3:-900}

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PROG=${PROG:-$ROOT/dist/DUKE3D.TOS}
MACHINE=${MACHINE:-tt}
TOS=${TOS:-$ROOT/tmp/tos/etos512uk.img}
HATARI=${HATARI:-/Applications/Hatari.app/Contents/MacOS/hatari}
# No window (STDL's skill): nothing on the desktop, and no key typed there
# reaches the run. SDL_VIDEODRIVER=cocoa shows one.
export SDL_VIDEODRIVER=${SDL_VIDEODRIVER:-dummy}
# and no sound on the host's speakers: Hatari still makes it, to record
export SDL_AUDIODRIVER=${SDL_AUDIODRIVER:-dummy}
RUN=$ROOT/tmp/runs/$NAME

rm -rf "$RUN"
mkdir -p "$RUN/hd" "$RUN/shots"
cp "$PROG" "$RUN/hd/$(basename "$PROG")"
for f in "$ROOT"/dist/DUKE3D.GRP "$ROOT"/dist/DEMO*.DMO; do
  [ -f "$f" ] && ln -f "$f" "$RUN/hd/" 2>/dev/null || cp "$f" "$RUN/hd/"
done
printf '%s\n' "$ARGS" > "$RUN/hd/DUKEARGS.TXT"

case $MACHINE in
  tt)     MACHOPTS="--machine tt --mmu off --memsize 4 --ttram 16 --addr24 off" ;;
  falcon) MACHOPTS="--machine falcon --mmu off --fpu none --memsize 14 --monitor vga" ;;
  st|ste|megaste) MACHOPTS="--machine $MACHINE --memsize ${MEMSIZE:-4}" ;;
  *) echo "$0: unknown MACHINE $MACHINE" >&2; exit 2 ;;
esac

FIFO=$RUN/fifo
SOUNDOPTS="--sound off"
if [ "${RECORD:-0}" = 1 ]; then
  # the capture's file is a setting of the configuration's alone
  printf '[Sound]\nszYMCaptureFileName = %s\n' "$RUN/sound.wav" > "$RUN/hatari.cfg"
  SOUNDOPTS="--configfile $RUN/hatari.cfg --sound 44100"
fi
"$HATARI" --tos "$TOS" $MACHOPTS --cpu-exact on --compatible on \
  --fast-forward on --confirm-quit false --fast-boot on $SOUNDOPTS \
  --statusbar off --conout 2 --cmd-fifo "$FIFO" \
  --screenshot-dir "$RUN/shots" --screenshot-format png \
  "$RUN/hd/$(basename "$PROG")" > "$RUN/hatari.log" 2> "$RUN/hatari.err" &
HPID=$!
if [ "${RECORD:-0}" = 1 ]; then
  for i in $(seq 1 50); do [ -p "$FIFO" ] && break; sleep 0.1; done
  echo "hatari-shortcut recsound" > "$FIFO"
fi

start=$(date +%s)
while :; do
  if [ -f "$RUN/hd/BENCH.LOG" ] && grep -q "^timedemo" "$RUN/hd/BENCH.LOG"; then
    break
  fi
  if ! kill -0 $HPID 2>/dev/null; then
    echo "$0: hatari ended" >&2
    break
  fi
  if [ $(( $(date +%s) - start )) -ge "$TIMEOUT" ]; then
    echo "$0: timed out after ${TIMEOUT}s" >&2
    break
  fi
  sleep 1
done

if [ "${SHOT:-0}" = 1 ] && [ -p "$FIFO" ]; then
  echo "hatari-shortcut screenshot" > "$FIFO"
  sleep 1
fi
if [ "${RECORD:-0}" = 1 ] && [ -p "$FIFO" ]; then
  echo "hatari-shortcut recsound" > "$FIFO"
  sleep 1
fi
kill $HPID 2>/dev/null
for i in $(seq 1 20); do
  kill -0 $HPID 2>/dev/null || break
  sleep 0.5
done
kill -9 $HPID 2>/dev/null
grep "^timedemo" "$RUN/hd/BENCH.LOG" 2>/dev/null
exit 0
