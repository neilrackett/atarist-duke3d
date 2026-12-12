# Copyright (C) 2026 Neil Rackett
# SPDX-License-Identifier: GPL-2.0-or-later
"""Who calls a function, from a Hatari profile, by caller function.

  python3 tools/profcallers.py profile.txt NM.txt FRAMES FUNC...

NM.txt is `m68k-atari-mint-nm -n` of the profiled (unstripped) program.
Prints, for each FUNC, its callers' names with calls and inclusive
milliseconds a frame.
"""
import bisect, re, sys

prof, nmfile, frames = sys.argv[1], sys.argv[2], int(sys.argv[3])
hz = 32084988
syms = []
for line in open(nmfile):
    p = line.split()
    if len(p) == 3 and p[1] in 'tT' and not p[2].endswith('.o') and not p[2].startswith('.L'):
        syms.append((int(p[0], 16), p[2]))
syms.sort()
addrs = [a for a, _ in syms]
byname = {n: a for a, n in syms}
callee = {}
for line in open(prof):
    m = re.match(r'^0x([0-9a-f]+): (.*), (\S+)$', line.strip())
    if m:
        callee[m.group(3)] = (int(m.group(1), 16), m.group(2))
# text base: a function's profile address minus its nm address
base = None
for n, (a, _) in callee.items():
    if n in byname:
        base = a - byname[n]
        break

def name(addr):
    i = bisect.bisect_right(addrs, addr - base) - 1
    return syms[i][1] if i >= 0 else hex(addr)

for func in sys.argv[4:]:
    if func not in callee:
        print(func, 'not called'); continue
    agg = {}
    for ent in callee[func][1].split(', '):
        f = ent.split()
        if len(f) < 4 or f[1] != '=': continue
        c = name(int(f[0], 16))
        calls, cyc = int(f[2]), int(f[4].split('/')[2]) if len(f) >= 5 else 0
        a = agg.setdefault(c, [0, 0]); a[0] += calls; a[1] += cyc
    print(func)
    for c, (calls, cyc) in sorted(agg.items(), key=lambda x: -x[1][1]):
        print('  %-26s %9.1f calls/f %8.2f ms/f' % (c, calls / frames, cyc / hz * 1000 / frames))
