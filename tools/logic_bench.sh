#!/bin/bash
# Copyright (C) 2026 Neil Rackett
# SPDX-License-Identifier: GPL-2.0-or-later
#
# The game logic alone: DEMO1 to DEMO3 played in Hatari's TT, one tic a
# frame, nothing drawn (+nodraw), each tic's state hashed (+check).
#
#   tools/logic_bench.sh NAME [REF]
#
# Prints each demo's logic time a tic. With REF, compares each demo's
# BENCHTIC.TXT with REF's run: a build that plays the same game gives the
# same hashes. The runs are tmp/runs/NAME_d1 to _d3.
#
# Environment: PROG, as for hatari_bench.sh.

set -u
NAME=$1
REF=${2:-}
ROOT="$(cd "$(dirname "$0")/.." && pwd)"

for d in 1 2 3; do
  "$ROOT/tools/hatari_bench.sh" "${NAME}_d$d" \
    "/dDEMO$d.DMO +bench=1 +check +nodraw +nosidecart" 1800 \
    > "$ROOT/tmp/runs/${NAME}_d$d.out" 2>&1 &
done
wait

rc=0
for d in 1 2 3; do
  RUN=$ROOT/tmp/runs/${NAME}_d$d
  line=$(grep "^timedemo" "$RUN/hd/BENCH.LOG" 2>/dev/null | tail -1)
  logic=$(echo "$line" | sed -n 's/.*logic \([0-9.]*\) ms a tic.*/\1/p')
  tics=$(echo "$line" | sed -n 's/.* \([0-9]*\) tics,.*/\1/p')
  same=""
  if [ -n "$REF" ]; then
    if cmp -s "$RUN/hd/BENCHTIC.TXT" "$ROOT/tmp/runs/${REF}_d$d/hd/BENCHTIC.TXT"; then
      same="same as $REF"
    else
      first=$(diff "$RUN/hd/BENCHTIC.TXT" "$ROOT/tmp/runs/${REF}_d$d/hd/BENCHTIC.TXT" | head -2 | tail -1)
      same="DIFFERS from $REF at: $first"
      rc=1
    fi
  fi
  echo "DEMO$d: ${tics:-?} tics, logic ${logic:-?} ms a tic $same"
done
exit $rc
