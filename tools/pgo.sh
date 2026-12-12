#!/bin/bash
# Copyright (C) 2026 Neil Rackett
# SPDX-License-Identifier: GPL-2.0-or-later
#
# The TT and Falcon program built with gcc 13, LTO and profile-guided
# optimisation, as TTDOOM's tools/bench/pgo.sh:
#  1. builds it with PGO=gen (dist/DUKE3DG.TOS), which writes its profile
#     to PGO.DAT when a timedemo ends (Game/src/pgo.c);
#  2. runs that in Hatari on the training timedemos, "ARGS" as
#     hatari_bench.sh takes them (default DEMO1 and DEMO2, drawn in low and
#     high detail; DEMO3 stays unseen, to check the profile isn't just
#     fitted to its demos), and DEMO1 and DEMO2 in EmuMD with the Duke3D
#     Accelerator (tools/emumd_bench.sh), whose side of the program the
#     others never run;
#  3. merges their profiles into .gcda files beside the objects (gcov-tool
#     merge-stream, in the toolkit image) and writes in the whole-program
#     summary the stream leaves out (gcdasum.py);
#  4. rebuilds with PGO=use: dist/DUKE3DP.TOS.
#
#   tools/pgo.sh ["ARGS" ...]
#
# LTO=0 for PGO alone; EMUMD=0 for no runs with the accelerator.

set -eo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
LTO=${LTO:-1}
EMUMD=${EMUMD:-1}
export STCMD_NO_TTY=1
V=build-elf$([ "$LTO" = 1 ] && echo -lto)-pgo
if [ $# -eq 0 ]; then
  set -- "/dDEMO1.DMO +bench=1 +detail=0 +nosidecart" \
         "/dDEMO1.DMO +bench=1 +detail=1 +nosidecart" \
         "/dDEMO2.DMO +bench=1 +detail=0 +nosidecart" \
         "/dDEMO2.DMO +bench=1 +detail=1 +nosidecart"
fi

# 1. The profiling build
rm -rf "$V" dist/DUKE3DG.TOS dist/DUKE3DP.TOS
stcmd make -f Makefile.atari TOOLCHAIN=elf LTO=$LTO PGO=gen -j8 \
  > tmp/pgo_gen.log 2>&1 || { tail -30 tmp/pgo_gen.log; exit 1; }

# 2. The training runs, in parallel: their times don't matter, so the
# accelerator's need no idle host
mkdir -p tmp/runs
runs=()
for a in "$@"; do
  n=${#runs[@]}
  PROG=$ROOT/dist/DUKE3DG.TOS "$ROOT/tools/hatari_bench.sh" pgo$n "$a" 3600 \
    > "tmp/runs/pgo$n.out" 2>&1 &
  runs+=("tmp/runs/pgo$n")
done
if [ "$EMUMD" = 1 ]; then
  for d in 1 2; do
    n=${#runs[@]}
    PROG=$ROOT/dist/DUKE3DG.TOS "$ROOT/tools/emumd_bench.sh" pgo$n \
      "/dDEMO$d.DMO +bench=1" 3600 > "tmp/runs/pgo$n.out" 2>&1 &
    runs+=("tmp/emu/pgo$n")
  done
fi
wait

# 3. The .gcda files go where the stream names them: the objects' folder,
# at the path the tree has in the toolkit's container
for i in "${!runs[@]}"; do
  d=${runs[$i]}/hd/PGO.DAT
  [ -s "$d" ] || { echo "no profile from run $i ($d)" >&2; exit 1; }
  grep "^timedemo" "${runs[$i]}/hd/BENCH.LOG" || true
  cp "$d" "$V/pgo$i.dat"
  stcmd m68k-atari-mintelf-gcov-tool merge-stream "$V/pgo$i.dat"
done
python3 -I tools/gcdasum.py ${#runs[@]} $(find "$V" -name '*.gcda')

# 4. Rebuild with them: the objects and program go, the profiles stay
find "$V" -name '*.o' -delete
rm -f "$V/DUKE3D.SYM"
stcmd make -f Makefile.atari TOOLCHAIN=elf LTO=$LTO PGO=use -j8 \
  > tmp/pgo_use.log 2>&1 || { tail -30 tmp/pgo_use.log; exit 1; }
echo "built dist/DUKE3DP.TOS"
