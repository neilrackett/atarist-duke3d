# Copyright (C) 2026 Neil Rackett
# SPDX-License-Identifier: GPL-2.0-or-later
"""A function's instructions with their cycles, from a Hatari profile.

  python3 tools/profasm.py profile.txt FRAMES FUNC [MIN_US]

The profile must hold the per-instruction section (hatari_profile.sh
saves it). Prints FUNC's executed instructions, with microseconds a
frame each, marking those over MIN_US (default 5) with '*'.
"""
import re, sys

prof, frames, func = sys.argv[1], int(sys.argv[2]), sys.argv[3]
mark = float(sys.argv[4]) if len(sys.argv) > 4 else 5.0
hz = 32084988
inside = False
total = 0
rows = []
for line in open(prof):
    line = line.rstrip('\n')
    if re.match(r'^[_A-Za-z.$][\w.$]*:$', line):
        inside = line[:-1] == func
        continue
    if not inside:
        continue
    m = re.match(r'^\$?([0-9A-Fa-f]+) (.*?)\s+([\d.]+)% \((\d+), (\d+), (\d+), (\d+)\)$', line)
    if not m:
        if line.startswith('[...]'):
            rows.append(('', '[...]', 0, 0))
        continue
    cyc = int(m.group(5))
    total += cyc
    rows.append((m.group(1), m.group(2).strip(), int(m.group(4)), cyc))
for addr, asm, cnt, cyc in rows:
    us = cyc / hz * 1e6 / frames
    print('%s %-48s %8.1f %8.1f%s' % (addr, asm[:48], cnt / frames, us, ' *' if us >= mark else ''))
print('total %.2f ms a frame' % (total / hz * 1000 / frames))
