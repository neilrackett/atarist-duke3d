#!/bin/bash
# Copyright (C) 2026 Neil Rackett
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Play the Atari build in EmuMD's Hatari, in a window, with the Duke3D
# Accelerator on a SidecarT (sidecart/, its firmware built for EmuMD with
# `make emu` there): what `make -f Makefile.atari emu` runs.
#
#   tools/emumd_run.sh [ARGS...]
#
#   ARGS        the game's arguments, written to DUKEARGS.TXT, e.g. /v1 /l1
#               (none: the game as it starts, its logos and demos)
#
# Environment:
#   PROG        the program (default dist/DUKE3D.TOS)
#   MACHINE     tt (default), falcon, st, ste, megaste
#   RUN         the run's folder (default tmp/emu/play): drive C: in hd/,
#               the SD card in sd/. Kept between runs, so the game's
#               settings stay, and the accelerator makes its packs of the
#               levels' tiles on the card once.
#   TOS         the TOS image (default tmp/tos/etos512uk.img, or else
#               EmuMD's EmuTOS 512K: a TT or a Falcon needs a 512K TOS)
#   MDFW_OPTS   more for mdfw run, e.g. "--record play.avi"
#   HATARI_OPTS more for Hatari, e.g. "--zoom 2"

set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
abs() { case $1 in /*) echo "$1" ;; *) echo "$ROOT/$1" ;; esac; }

PROG=$(abs "${PROG:-dist/DUKE3D.TOS}")
MACHINE=${MACHINE:-tt}
RUN=$(abs "${RUN:-tmp/emu/play}")
CACHE=${EMUMD_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/emumd}
if [ -z "${TOS:-}" ]; then
  TOS=$ROOT/tmp/tos/etos512uk.img
  [ -f "$TOS" ] || TOS=$CACHE/emutos-512k-1.4/etos512uk.img
fi
TOS=$(abs "$TOS")
FW=$ROOT/sidecart/build/duke3d-accelerator.mdfw
GRP=$ROOT/dist/DUKE3D.GRP

for f in "$PROG" "$GRP" "$FW" "$TOS"; do
  [ -f "$f" ] || { echo "$0: $f is missing" >&2; exit 1; }
done

case $MACHINE in
  tt)     MACHOPTS="--machine tt --memsize 4 --ttram 16 --addr24 off --monitor vga" ;;
  falcon) MACHOPTS="--machine falcon --fpu none --memsize 14 --ttram 0 --monitor vga" ;;
  st|ste|megaste) MACHOPTS="--machine $MACHINE --memsize 4" ;;
  *) echo "$0: unknown MACHINE $MACHINE" >&2; exit 2 ;;
esac

# Drive C: the program each run, the GRP and the demos beside it
mkdir -p "$RUN/hd" "$RUN/sd/duke3d"
rm -f "$RUN"/hd/*.TOS
cp "$PROG" "$RUN/hd/"
for f in "$GRP" "$ROOT"/dist/DEMO*.DMO; do
  [ -f "$f" ] && { ln -f "$f" "$RUN/hd/" 2>/dev/null || cp "$f" "$RUN/hd/"; }
done
if [ $# -gt 0 ]; then
  printf '%s\n' "$*" > "$RUN/hd/DUKEARGS.TXT"
else
  rm -f "$RUN/hd/DUKEARGS.TXT"
fi
# The card's GRP, copied here once rather than by the accelerator from
# the Atari, which takes a while in Hatari
[ -f "$RUN/sd/duke3d/DUKE3D.GRP" ] || cp "$GRP" "$RUN/sd/duke3d/"

cd "$ROOT/sidecart"
exec emu/emumd/tools/mdfw run "$FW" --sd "$RUN/sd" --harddrive "$RUN/hd" \
  --tos "$TOS" ${MDFW_OPTS:-} -- $MACHOPTS ${HATARI_OPTS:-} \
  --auto "C:\\$(basename "$PROG")"
