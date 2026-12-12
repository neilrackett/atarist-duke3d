#!/bin/bash
# Copyright (C) 2026 Neil Rackett
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Run the Atari build headless in EmuMD's Hatari with the Duke3D
# Accelerator (sidecart/, built with `emu/emumd/tools/mdfw build` there)
# on a SidecarT, and wait for it to end, as tools/hatari_bench.sh does
# without one.
#
#   tools/emumd_bench.sh NAME "ARGS" [SECONDS]
#
#   NAME      the run's folder: tmp/emu/NAME, drive C: in hd/, the SD card
#             in sd/ (kept between runs of one NAME: delete it for a card
#             without the GRP or the packs)
#   ARGS      written to DUKEARGS.TXT, e.g. "/dDEMO3.DMO +bench=1"
#   SECONDS   host seconds to wait before giving up (default 900)
#
# Environment:
#   PROG      the program (default dist/DUKE3D.TOS)
#   MACHINE   tt (default), falcon, st, ste, megaste
#   GRP=1     the GRP on the card already (no copy)
#   TOS       the TOS image (default tmp/tos/etos512uk.img)
#
# The firmware runs at the host's speed, so the RP2040's times mean
# nothing here: only the Atari's do. The run's console is in hatari.log.

set -u
NAME=$1
ARGS=$2
TIMEOUT=${3:-900}

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PROG=${PROG:-$ROOT/dist/DUKE3D.TOS}
MACHINE=${MACHINE:-tt}
TOS=${TOS:-$ROOT/tmp/tos/etos512uk.img}
FW=$ROOT/sidecart/build/duke3d-accelerator.mdfw
RUN=$ROOT/tmp/emu/$NAME

# the last run's log too: its end would end this run as it starts
rm -rf "$RUN/hd" "$RUN/hatari.log" "$RUN/run.out"
mkdir -p "$RUN/hd" "$RUN/sd/duke3d"
cp "$PROG" "$RUN/hd/$(basename "$PROG")"
for f in "$ROOT"/dist/DUKE3D.GRP "$ROOT"/dist/DEMO*.DMO; do
  [ -f "$f" ] && ln -f "$f" "$RUN/hd/" 2>/dev/null || cp "$f" "$RUN/hd/"
done
if [ "${GRP:-0}" = 1 ] && [ ! -f "$RUN/sd/duke3d/DUKE3D.GRP" ]; then
  cp "$ROOT/dist/DUKE3D.GRP" "$RUN/sd/duke3d/"
fi
printf '%s\n' "$ARGS" > "$RUN/hd/DUKEARGS.TXT"

case $MACHINE in
  tt)     MACHOPTS="--machine tt --memsize 4 --ttram 16 --addr24 off --monitor vga" ;;
  falcon) MACHOPTS="--machine falcon --fpu none --memsize 14 --ttram 0 --monitor vga" ;;
  st|ste|megaste) MACHOPTS="--machine $MACHINE --memsize 4" ;;
  *) echo "$0: unknown MACHINE $MACHINE" >&2; exit 2 ;;
esac

cd "$ROOT/sidecart"
# the program's end leaves the desktop: Hatari stops at --timeout, or when
# the log says the program ended
emu/emumd/tools/mdfw run "$FW" --sd "$RUN/sd" --harddrive "$RUN/hd" \
  --tos "$TOS" --headless --frames 200000 --timeout "$TIMEOUT" \
  --log "$RUN/hatari.log" -V -- --conout 2 $MACHOPTS \
  --auto "C:\\$(basename "$PROG")" > "$RUN/run.out" 2>&1 &
MPID=$!
while kill -0 $MPID 2>/dev/null; do
  if grep -q "timedemo end\|^SidecarT: .*the Atari draws\|program .* exit" \
      "$RUN/hatari.log" 2>/dev/null; then
    sleep 2
    pkill -f -- "--md-sd $RUN/sd" 2>/dev/null
    break
  fi
  sleep 2
done
wait $MPID 2>/dev/null
grep -E "SidecarT|LEVEL|Copied|Copying" "$RUN/hatari.log" | tr '\r' '\n' | grep -v "^Copying.*[0-9]%$" | tail -8
[ -f "$RUN/hd/BENCH.LOG" ] && cat "$RUN/hd/BENCH.LOG"
exit 0
